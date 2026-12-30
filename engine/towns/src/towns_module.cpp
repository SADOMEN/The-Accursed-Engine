// Made by AI
#include "accursed/towns/towns.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <deque>
#include <random>
#include <set>
#include <sstream>
#include <utility>

#include "accursed/building/building.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/network/network.hpp"
#include "accursed/people/people.hpp"
#include "accursed/project/project.hpp"
#include "accursed/world/world_module.hpp"
#include "room_search.hpp"
#include "town_files.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr int placesAtOnce = 16;         // that are looked at to find out how far a room goes
constexpr double searchTime = 0.0015;    // seconds of each frame for that. The world is made where they are, so a few can take long
constexpr double looksEvery = 1;         // seconds between two looks for villages and days
constexpr double looksAgainAfter = 2;    // seconds after something was built or dug in a building
constexpr double newcomerChance = 0.5;   // each day that there is a free bed
constexpr long long mostDays = 7;        // that are counted when nobody was there for longer
constexpr double angry = -40;            // the mood from which people pay no taxes
constexpr int firstVisitor = 100000;     // and of the first visitor
constexpr int firstNewcomer = 1000;      // the number of the first one, after those who always lived there
constexpr const char* channel = "towns";
constexpr const char* menuName = "AI_town";

std::vector<std::string> split(const std::string& text, char between, std::size_t most = 1000) {
    std::vector<std::string> all;
    std::size_t from = 0;
    while (all.size() + 1 < most) {
        const auto at = text.find(between, from);
        if (at == std::string::npos) break;
        all.push_back(text.substr(from, at - from));
        from = at + 1;
    }
    all.push_back(text.substr(from));
    return all;
}
std::string partOf(const std::vector<std::string>& all, std::size_t i) { return i < all.size() ? all[i] : ""; }

std::string written(const BlockPlace& at) { return std::to_string(at.x) + " " + std::to_string(at.y) + " " + std::to_string(at.z); }
// Numbers from a saved game or another computer.
std::optional<std::vector<int>> numbers(const std::string& text) {
    std::vector<int> all;
    std::istringstream words(text);
    for (std::string word; words >> word;) {
        const auto value = numberIn(word);
        if (!value || std::abs(*value) > 2e6) return std::nullopt;
        all.push_back(static_cast<int>(*value));
    }
    return all;
}

class TownsModule final : public Module, public Towns, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-towns", {0, 1}, {{"towns", {1, 2}}},
                {{"world", {1, 0}}, {"blocks", {1, 1}}, {"world building", {2, 7}}, {"commands", {1, 0}}, {"interface", {1, 0}}, {"people", {1, 1}}, {"network", {1, 3}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        blocks_ = &kernel.get<Blocks>();
        building_ = &kernel.get<WorldBuilding>();
        commands_ = &kernel.get<Commands>();
        interface_ = &kernel.get<Interface>();
        people_ = &kernel.get<People>();
        network_ = &kernel.get<Network>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        heard_ = kernel.messages().subscribe<ChannelHeard>([this](const ChannelHeard& message) {
            if (message.channel == channel && project_ && files_.there) guest() ? fromHost(message.text) : fromGuest(message.from, message.text);
        });
        arrived_ = kernel.messages().subscribe<GuestArrived>([this](const GuestArrived& guest) {
            for (const auto& [id, town] : towns_) tellAll(town, guest.number);
        });
        changed_ = kernel.messages().subscribe<BlockChanged>([this](const BlockChanged& message) {
            if (guest() || message.scene != scene_) return;
            for (auto& [id, town] : towns_) {
                for (const auto& one : town.buildings) {
                    const auto in = [](int at, int low, int high) { return at >= low - 1 && at <= high + 1; };
                    if (in(message.place.x, one.low.x, one.high.x) && in(message.place.y, one.low.y, one.high.y) && in(message.place.z, one.low.z, one.high.z)) again_[{id, one.start}] = looksAgainAfter;
                }
            }
        });
        commands_->add({"blueprint", "blueprint: shows the village here, with its buildings, ranks and laws", [this](const std::string&, const Doer&) { blueprint(); }, [](const std::string& rest) {
            if (!rest.empty()) throw CommandError("'" + rest + "' does not belong here");
        }});
        commands_->addReader([this](const std::string& name, const Doer&) -> std::optional<std::string> {
            if (!files_.there || (name != "village" && name != "rank" && name != "outlaw" && name != "village treasury" && !name.starts_with("village has "))) return std::nullopt;
            const Town* town = here();
            if (name == "village") return town ? titleOf(*town) : "none";
            if (name == "rank") return town && !rankOf(*town, me()).empty() ? rankOf(*town, me()) : "none";
            if (name == "outlaw") return town && isOutlaw(*town, me()) ? "yes" : "no";
            if (name == "village treasury") return textOf(town ? std::floor(town->treasury) : 0);
            return std::to_string(town ? count(*town, name.substr(12)) : 0);
        });
        kernel.provide<Towns>(*this);
    }

    void stop() noexcept override {
        heard_.reset();
        arrived_.reset();
        changed_.reset();
        parts_->remove(*this);
        files_ = {};
        project_ = nullptr;
        forget();
    }

    // ---- The contract ----

    std::optional<Town> at(const Vec3& place) override {
        if (!files_.there || !project_) return std::nullopt;
        const auto village = people_->villageAt(place, files_.settings.reach);
        if (!village) return std::nullopt;
        return townOf(*village);
    }
    std::string rank(const std::string& town, const std::string& player) const override {
        const auto found = towns_.find(town);
        return found == towns_.end() ? "" : rankOf(found->second, player);
    }
    double rate(const std::string& id, const std::string& what) const override {
        const auto town = towns_.find(id);
        double all = 1;
        for (const auto& law : files_.laws) {
            if (town == towns_.end()) break;
            const auto& rates = choiceOf(town->second, law).rates;
            if (const auto one = rates.find(what); one != rates.end()) all *= one->second;
        }
        return all;
    }
    void earn(const std::string& id, double coins) override {
        if (const auto town = towns_.find(id); town != towns_.end() && !guest()) town->second.treasury = std::max(town->second.treasury + coins, 0.0);
    }
    void offer(Extra extra) override { extras_.push_back(std::move(extra)); }
    void notice(const BlockPlace& inside) override {
        if (!files_.there || !project_ || guest() || !blocks_->find(scene_)) return;
        if (const auto town = at({static_cast<double>(inside.x), static_cast<double>(inside.y), static_cast<double>(inside.z)})) searches_.push_front({town->id, RoomSearch(inside, doors_), true, false, 0});
    }
    void blueprint() override {
        const Town* town = here();
        if (!town) return interface_->say(interface_->translate("There is no village here"));
        MenuData menu{.title = titleOf(*town), .text = "", .choices = {}, .name = menuName};
        menu.tabs = {"Village", "Buildings", "People", "Ranks", "Laws"};
        menu.again = 1;
        menu.refill = [this, id = town->id](MenuData& data) { fill(data, id); };
        interface_->open(std::move(menu));
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"towns", "housing", "rank", "law"}; }
    void load(const GameData& game) override {
        files_ = readTowns(game);
        rooms_.clear();
        searches_.clear();
        searched_.clear();
    }
    void check(const GameData& game) override {
        titles_.clear();
        if (!files_.there) return;
        const auto checked = [](const auto& action, const std::string& file, int line) {
            try {
                action();
            } catch (const std::exception& problem) {
                throw ProjectError(file, line, problem.what());
            }
        };
        const auto& settings = files_.settings;
        checked([&] {
            if (!settings.gives.empty()) commands_->check(withCoins(settings.gives, 1));
        }, settings.file, settings.line);
        for (const auto& rank : files_.ranks) {
            checked([&] {
                if (!rank.when.empty()) commands_->check("if " + rank.when + ": pause");
                if (!rank.reached.empty()) commands_->check(rank.reached);
            }, rank.file, rank.line);
        }
        for (const auto& [name, scene] : game.scenes) {
            if (!scene.landscape) continue;
            for (const auto& [kind, about] : scene.landscape->sounds) titles_[kind] = about.title.empty() ? kind : about.title;
        }
        const auto block = [&](const std::string& name, const std::string& file, int line) {
            if (!titles_.contains(name)) throw ProjectError(file, line, "There is no [block " + name + "]");
        };
        for (const auto& name : settings.visitors) {
            if (!people_->isJob(name)) throw ProjectError(settings.file, settings.line, "There is no [job " + name + "] for 'visitors'");
        }
        if (!settings.visitors.empty() && std::none_of(files_.housing.begin(), files_.housing.end(), [&](const HousingKind& one) { return one.name == settings.visitorsNeed; })) throw ProjectError(settings.file, settings.line, "There is no [housing " + settings.visitorsNeed + "] for 'visitors need'");
        for (const auto& name : settings.doors) block(name, settings.file, settings.line);
        for (const auto& name : settings.beds) block(name, settings.file, settings.line);
        for (const auto& [group, names] : settings.groups) {
            for (const auto& name : names) block(name, settings.file, settings.line);
        }
        for (const auto& kind : files_.housing) {
            for (const auto& [name, count] : kind.needs) {
                if (!settings.groups.contains(name)) block(name, kind.file, kind.line);
            }
        }
    }

    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
        forget();
    }
    void leave() override {
        forget();
        project_ = nullptr;
        scene_.clear();
    }

    void save(SaveData& to) const override {
        if (guest()) return;
        for (const auto& [id, line] : kept_) to["towns"][id] = line;
        for (const auto& [id, town] : towns_) {
            for (const auto& [key, value] : linesOf(town)) to["towns"][id + "/" + key] = value;
        }
    }
    void restore(const SaveData& from) override {
        forget();
        const auto group = from.find("towns");
        if (group != from.end()) kept_ = group->second;
    }

    void tick(double seconds) override {
        if (!files_.there || !project_ || scene_.empty() || !blocks_->find(scene_) || guest() || project_->paused()) return;
        if (kinds_ != &blocks_->find(scene_)->kinds()) learnBlocks();
        search();
        for (auto one = again_.begin(); one != again_.end();) {
            if ((one->second -= seconds) > 0) {
                ++one;
                continue;
            }
            searches_.push_front({one->first.first, RoomSearch(one->first.second, doors_), false, true, 0});
            one = again_.erase(one);
        }
        time_ += seconds;
        if ((untilLook_ -= seconds) > 0) return;
        untilLook_ = looksEvery;
        for (const ObjectId id : project_->everyone()) {
            const auto village = people_->villageAt(world_->findScene(scene_)->placement(id).position, files_.settings.reach);
            if (!village) continue;
            Town& town = townOf(*village);
            findRooms(*village, town);
            countDays(*village, town);
        }
    }

private:
    struct Search {
        std::string town;
        RoomSearch room;
        bool added = false, again = false; // by a player, or because something changed there
        int asked = 0;                     // the guest who wants to know
    };

    [[nodiscard]] bool guest() const { return network_->role() == NetworkRole::guest; }
    [[nodiscard]] std::string nameOf(int number) const {
        for (const auto& one : network_->players()) {
            if (one.number == number) return number == network_->number() && !guest() ? "" : one.name;
        }
        return "";
    }
    [[nodiscard]] std::string me() const { return guest() ? nameOf(network_->number()) : ""; }

    void forget() {
        towns_.clear();
        kept_.clear();
        rooms_.clear();
        searches_.clear();
        searched_.clear();
        again_.clear();
        kinds_ = nullptr;
        untilLook_ = 0;
        note_.clear();
    }

    template <typename All> [[nodiscard]] static const typename All::value_type* named(const All& all, const std::string& name) {
        const auto found = std::find_if(all.begin(), all.end(), [&](const auto& one) { return one.name == name; });
        return found == all.end() ? nullptr : &*found;
    }

    // ---- Which villages there are ----

    [[nodiscard]] Town* here() {
        if (!files_.there || !project_ || project_->player() == 0) return nullptr;
        const Scene* scene = world_->findScene(scene_);
        if (!scene || !scene->has(project_->player())) return nullptr;
        const auto village = people_->villageAt(scene->placement(project_->player()).position, files_.settings.reach);
        return village ? &townOf(*village) : nullptr;
    }
    Town& townOf(const Village& village) {
        const auto found = towns_.find(village.id);
        if (found != towns_.end()) return found->second;
        Town& made = towns_[village.id];
        made.id = village.id;
        made.name = village.of.name;
        made.middle = village.of.middle;
        for (auto one = kept_.lower_bound(village.id + "/"); one != kept_.end() && one->first.starts_with(village.id + "/");) {
            read(made, one->first.substr(village.id.size() + 1), one->second);
            one = kept_.erase(one);
        }
        settleAll(made);
        return made;
    }
    void settleAll(const Town& town) {
        for (const auto& [number, bed] : town.newcomers) people_->settleIn(town.id, number, {.bed = bed});
        for (const auto& [number, one] : town.visitors) {
            if (people_->isJob(one.job)) people_->settleIn(town.id, number, {.bed = one.bed, .job = one.job});
        }
    }
    [[nodiscard]] static bool isVisitor(const Person& person) {
        const auto number = numberIn(person.id.substr(person.id.rfind(' ') + 1));
        return number && *number >= firstVisitor;
    }
    [[nodiscard]] std::string titleOf(const Town& town) const { return town.name.empty() ? interface_->translate("Village") : town.name; }
    [[nodiscard]] static int count(const Town& town, const std::string& kind) {
        return static_cast<int>(std::count_if(town.buildings.begin(), town.buildings.end(), [&](const TownBuilding& one) { return one.kind == kind; }));
    }

    // ---- As text, for saved games and other computers ----

    [[nodiscard]] static std::map<std::string, std::string> linesOf(const Town& town) {
        std::map<std::string, std::string> all;
        all["treasury"] = textOf(std::round(town.treasury * 100) / 100);
        all["day"] = std::to_string(town.day);
        for (const auto& [player, rank] : town.ranks) all["rank/" + player] = rank;
        for (const auto& [law, choice] : town.laws) all["law/" + law] = std::to_string(choice);
        for (const auto& [number, bed] : town.newcomers) all["newcomer/" + std::to_string(number)] = written(bed);
        for (const auto& [number, one] : town.visitors) all["visitor/" + std::to_string(number)] = written(one.bed) + "," + one.job + "," + std::to_string(one.until);
        for (const auto& one : town.buildings) {
            std::string line = one.kind + "," + (one.added ? "added" : "found") + "," + written(one.low) + " " + written(one.high);
            for (const auto& bed : one.beds) line += " " + written(bed);
            all["building/" + written(one.start)] = line;
        }
        return all;
    }
    static void read(Town& town, const std::string& key, const std::string& value) {
        const auto slash = key.find('/');
        const std::string what = key.substr(0, slash), about = slash == std::string::npos ? "" : key.substr(slash + 1);
        const double number = numberIn(value).value_or(0);
        if (what == "treasury") town.treasury = std::clamp(number, 0.0, 1e12);
        else if (what == "day") town.day = static_cast<long long>(std::clamp(number, -1.0, 1e12));
        else if (what == "rank") town.ranks[about] = value;
        else if (what == "law") town.laws[about] = static_cast<std::size_t>(std::clamp(number, 0.0, 1000.0));
        else if (what == "newcomer") {
            const auto who = numberIn(about);
            const auto bed = numbers(value);
            if (who && *who >= firstNewcomer && *who < firstVisitor && bed && bed->size() == 3) town.newcomers[static_cast<int>(*who)] = {(*bed)[0], (*bed)[1], (*bed)[2]};
        } else if (what == "visitor") {
            const auto who = numberIn(about);
            const auto parts = split(value, ',', 3);
            const auto bed = numbers(parts.front());
            const auto until = numberIn(partOf(parts, 2));
            if (who && *who >= firstVisitor && *who < 1e9 && bed && bed->size() == 3 && until && std::abs(*until) < 1e12) town.visitors[static_cast<int>(*who)] = {{(*bed)[0], (*bed)[1], (*bed)[2]}, partOf(parts, 1), static_cast<long long>(*until)};
        } else if (what == "building") {
            const auto start = numbers(about);
            const auto parts = split(value, ',', 3);
            const auto places = numbers(partOf(parts, 2));
            if (!start || start->size() != 3 || !places || places->size() < 6 || places->size() % 3 != 0) return;
            TownBuilding made{.kind = parts.front(), .start = {(*start)[0], (*start)[1], (*start)[2]}};
            made.added = partOf(parts, 1) == "added";
            made.low = {(*places)[0], (*places)[1], (*places)[2]};
            made.high = {(*places)[3], (*places)[4], (*places)[5]};
            for (std::size_t i = 6; i < places->size(); i += 3) made.beds.push_back({(*places)[i], (*places)[i + 1], (*places)[i + 2]});
            std::erase_if(town.buildings, [&](const TownBuilding& one) { return one.start == made.start; });
            town.buildings.push_back(std::move(made));
        }
    }

    // ---- Rooms ----

    void learnBlocks() {
        kinds_ = &blocks_->find(scene_)->kinds();
        const auto idsOf = [&](const std::vector<std::string>& names) {
            std::set<BlockId> all;
            for (const auto& name : names) {
                if (const auto id = kinds_->find(name)) all.insert(*id);
            }
            return all;
        };
        doors_ = idsOf(files_.settings.doors);
        beds_ = idsOf(files_.settings.beds);
        needs_.clear();
        for (const auto& kind : files_.housing) {
            for (const auto& [name, count] : kind.needs) {
                const auto group = files_.settings.groups.find(name);
                needs_[name] = idsOf(group == files_.settings.groups.end() ? std::vector<std::string>{name} : group->second);
            }
        }
    }

    // The rooms that the world made, one after the other.
    void findRooms(const Village& village, const Town& town) {
        if (!searched_.insert(town.id).second) return;
        std::set<std::string> wanted;
        for (const auto& [name, ids] : needs_) {
            for (const BlockId id : ids) wanted.insert(kinds_->kind(id).name);
        }
        const BlockGrid& grid = *blocks_->find(scene_);
        for (const auto& [block, place] : building_->furniture(scene_, village.of, {wanted.begin(), wanted.end()})) {
            for (const auto& [x, y, z] : {BlockPlace{0, 1, 0}, {1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}}) {
                const BlockPlace at{place.x + x, place.y + y, place.z + z};
                if (grid.at(at) != air) continue;
                searches_.push_back({town.id, RoomSearch(at, doors_), false, false, 0});
                break;
            }
        }
    }

    void search() {
        if (searches_.empty()) return;
        Search& now = searches_.front();
        auto& known = rooms_[now.town];
        const auto done = [&] { searches_.pop_front(); };
        // Most furniture stands in a room that was looked at already.
        if (!now.added && !now.again && std::any_of(known.begin(), known.end(), [&](const auto& one) { return one.has(now.room.start()); })) return done();
        const auto began = std::chrono::steady_clock::now();
        auto state = now.room.state();
        while (state == RoomSearch::State::looking && std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count() < searchTime) state = now.room.look(*blocks_->find(scene_), placesAtOnce);
        if (state == RoomSearch::State::looking) return;
        const Search one = std::move(now);
        done();
        const auto town = towns_.find(one.town);
        if (town == towns_.end()) return;
        found(town->second, one, state == RoomSearch::State::room);
        if (state == RoomSearch::State::room && !one.added && !one.again) known.push_back(one.room);
    }

    [[nodiscard]] int countOf(const RoomSearch& room, const std::string& need) const {
        int count = 0;
        const auto ids = needs_.find(need);
        if (ids == needs_.end()) return 0;
        for (const BlockId id : ids->second) {
            if (const auto there = room.found().find(id); there != room.found().end()) count += static_cast<int>(there->second.size());
        }
        return count;
    }
    // The first one in the files that has all it needs.
    [[nodiscard]] const HousingKind* kindOf(const RoomSearch& room) const {
        const auto found = std::find_if(files_.housing.begin(), files_.housing.end(), [&](const HousingKind& kind) {
            return std::all_of(kind.needs.begin(), kind.needs.end(), [&](const auto& need) { return countOf(room, need.first) >= need.second; });
        });
        return found == files_.housing.end() ? nullptr : &*found;
    }

    void found(Town& town, const Search& search, bool isRoom) {
        const HousingKind* kind = isRoom ? kindOf(search.room) : nullptr;
        const auto old = std::find_if(town.buildings.begin(), town.buildings.end(), [&](const TownBuilding& one) { return search.again ? one.start == search.room.start() : isRoom && search.room.has(one.start); });
        if (!kind) {
            if (search.again && old != town.buildings.end()) {
                town.buildings.erase(old);
                tellAll(town, 0);
            }
            if (search.added) answer(search.asked, isRoom ? "Nothing in this room makes it a building of the village" : "This is not a room. It needs walls, a roof and a door, and no more than " + std::to_string(RoomSearch::most) + " free places");
            return;
        }
        TownBuilding made{.kind = kind->name, .start = old == town.buildings.end() ? search.room.start() : old->start, .low = search.room.low(), .high = search.room.high()};
        made.added = search.added || (old != town.buildings.end() && old->added);
        for (const BlockId id : beds_) {
            if (const auto there = search.room.found().find(id); there != search.room.found().end()) made.beds.insert(made.beds.end(), there->second.begin(), there->second.end());
        }
        if (search.added) answer(search.asked, old != town.buildings.end() && old->kind == kind->name ? "The village knows this building already" : interface_->translate(kind->title) + " " + interface_->translate("is a building of the village now"));
        if (old != town.buildings.end()) *old = made;
        else town.buildings.push_back(made);
        tellAll(town, 0);
    }

    // ---- Days ----

    [[nodiscard]] long long today() const {
        const auto told = commands_->read("day number", {});
        const auto number = told ? numberIn(*told) : std::nullopt;
        return static_cast<long long>(number ? *number : time_ / files_.settings.dayLength);
    }
    [[nodiscard]] const LawKind::Choice& choiceOf(const Town& town, const LawKind& law) const {
        const auto set = town.laws.find(law.name);
        return law.choices[set == town.laws.end() || set->second >= law.choices.size() ? law.usual : set->second];
    }

    void countDays(const Village& village, Town& town) {
        const long long now = today();
        if (town.day < 0 || town.day > now) town.day = now;
        if (town.day == now) return;
        for (long long day = std::max(town.day, now - mostDays); day < now; ++day) {
            countDay(village, town);
            countVisitors(village, town, day + 1);
        }
        town.day = now;
        tellAll(town, 0);
    }
    void countDay(const Village& village, Town& town) {
        double coins = 0, mood = 0, newcomers = rate(town.id, "newcomers");
        const auto payers = std::count_if(village.people.begin(), village.people.end(), [](const Person& one) { return one.age >= 18 && one.mood > angry && !isVisitor(one); });
        for (const auto& law : files_.laws) {
            const auto& choice = choiceOf(town, law);
            coins += choice.coins * static_cast<double>(payers);
            mood += choice.mood;
        }
        for (const auto& kind : files_.housing) {
            const int all = count(town, kind.name), counted = kind.most > 0 ? std::min(all, kind.most) : all;
            coins += kind.coins * counted;
            mood += kind.mood * counted;
        }
        town.treasury = std::max(town.treasury + coins, 0.0);
        if (mood != 0) people_->cheer(town.id, mood);
        if (chance_(random_) < newcomerChance * newcomers) welcome(town);
    }
    // Travelers sleep in a building for that, and go on after some days. Those who are hired stay as long as that lasts.
    void countVisitors(const Village& village, Town& town, long long day) {
        const TownSettings& kind = files_.settings;
        for (const auto& [number, one] : std::map(town.visitors)) {
            const std::string id = town.id + " " + std::to_string(number);
            const bool hired = std::any_of(village.people.begin(), village.people.end(), [&](const Person& who) { return who.id == id && who.hired > 0; });
            if (one.until > day || hired) continue;
            town.visitors.erase(number);
            people_->moveOut(town.id, number);
            if (network_->role() == NetworkRole::host) network_->send(channel, "gone;" + town.id + ";" + std::to_string(number));
        }
        if (kind.visitors.empty() || chance_(random_) >= kind.visitorChance) return;
        for (const auto& building : town.buildings) {
            if (building.kind != kind.visitorsNeed) continue;
            for (const auto& bed : building.beds) {
                if (std::any_of(town.visitors.begin(), town.visitors.end(), [&](const auto& other) { return other.second.bed == bed; })) continue;
                const int number = std::max(firstVisitor + static_cast<int>(day % 100000000), town.visitors.empty() ? 0 : town.visitors.rbegin()->first + 1);
                const std::string& job = kind.visitors[std::min(static_cast<std::size_t>(chance_(random_) * static_cast<double>(kind.visitors.size())), kind.visitors.size() - 1)];
                town.visitors[number] = {bed, job, day + kind.visitorStays};
                people_->settleIn(town.id, number, {.bed = bed, .job = job});
                return;
            }
        }
    }
    // Somebody comes to live in a bed that nobody has yet, in a house that players added.
    void welcome(Town& town) {
        for (const auto& one : town.buildings) {
            if (!one.added) continue;
            for (const auto& bed : one.beds) {
                if (std::any_of(town.newcomers.begin(), town.newcomers.end(), [&](const auto& other) { return other.second == bed; })) continue;
                const int number = town.newcomers.empty() ? firstNewcomer : town.newcomers.rbegin()->first + 1;
                town.newcomers[number] = bed;
                people_->settleIn(town.id, number, {.bed = bed});
                return;
            }
        }
    }

    // ---- Ranks and laws ----

    [[nodiscard]] std::size_t stepOf(const Town& town, const std::string& player) const {
        const auto found = town.ranks.find(player);
        for (std::size_t i = 0; found != town.ranks.end() && i < files_.ranks.size(); ++i) {
            if (files_.ranks[i].name == found->second) return i;
        }
        return 0;
    }
    [[nodiscard]] std::string rankOf(const Town& town, const std::string& player) const { return files_.ranks.empty() ? "" : files_.ranks[stepOf(town, player)].name; }
    [[nodiscard]] bool reaches(const Town& town, const std::string& player, const std::string& rank) const {
        for (std::size_t i = 0; i < files_.ranks.size(); ++i) {
            if (files_.ranks[i].name == rank) return stepOf(town, player) >= i && !isOutlaw(town, player);
        }
        return true;
    }
    [[nodiscard]] double heartsOf(const Town& town, const std::string& player) const {
        double sum = 0;
        for (const auto& person : peopleOf(town)) sum += people_->heartsFor(person.id, player);
        return sum;
    }
    [[nodiscard]] bool isOutlaw(const Town& town, const std::string& player) const { return !files_.settings.outlaw.empty() && heartsOf(town, player) < files_.settings.outlawBelow; }
    [[nodiscard]] std::vector<Person> peopleOf(const Town& town) const {
        const auto village = people_->villageAt({static_cast<double>(town.middle.x), static_cast<double>(town.middle.y), static_cast<double>(town.middle.z)}, 1);
        return village ? village->people : std::vector<Person>{};
    }

    struct Task {
        std::string text;
        bool done = false;
    };
    [[nodiscard]] std::vector<Task> tasksOf(const Town& town, const RankKind& rank, const std::string& player, bool own) const {
        std::vector<Task> all;
        const auto much = [&](const std::string& what, double now, double needed) {
            if (needed > 0) all.push_back({interface_->translate(what) + ": " + textOf(std::floor(now)) + " / " + textOf(needed), now >= needed});
        };
        much("Hearts of everybody together", heartsOf(town, player), rank.hearts);
        much("People", static_cast<double>(peopleOf(town).size()), rank.people);
        much("Buildings", static_cast<double>(town.buildings.size()), rank.buildings);
        for (const auto& need : rank.needs) all.push_back({interface_->translate(named(files_.housing, need)->title), count(town, need) > 0});
        // Only the computer of a player knows what that player did.
        if (!rank.when.empty() && own) all.push_back({rank.text.empty() ? rank.when : interface_->translate(rank.text), commands_->isSo(rank.when, {scene_, project_->player(), 0})});
        return all;
    }
    [[nodiscard]] static bool allDone(const std::vector<Task>& tasks) {
        return std::all_of(tasks.begin(), tasks.end(), [](const Task& one) { return one.done; });
    }

    static std::string withCoins(std::string text, double coins) {
        const std::string what = "<coins>";
        for (auto at = text.find(what); at != std::string::npos; at = text.find(what)) text.replace(at, what.size(), textOf(coins));
        return text;
    }

    // What a player wants, decided by the host: "add", "rank", "take", or "law/taxes/2".
    void decide(const std::string& id, const std::string& what, int number) {
        const auto found = towns_.find(id);
        if (found == towns_.end()) return;
        Town& town = found->second;
        const std::string player = nameOf(number);
        const int asked = number == network_->number() || network_->role() == NetworkRole::alone ? 0 : number;
        const ObjectId figure = asked == 0 ? project_->player() : network_->figure(number);
        const Scene* scene = world_->findScene(scene_);
        if (figure == 0 || !scene->has(figure)) return;
        const auto words = split(what, '/', 3);
        if (words.front() == "add") {
            if (searches_.size() > 4000) return;
            const Vec3 at = scene->placement(figure).position;
            searches_.push_front({id, RoomSearch(blockAt(at), doors_), true, false, asked});
        } else if (words.front() == "rank") {
            const std::size_t next = stepOf(town, player) + 1;
            if (next >= files_.ranks.size() || isOutlaw(town, player) || !allDone(tasksOf(town, files_.ranks[next], player, asked == 0))) return answer(asked, "There is still something to do for that");
            town.ranks[player] = files_.ranks[next].name;
            tellAll(town, 0);
            answer(asked, interface_->translate("You are now") + ": " + interface_->translate(files_.ranks[next].title));
            reward(asked, files_.ranks[next].reached);
        } else if (words.front() == "take") {
            const double coins = std::floor(town.treasury);
            if (!canTake(town, player) || coins < 1) return;
            town.treasury -= coins;
            tellAll(town, 0);
            reward(asked, withCoins(files_.settings.gives, coins));
        } else if (words.front() == "law") {
            const LawKind* law = named(files_.laws, partOf(words, 1));
            const auto choice = numberIn(partOf(words, 2));
            if (!law || !choice || *choice < 0 || *choice >= static_cast<double>(law->choices.size()) || !reaches(town, player, law->rank)) return;
            town.laws[law->name] = static_cast<std::size_t>(*choice);
            tellAll(town, 0);
        }
    }
    [[nodiscard]] bool canTake(const Town& town, const std::string& player) const {
        return !files_.settings.gives.empty() && reaches(town, player, files_.settings.takes) && (files_.settings.storage.empty() || count(town, files_.settings.storage) > 0);
    }
    void wants(const std::string& id, const std::string& what) {
        if (guest()) return network_->send(channel, "do;" + id + ";" + what);
        decide(id, what, network_->number());
    }

    // ---- Between computers ----
    // The host tells: "town;id" to begin again, "is;id;key;value", "said;text" and "gets;commands".
    // Guests ask: "do;id;add".

    void tellAll(const Town& town, int to) {
        if (network_->role() != NetworkRole::host) return;
        network_->send(channel, "town;" + town.id, to);
        for (const auto& [key, value] : linesOf(town)) network_->send(channel, "is;" + town.id + ";" + key + ";" + value, to);
    }
    void answer(int number, const std::string& text) {
        if (number != 0) return network_->send(channel, "said;" + text, number);
        note_ = interface_->translate(text);
        interface_->say(note_);
    }
    void reward(int number, const std::string& commands) {
        if (commands.empty()) return;
        if (number != 0) return network_->send(channel, "gets;" + commands, number);
        (void)commands_->run(commands, {scene_, project_->player(), 0});
    }
    void fromGuest(int number, const std::string& text) {
        const auto parts = split(text, ';', 3);
        const ObjectId figure = network_->figure(number);
        const Scene* scene = world_->findScene(scene_);
        const auto town = towns_.find(partOf(parts, 1));
        if (parts.front() != "do" || nameOf(number).empty() || figure == 0 || !scene->has(figure) || town == towns_.end()) return;
        const Vec3 at = scene->placement(figure).position;
        if (std::hypot(at.x - town->second.middle.x, at.z - town->second.middle.z) > files_.settings.reach * 1.5) return;
        decide(town->first, partOf(parts, 2), number);
    }
    void fromHost(const std::string& text) {
        const auto parts = split(text, ';', 4);
        if (parts.front() == "town") {
            Town& town = towns_[partOf(parts, 1)];
            const std::string id = partOf(parts, 1);
            const auto middle = numbers(id);
            if (id.empty() || !middle || middle->size() != 2) {
                towns_.erase(id);
                return;
            }
            const std::string name = town.name;
            town = {.id = id, .name = name, .middle = {(*middle)[0], 0, (*middle)[1]}};
            if (const auto village = people_->villageAt({static_cast<double>(town.middle.x), 0, static_cast<double>(town.middle.z)}, 1)) {
                town.name = village->of.name;
                town.middle = village->of.middle;
            }
        } else if (parts.front() == "is" && parts.size() == 4) {
            const auto town = towns_.find(parts[1]);
            if (town == towns_.end()) return;
            read(town->second, parts[2], parts[3]);
            if (parts[2].starts_with("newcomer/") || parts[2].starts_with("visitor/")) settleAll(town->second);
        } else if (parts.front() == "gone" && parts.size() == 3) {
            const auto number = numberIn(parts[2]);
            if (number && *number >= firstVisitor && *number < 1e9) people_->moveOut(parts[1], static_cast<int>(*number));
        } else if (parts.front() == "said") {
            answer(0, text.substr(5));
        } else if (parts.front() == "gets") {
            // Only what the files of this game give.
            const std::string commands = text.substr(5);
            const bool known = std::any_of(files_.ranks.begin(), files_.ranks.end(), [&](const RankKind& one) { return one.reached == commands; });
            if (known || isTaking(commands)) reward(0, commands);
        }
    }
    [[nodiscard]] bool isTaking(const std::string& commands) const {
        const auto at = files_.settings.gives.find("<coins>");
        if (at == std::string::npos || commands.compare(0, at, files_.settings.gives, 0, at) != 0) return false;
        const auto coins = numberIn(commands.substr(at, commands.find_first_not_of("0123456789", at) - at));
        return coins && *coins >= 0 && commands == withCoins(files_.settings.gives, *coins);
    }

    // ---- The menu ----

    void fill(MenuData& menu, const std::string& id) {
        menu.choices.clear();
        menu.text.clear();
        const auto found = towns_.find(id);
        if (found == towns_.end()) return;
        const Town& town = found->second;
        if (menu.tab == 0) fillVillage(menu, town);
        else if (menu.tab == 1) fillBuildings(menu, town);
        else if (menu.tab == 2) fillPeople(menu, town);
        else if (menu.tab == 3) fillRanks(menu, town);
        else fillLaws(menu, town);
        menu.choices.push_back({"Close", {}});
    }
    [[nodiscard]] std::string t(const std::string& text) const { return interface_->translate(text); }

    void fillVillage(MenuData& menu, const Town& town) {
        const auto people = peopleOf(town);
        double mood = 0;
        for (const auto& one : people) mood += one.mood;
        mood /= std::max<double>(static_cast<double>(people.size()), 1);
        const std::string title = isOutlaw(town, me()) ? files_.settings.outlaw : files_.ranks.empty() ? "" : files_.ranks[stepOf(town, me())].title;
        std::vector<MenuDetail> about{{MenuDetail::Look::title, titleOf(town)}};
        if (!title.empty()) about.push_back({MenuDetail::Look::usual, t("You are") + ": " + t(title)});
        about.push_back({MenuDetail::Look::usual, t("Hearts of everybody together") + ": " + textOf(std::round(heartsOf(town, me())))});
        about.push_back({});
        about.push_back({MenuDetail::Look::usual, t("People") + ": " + std::to_string(people.size())});
        about.push_back({MenuDetail::Look::usual, t("Mood") + ": " + t(mood < angry ? "angry" : mood < -10 ? "unhappy" : mood < 15 ? "fine" : mood < 45 ? "happy" : "very happy")});
        about.push_back({MenuDetail::Look::usual, t("Buildings") + ": " + std::to_string(town.buildings.size())});
        about.push_back({MenuDetail::Look::usual, t("Treasury") + ": " + textOf(std::floor(town.treasury))});
        if (!note_.empty()) {
            about.push_back({});
            about.push_back({MenuDetail::Look::good, note_});
        }
        menu.choices.push_back({t("Add the room where I stand"), [this, id = town.id] { wants(id, "add"); }, false});
        const bool can = canTake(town, me()) && town.treasury >= 1;
        std::string why;
        if (!files_.settings.takes.empty() && !reaches(town, me(), files_.settings.takes)) why = t(named(files_.ranks, files_.settings.takes)->title);
        else if (!files_.settings.storage.empty() && count(town, files_.settings.storage) == 0) why = t(named(files_.housing, files_.settings.storage)->title);
        if (!files_.settings.gives.empty()) {
            menu.choices.push_back({t("Empty the treasury") + (why.empty() ? "" : " (" + t("needs") + ": " + why + ")"), [this, id = town.id] { wants(id, "take"); }, false});
            menu.choices.back().dim = !can;
        }
        for (const auto& one : extras_) {
            if (one.shown()) menu.choices.push_back({t(one.title), one.chosen, false});
        }
        for (auto& one : menu.choices) one.details = [about] { return about; };
    }

    [[nodiscard]] std::string needsOf(const HousingKind& kind) const {
        std::string line;
        for (const auto& [name, count] : kind.needs) {
            const auto title = titles_.find(name);
            line += (line.empty() ? "" : ", ") + std::to_string(count) + " " + t(title == titles_.end() ? name : title->second);
        }
        return line;
    }
    void fillBuildings(MenuData& menu, const Town& town) {
        for (const auto& kind : files_.housing) {
            const int there = count(town, kind.name);
            menu.choices.push_back({t(kind.title) + (there > 0 ? " (" + std::to_string(there) + ")" : ""), {}, false});
            menu.choices.back().dim = there == 0;
            menu.choices.back().details = [this, &kind = kind, there] {
                std::vector<MenuDetail> all{{MenuDetail::Look::title, t(kind.title)}, {MenuDetail::Look::usual, t(kind.text)}, {}, {MenuDetail::Look::usual, t("Needs") + ": " + needsOf(kind)}};
                if (kind.mood != 0) all.push_back({kind.mood > 0 ? MenuDetail::Look::good : MenuDetail::Look::bad, t("Mood each day") + ": " + (kind.mood > 0 ? "+" : "") + textOf(kind.mood)});
                if (kind.coins != 0) all.push_back({kind.coins > 0 ? MenuDetail::Look::good : MenuDetail::Look::bad, t("Coins each day") + ": " + (kind.coins > 0 ? "+" : "") + textOf(kind.coins)});
                all.push_back({there > 0 ? MenuDetail::Look::good : MenuDetail::Look::bad, there > 0 ? t("In this village") + ": " + std::to_string(there) : t("Not in this village")});
                return all;
            };
        }
    }
    void fillPeople(MenuData& menu, const Town& town) {
        for (const auto& person : peopleOf(town)) {
            menu.choices.push_back({person.first + (person.family.empty() ? "" : " " + person.family) + ", " + std::to_string(person.age), {}, false});
            menu.choices.back().value = [this, id = person.id] { return textOf(std::round(people_->heartsFor(id, me()))) + " " + t("hearts"); };
        }
    }
    void fillRanks(MenuData& menu, const Town& town) {
        const std::size_t now = stepOf(town, me());
        if (isOutlaw(town, me())) menu.text = t("They do not like you here");
        for (std::size_t i = 0; i < files_.ranks.size(); ++i) {
            const RankKind& rank = files_.ranks[i];
            const bool ready = i == now + 1 && !isOutlaw(town, me()) && allDone(tasksOf(town, rank, me(), true));
            menu.choices.push_back({t(rank.title) + (i == now ? " (" + t("now") + ")" : ready ? " (" + t("ready") + ")" : ""), [this, id = town.id, ready] {
                if (ready) wants(id, "rank");
            }, false});
            menu.choices.back().dim = i > now && !ready;
            menu.choices.back().details = [this, &rank = rank, id = town.id] {
                std::vector<MenuDetail> all{{MenuDetail::Look::title, t(rank.title)}};
                if (!rank.text.empty() && rank.when.empty()) all.push_back({MenuDetail::Look::usual, t(rank.text)});
                if (const auto town = towns_.find(id); town != towns_.end()) {
                    for (const auto& task : tasksOf(town->second, rank, me(), true)) all.push_back({task.done ? MenuDetail::Look::good : MenuDetail::Look::bad, task.text});
                }
                for (const auto& law : files_.laws) {
                    if (law.rank == rank.name) all.push_back({MenuDetail::Look::usual, t("Decides about") + ": " + t(law.title)});
                }
                if (files_.settings.takes == rank.name) all.push_back({MenuDetail::Look::usual, t("Can empty the treasury")});
                return all;
            };
        }
    }
    void fillLaws(MenuData& menu, const Town& town) {
        for (const auto& law : files_.laws) {
            const bool can = reaches(town, me(), law.rank);
            const auto set = town.laws.find(law.name);
            const std::size_t now = set == town.laws.end() || set->second >= law.choices.size() ? law.usual : set->second;
            menu.choices.push_back({t(law.title) + (can ? "" : " (" + t("needs") + ": " + t(named(files_.ranks, law.rank)->title) + ")"), {}, false});
            MenuChoice& line = menu.choices.back();
            line.value = [this, title = law.choices[now].title] { return t(title); };
            if (can) {
                line.turned = [this, id = town.id, name = law.name, now, many = law.choices.size()](int by) { wants(id, "law/" + name + "/" + std::to_string((now + many + static_cast<std::size_t>(by + static_cast<int>(many))) % many)); };
            }
            line.details = [this, &law = law, now] {
                const auto& choice = law.choices[now];
                std::vector<MenuDetail> all{{MenuDetail::Look::title, t(law.title) + ": " + t(choice.title)}, {MenuDetail::Look::usual, t(law.text)}, {}};
                const auto amount = [&](const std::string& what, double value) {
                    if (value != 0) all.push_back({value > 0 ? MenuDetail::Look::good : MenuDetail::Look::bad, t(what) + ": " + (value > 0 ? "+" : "") + textOf(value)});
                };
                amount("Coins from each of them, each day", choice.coins);
                amount("Mood each day", choice.mood);
                for (const auto& [what, times] : choice.rates) all.push_back({times >= 1 ? MenuDetail::Look::good : MenuDetail::Look::bad, t(what == "newcomers" ? "Newcomers" : what == "weddings" ? "Weddings" : "Births") + ": " + textOf(std::round(times * 100)) + "%"});
                return all;
            };
        }
    }

    World* world_ = nullptr;
    Blocks* blocks_ = nullptr;
    WorldBuilding* building_ = nullptr;
    Commands* commands_ = nullptr;
    Interface* interface_ = nullptr;
    People* people_ = nullptr;
    Network* network_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    Subscription heard_, arrived_, changed_;

    TownFiles files_;
    std::vector<Extra> extras_;
    std::string scene_;
    std::map<std::string, Town> towns_;             // that were near a player
    std::map<std::string, std::string> kept_;       // from the saved game, about the others
    const BlockKinds* kinds_ = nullptr;             // that the sets below are for
    std::set<BlockId> doors_, beds_;
    std::map<std::string, std::set<BlockId>> needs_;
    std::deque<Search> searches_;
    std::map<std::string, std::vector<RoomSearch>> rooms_; // of each village, that the world made
    std::map<std::string, std::string> titles_;     // of blocks
    std::set<std::string> searched_;                // villages
    std::map<std::pair<std::string, BlockPlace>, double> again_; // buildings to look at again, and in how many seconds
    double time_ = 0, untilLook_ = 0;
    std::string note_;                              // what the menu says about the last wish
    std::mt19937 random_{std::random_device{}()};
    std::uniform_real_distribution<double> chance_{0, 1};
};

} // namespace

std::unique_ptr<Module> makeTowns() { return std::make_unique<TownsModule>(); }

} // namespace accursed

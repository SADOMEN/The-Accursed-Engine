// Made by AI
#include "accursed/raids/raids.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <sstream>

#include "accursed/blocks/blocks.hpp"
#include "accursed/building/building.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/day/day.hpp"
#include "accursed/factions/factions.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/network/network.hpp"
#include "accursed/people/people.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/project/game_part.hpp"
#include "accursed/project/project.hpp"
#include "accursed/project/text_file.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double looksEvery = 0.5;   // seconds between two looks at everything
constexpr double awakeWithin = 90;   // blocks from a village to the nearest player. Further away nothing happens
constexpr int totemWithin = 6;       // blocks from the middle of the village
constexpr int totemAbove = 8, totemBelow = 3;
constexpr double usesWithin = 8;     // blocks between a player and the totem that they claim
constexpr double standsWithin = 0.5; // of the reach, where those who want the totem stop
constexpr std::size_t guardsAtTotem = 2; // of the raiders
constexpr double huntsWithin = 8;    // blocks to a player, whom a raider goes after instead of the totem
constexpr double waitsFor = 12;     // seconds that a raider stands still before it is helped
constexpr int noNight = -1000;
constexpr const char* channel = "raids";

std::vector<std::string> parts(const std::string& text, char between, bool empty = false) {
    std::vector<std::string> all;
    std::istringstream words(text);
    for (std::string one; std::getline(words, one, between);) {
        if (one = trimmed(one); empty || !one.empty()) all.push_back(one);
    }
    return all;
}
bool isIn(const std::string& name, const std::vector<std::string>& all) { return std::find(all.begin(), all.end(), name) != all.end(); }

struct RaidsKind { // [raids]
    std::string file, players, totem; // players: the faction that they count as
    std::vector<std::string> villages;
    int line = 0, fewest = 1, many = 4, more = 1, waves = 3, keeps = 3;
    double reach = 8, takes = 25, at = 34, every = 50, lasts = 420, chance = 0, hour = 21, keepsEvery = 600, hearts = 0, cheer = 0;
    std::map<std::string, std::string> when; // commands on each computer that is there, by what happens
    bool there = false;
};
const std::vector<std::string> happens{"coming", "taken", "wave", "driven off", "saved", "claimed", "lost"};
struct RaidKind { // [raid <faction>]
    std::string file, totem, leader;
    std::vector<std::string> creatures;
    double comes = 0;
    int line = 0;
};

struct Now {
    TotemState is;
    double nextWave = 0, ends = 0, untilKeepers = 0;
    std::string against;          // the other side of the raid
    bool retakes = false;         // the raiders want back what was taken from them
    std::vector<std::string> creatures; // the names of the raiders, and of those who keep the totem afterwards
    std::set<std::string> claimers;     // players, by name. Empty is the one who owns the world
    int night = noNight;             // the last one on which somebody could have come
    struct Waits {
        Vec3 at;
        double since = 0;
    };
    std::map<std::string, Waits> waits; // where each raider was, and for how long
    std::vector<std::string> called; // people who were sent to the totem
};

class RaidsModule final : public Module, public Raids, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-raids", {0, 1}, {{"raids", {1, 0}}},
                {{"world", {1, 0}}, {"physics", {1, 0}}, {"blocks", {1, 1}}, {"commands", {1, 0}}, {"interface", {1, 0}}, {"gameplay", {1, 0}}, {"day", {1, 0}}, {"network", {1, 3}}, {"people", {1, 6}}, {"factions", {1, 1}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        physics_ = &kernel.get<Physics>();
        blocks_ = &kernel.get<Blocks>();
        commands_ = &kernel.get<Commands>();
        interface_ = &kernel.get<Interface>();
        day_ = &kernel.get<Day>();
        network_ = &kernel.get<Network>();
        people_ = &kernel.get<People>();
        factions_ = &kernel.get<Factions>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        heard_ = kernel.messages().subscribe<ChannelHeard>([this](const ChannelHeard& message) {
            if (message.channel == channel && project_ && scene()) guest() ? fromHost(message.text) : fromGuest(message.from, message.text);
        });
        commands_->add({"claim totem", "claim totem: the player begins to take the totem of this village, and has to stay with it", [this](const std::string&, const Doer&) {
            const TotemState* near = nearest(usesWithin);
            if (!near) return;
            if (near->holder == kind_.players || kind_.players.empty()) return interface_->say(interface_->translate("This totem belongs to") + ": " + titleOf(near->holder));
            if (guest()) network_->send(channel, "claim;" + near->village);
            else now_.at(near->village).claimers.insert("");
            interface_->say(interface_->translate("Stay here until the totem is yours"));
        }, [](const std::string& rest) {
            if (!rest.empty()) throw CommandError("'" + rest + "' does not belong here");
        }});
        commands_->add({"raid", "raid <faction>: those with a [raid] come for the totem of the nearest village now", [this](const std::string& rest, const Doer&) {
            const TotemState* near = nearest(awakeWithin);
            if (near && !guest()) (void)begin(std::string(near->village), rest);
        }, [this](const std::string& rest) {
            const auto found = raids_.find(rest);
            if (found == raids_.end() || found->second.creatures.empty()) throw CommandError("There is no [raid " + rest + "] with creatures");
        }});
        commands_->addReader([this](const std::string& name, const Doer&) { return read(name); });
        kernel.provide<Raids>(*this);
    }
    void stop() noexcept override {
        heard_.reset();
        parts_->remove(*this);
        project_ = nullptr;
        now_.clear();
    }

    // ---- The contract ----

    std::vector<TotemState> totems() const override {
        std::vector<TotemState> all;
        for (const auto& [id, one] : now_) all.push_back(one.is);
        return all;
    }
    bool begin(const std::string& village, const std::string& faction) override {
        const auto found = now_.find(village);
        const auto kind = raids_.find(faction);
        if (found == now_.end() || kind == raids_.end() || kind->second.creatures.empty() || guest()) return false;
        Now& one = found->second;
        if (!one.is.raiders.empty() || one.is.holder == faction) return false;
        one.is.raiders = faction;
        one.is.wave = 0;
        one.against = one.is.holder;
        one.retakes = false;
        one.ends = kind_.lasts;
        if (one.is.holder == one.is.home) one.creatures.clear(); // otherwise those who keep it are still there
        send(one, kind_.many, false);
        if (one.creatures.empty()) return calm(one), false;
        tell(one, "coming");
        return true;
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"raids", "raid"}; }
    void load(const GameData& game) override {
        RaidsKind kind;
        std::map<std::string, RaidKind> raids;
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "raids" && section.kind != "raid") continue;
            const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
            Fields fields(section);
            const auto number = [&](const std::string& key, double usual, double low, double high) {
                const double value = fields.number(key, usual);
                if (!(value >= low && value <= high)) wrong("'" + key + "' is out of range");
                return value;
            };
            if (section.kind == "raids") {
                if (kind.there) wrong("There can only be one [raids]");
                kind.there = true;
                kind.file = section.file;
                kind.line = section.line;
                kind.villages = parts(fields.text("villages", ""), ',');
                kind.totem = fields.text("totem", "");
                if (kind.totem.empty()) wrong("Say which block it is, such as: totem = totem");
                kind.players = fields.text("players", "");
                kind.reach = number("reach", kind.reach, 1, 30);
                kind.takes = number("takes", kind.takes, 0.5, 10000);
                kind.at = number("comes from", kind.at, 4, 80);
                kind.many = static_cast<int>(number("many", kind.many, 1, 50));
                kind.fewest = static_cast<int>(number("fewest", kind.fewest, 1, 50));
                kind.more = static_cast<int>(number("more", kind.more, 0, 50));
                kind.waves = static_cast<int>(number("waves", kind.waves, 1, 50));
                kind.every = number("every", kind.every, 1, 10000);
                kind.lasts = number("lasts", kind.lasts, 1, 100000);
                kind.chance = number("chance", kind.chance, 0, 1);
                kind.hour = number("hour", kind.hour, 0, 24);
                kind.keeps = static_cast<int>(number("keeps", kind.keeps, 0, 50));
                kind.keepsEvery = number("keeps every", kind.keepsEvery, 1, 100000);
                kind.hearts = number("hearts", kind.hearts, 0, 100);
                kind.cheer = number("cheer", kind.cheer, 0, 100);
                for (const auto& one : happens) kind.when[one] = fields.text("when " + one, "");
            } else {
                if (raids.contains(section.name)) wrong("There are two of these named '" + section.name + "'");
                RaidKind made{.file = section.file, .totem = fields.text("totem", ""), .leader = fields.text("leader", ""), .creatures = parts(fields.text("creatures", ""), ',')};
                made.comes = number("comes", 0, 0, 1e6);
                made.line = section.line;
                const auto named = [&](const std::string& what, const std::string& name) { return std::any_of(game.others.begin(), game.others.end(), [&](const auto& other) { return other.section.kind == what && other.section.name == name; }); };
                if (!named("faction", section.name)) wrong("There is no [faction " + section.name + "]");
                if (made.comes > 0 && made.creatures.empty()) wrong("'comes' needs 'creatures'");
                auto all = made.creatures;
                if (!made.leader.empty()) all.push_back(made.leader);
                for (const auto& creature : all) {
                    const bool known = std::any_of(game.scenes.begin(), game.scenes.end(), [&](const auto& one) {
                        return std::any_of(one.second.objects.begin(), one.second.objects.end(), [&](const ObjectData& object) { return object.name == creature; });
                    });
                    if (!known) wrong("There is no [object " + creature + "]");
                }
                raids.emplace(section.name, std::move(made));
            }
            fields.finish();
        }
        if (!raids.empty() && !kind.there) throw ProjectError(raids.begin()->second.file, raids.begin()->second.line, "This needs a [raids]");
        if (!kind.players.empty() && std::none_of(game.others.begin(), game.others.end(), [&](const auto& other) { return other.section.kind == "faction" && other.section.name == kind.players; })) throw ProjectError(kind.file, kind.line, "There is no [faction " + kind.players + "]");
        kind_ = std::move(kind);
        raids_ = std::move(raids);
        now_.clear();
    }
    void check(const GameData&) override {
        for (const auto& [name, line] : kind_.when) {
            try {
                if (!line.empty()) commands_->check(line);
            } catch (const std::exception& problem) {
                throw ProjectError(kind_.file, kind_.line, problem.what());
            }
        }
    }
    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
        now_.clear();
        untilLook_ = 0;
        const BlockGrid* grid = kind_.there ? blocks_->find(scene_) : nullptr;
        if (!grid) return;
        const auto known = [&](const std::string& block, const std::string& file, int line) {
            if (!block.empty() && !grid->kinds().find(block)) throw ProjectError(file, line, "There is no [block " + block + "]");
        };
        known(kind_.totem, kind_.file, kind_.line);
        for (const auto& [name, raid] : raids_) known(raid.totem, raid.file, raid.line);
    }
    void leave() override {
        project_ = nullptr;
        scene_.clear();
        now_.clear();
    }

    void save(SaveData& to) const override {
        for (const auto& [id, one] : now_) {
            const TotemState& is = one.is;
            if (is.holder == is.home && is.raiders.empty() && one.night == noNight) continue;
            std::ostringstream text;
            text << is.home << ';' << is.holder << ';' << is.raiders << ';' << is.wave << ';' << one.against << ';' << (one.retakes ? 1 : 0) << ';' << one.ends << ';' << one.nextWave << ';' << one.night << ';';
            for (const auto& name : one.creatures) text << name << '/';
            to["raids"][id] = text.str();
        }
        for (const auto& [id, text] : saved_) {
            if (!now_.contains(id)) to["raids"][id] = text; // nobody was near it since
        }
    }
    void restore(const SaveData& from) override {
        const auto found = from.find("raids");
        saved_ = found == from.end() ? std::map<std::string, std::string>{} : found->second;
    }

    void tick(double seconds) override {
        if (!kind_.there || !project_ || project_->paused() || !scene() || guest() || network_->role() == NetworkRole::joining) return;
        if ((untilLook_ += seconds) < looksEvery) return;
        const double passed = std::min(untilLook_, 2.0);
        untilLook_ = 0;
        look(passed);
    }

private:
    [[nodiscard]] bool guest() const { return network_->role() == NetworkRole::guest; }
    [[nodiscard]] const Scene* scene() const { return world_->findScene(scene_); }
    [[nodiscard]] static double away(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }
    [[nodiscard]] static Vec3 middleOf(const BlockPlace& place) { return {static_cast<double>(place.x), place.y + 0.5, static_cast<double>(place.z)}; }
    [[nodiscard]] std::string titleOf(const std::string& faction) const { return faction.empty() ? interface_->translate("nobody") : interface_->translate(factions_->title(faction)); }
    [[nodiscard]] std::string blockOf(const std::string& faction) const {
        const auto found = raids_.find(faction);
        return found == raids_.end() || found->second.totem.empty() ? kind_.totem : found->second.totem;
    }
    [[nodiscard]] bool isTotem(const std::string& block) const {
        return block == kind_.totem || std::any_of(raids_.begin(), raids_.end(), [&](const auto& one) { return one.second.totem == block; });
    }
    // For the player of this computer.
    [[nodiscard]] const TotemState* nearest(double within) const {
        if (!project_ || !scene() || !scene()->has(project_->player())) return nullptr;
        const Vec3 at = scene()->placement(project_->player()).position;
        const TotemState* found = nullptr;
        for (const auto& [id, one] : now_) {
            if (const double far = away(at, middleOf(one.is.place)); far <= within) {
                within = far;
                found = &one.is;
            }
        }
        return found;
    }

    std::optional<std::string> read(const std::string& name) const {
        if (!kind_.there || (!name.starts_with("totem") && !name.starts_with("raid"))) return std::nullopt;
        const TotemState* one = nearest(awakeWithin);
        const bool raided = one && !one->raiders.empty();
        if (name == "totem holder") return one ? titleOf(one->holder) : "none";
        if (name == "totem taker") return one && !one->taker.empty() ? titleOf(one->taker) : "none";
        if (name == "totem taken") return std::to_string(one ? static_cast<int>(std::ceil(one->share * 100)) : 0);
        if (name == "raiders") return raided ? titleOf(one->raiders) : "none";
        if (name == "raid wave") return std::to_string(raided ? one->wave : 0);
        if (name == "raid waves") return std::to_string(kind_.waves);
        if (name == "raid left") return std::to_string(raided ? one->left : 0);
        if (name == "raid village") {
            const auto village = one ? people_->village(one->village) : std::nullopt;
            return village && !village->of.name.empty() ? village->of.name : interface_->translate("the village");
        }
        return std::nullopt;
    }

    [[nodiscard]] std::vector<std::pair<std::string, Vec3>> players() const {
        std::vector<std::pair<std::string, Vec3>> all;
        if (scene()->has(project_->player())) all.push_back({"", scene()->placement(project_->player()).position});
        if (network_->role() != NetworkRole::host) return all;
        for (const auto& one : network_->players()) {
            const ObjectId figure = one.number == network_->number() ? 0 : network_->figure(one.number);
            if (figure != 0 && scene()->has(figure)) all.push_back({one.name, scene()->placement(figure).position});
        }
        return all;
    }

    // Whoever is with a totem now, and what that does to it.
    void look(double seconds) {
        const auto around = players();
        for (const auto& id : people_->villages()) {
            const auto village = people_->village(id);
            if (!village || village->people.empty() || (!kind_.villages.empty() && !isIn(village->of.kind, kind_.villages))) continue;
            const Vec3 middle = middleOf(village->of.middle);
            if (std::none_of(around.begin(), around.end(), [&](const auto& one) { return away(one.second, middle) <= awakeWithin; })) continue;
            const auto place = findTotem(id, village->of.middle);
            if (!place) {
                now_.erase(id);
                continue;
            }
            Now& one = nowOf(*village);
            one.is.place = *place;
            blockFor(one);
            const std::string holder = one.is.holder;
            stand(one, seconds, around);
            if (!project_ || !scene()) return;
            raid(one, seconds, around.size());
            if (!project_ || !scene()) return;
            comeAtNight(one);
            lead(one, *village, around);
            if (holder != one.is.holder) blockFor(one);
        }
        inform();
    }
    [[nodiscard]] std::optional<BlockPlace> findTotem(const std::string& id, const BlockPlace& middle) const {
        const BlockGrid* grid = blocks_->find(scene_);
        if (!grid) return std::nullopt;
        const auto is = [&](const BlockPlace& at) {
            const BlockId block = grid->at(at);
            return block != air && isTotem(grid->kinds().kind(block).name);
        };
        if (const auto known = now_.find(id); known != now_.end() && is(known->second.is.place)) return known->second.is.place;
        for (int y = middle.y + totemAbove; y >= middle.y - totemBelow; --y) {
            for (int x = middle.x - totemWithin; x <= middle.x + totemWithin; ++x) {
                for (int z = middle.z - totemWithin; z <= middle.z + totemWithin; ++z) {
                    if (is({x, y, z})) return BlockPlace{x, y, z};
                }
            }
        }
        return std::nullopt;
    }
    Now& nowOf(const Village& village) {
        if (const auto found = now_.find(village.id); found != now_.end()) return found->second;
        Now one;
        one.is.village = village.id;
        one.is.home = one.is.holder = factions_->ofPerson(village.people.front());
        if (const auto kept = saved_.find(village.id); kept != saved_.end()) {
            const auto all = parts(kept->second, ';', true);
            const auto number = [&](std::size_t which) { return numberIn(all[which]).value_or(0); };
            if (all.size() >= 9) {
                one.is.home = all[0];
                one.is.holder = all[1];
                one.is.raiders = raids_.contains(all[2]) ? all[2] : "";
                one.is.wave = static_cast<int>(number(3));
                one.against = all[4];
                one.retakes = number(5) > 0;
                one.ends = number(6);
                one.nextWave = number(7);
                one.night = static_cast<int>(number(8));
                if (all.size() > 9) one.creatures = parts(all[9], '/');
            }
        }
        return now_.emplace(village.id, std::move(one)).first->second;
    }
    // The totem shows whose it is.
    void blockFor(const Now& one) {
        const BlockGrid* grid = blocks_->find(scene_);
        const auto wanted = grid ? grid->kinds().find(blockOf(one.is.holder)) : std::nullopt;
        if (wanted && grid->at(one.is.place) != *wanted) blocks_->setBlock(scene_, one.is.place, *wanted, grid->turnAt(one.is.place));
    }

    void stand(Now& one, double seconds, const std::vector<std::pair<std::string, Vec3>>& around) {
        const Vec3 totem = middleOf(one.is.place);
        std::map<std::string, int> there; // factions
        for (const auto& object : project_->objects()) {
            if (!object.data || !object.data->npc || !scene()->has(object.id) || away(scene()->placement(object.id).position, totem) > kind_.reach) continue;
            if (const auto person = people_->who(object.id); person && !people_->fights(person->id)) continue;
            if (const std::string side = factions_->of(object.id); !side.empty()) ++there[side];
        }
        std::set<std::string> claiming;
        for (const auto& [name, at] : around) {
            if (away(at, totem) > kind_.reach) continue;
            const bool claims = one.claimers.contains(name);
            if (claims) claiming.insert(name);
            if (claims || one.is.holder == kind_.players) ++there[kind_.players];
            else if (one.is.holder == one.is.home) ++there[one.is.holder]; // a guest of theirs, who helps them
        }
        one.claimers = std::move(claiming); // whoever goes away has to begin again
        std::string taker;
        int most = 0;
        for (const auto& [side, many] : there) {
            const bool wants = side != one.is.holder && (factions_->attacks(side, one.is.holder) || side == kind_.players || side == one.is.home || side == one.against);
            // One alone who only came by does not take it. Players and those who live there can.
            if (many < kind_.fewest && side != one.is.home && side != kind_.players) continue;
            if (!wants || many <= most) continue;
            taker = side;
            most = many;
        }
        const bool held = there.contains(one.is.holder);
        if (!taker.empty() && held) return; // they have to fight for it first
        if (taker.empty() || taker != one.is.taker) {
            one.is.share -= seconds / kind_.takes;
            if (one.is.share <= 0) {
                one.is.share = 0;
                one.is.taker = taker;
            }
            return;
        }
        one.is.share += seconds / kind_.takes;
        if (one.is.share >= 1) taken(one);
    }
    // Whoever takes the totem begins a raid: their own on the village, or that of those who want it back.
    void taken(Now& one) {
        const std::string by = one.is.taker, from = one.is.holder;
        one.is.holder = by;
        one.is.taker.clear();
        one.is.share = 0;
        one.claimers.clear();
        if (one.is.wave > 0) { // during one it only decides who has it now
            if (one.retakes && by == one.is.raiders) end(one);
            return;
        }
        const auto able = [&](const std::string& side) {
            const auto found = raids_.find(side);
            return found != raids_.end() && !found->second.creatures.empty();
        };
        const bool visitors = by != one.is.home && by != kind_.players;
        const std::string raiders = visitors && able(by) ? by : able(from) ? from : "";
        if (raiders.empty()) {
            calm(one);
            return tell(one, visitors ? "lost" : by == one.is.home ? "saved" : "claimed");
        }
        // Those who kept the totem until now belong to it, and so do those who came for it.
        one.is.raiders = raiders;
        one.retakes = raiders == from;
        one.against = one.retakes ? by : from;
        one.is.wave = 0;
        one.nextWave = 0;
        one.ends = kind_.lasts;
        tell(one, "taken");
    }
    void raid(Now& one, double seconds, std::size_t many) {
        std::erase_if(one.creatures, [&](const std::string& name) {
            const PlacedObject* object = project_->find(name);
            return !object || !scene()->has(object->id);
        });
        std::erase_if(one.waits, [&](const auto& waits) { return !isIn(waits.first, one.creatures); });
        one.is.left = one.creatures.size();
        if (one.is.raiders.empty()) return keep(one, seconds);
        one.ends -= seconds;
        if (one.is.wave == 0 && one.against == one.is.holder && !one.retakes) { // they are only on their way
            if (one.creatures.empty()) {
                calm(one);
                tell(one, "driven off");
            } else if (one.ends <= 0) {
                goAway(one);
                calm(one);
            }
            return;
        }
        one.nextWave -= seconds;
        if (one.is.wave < kind_.waves && (one.nextWave <= 0 || (one.is.wave > 0 && one.creatures.empty()))) {
            ++one.is.wave;
            one.nextWave = kind_.every;
            send(one, kind_.many + kind_.more * static_cast<int>(many > 0 ? many - 1 : 0), one.is.wave == kind_.waves);
            one.is.left = one.creatures.size();
            tell(one, "wave");
            return;
        }
        if (one.ends <= 0 || (one.is.wave >= kind_.waves && one.creatures.empty())) end(one);
    }
    void end(Now& one) {
        const bool beaten = one.creatures.empty();
        if (beaten) one.is.holder = one.against;
        const bool lost = one.is.holder == one.is.raiders;
        const std::string what = lost ? "lost" : one.is.holder == one.is.home ? "saved" : "claimed";
        if (!lost || one.is.holder == one.is.home) goAway(one);
        one.untilKeepers = kind_.keepsEvery;
        calm(one);
        if (kind_.cheer > 0) people_->cheer(one.is.village, one.is.holder == one.is.home ? kind_.cheer : -kind_.cheer);
        if (what == "saved" && kind_.hearts > 0) {
            const auto village = people_->village(one.is.village);
            for (const auto& [name, at] : players()) {
                if (!village || away(at, middleOf(one.is.place)) > awakeWithin) continue;
                for (const auto& person : village->people) people_->addHeartsFor(person.id, name, kind_.hearts);
            }
        }
        tell(one, what);
    }
    void calm(Now& one) {
        one.is.raiders.clear();
        one.is.wave = 0;
        one.retakes = false;
        one.against.clear();
    }
    // A village that others hold has some of them around its totem.
    void keep(Now& one, double seconds) {
        if (one.is.holder == one.is.home || one.is.holder == kind_.players) return;
        if ((one.untilKeepers -= seconds) > 0) return;
        one.untilKeepers = kind_.keepsEvery;
        const int missing = kind_.keeps - static_cast<int>(one.creatures.size());
        if (missing > 0) send(one, missing, false);
    }
    void goAway(Now& one) {
        const auto names = std::exchange(one.creatures, {});
        for (const auto& name : names) {
            const PlacedObject* object = project_->find(name);
            if (object && scene()->has(object->id)) (void)commands_->run("disappear", {scene_, project_->player(), object->id});
        }
    }
    void comeAtNight(Now& one) {
        if (kind_.chance <= 0 || !day_->here()) return;
        const double hours = day_->hours();
        const int night = static_cast<int>(std::floor((hours - kind_.hour) / 24));
        if (night == one.night) return;
        const bool first = one.night == noNight;
        one.night = night;
        // Only in the first hours after that, and not when somebody just found the village.
        if (first || hours - kind_.hour - night * 24.0 > 3 || !one.is.raiders.empty() || std::uniform_real_distribution<double>(0, 1)(random_) >= kind_.chance) return;
        double all = 0;
        const auto share = [&](const auto& raid) { return raid.first != one.is.holder && factions_->attacks(raid.first, one.is.holder) ? raid.second.comes : 0.0; };
        for (const auto& raid : raids_) all += share(raid);
        if (all <= 0) return;
        double at = std::uniform_real_distribution<double>(0, all)(random_);
        for (const auto& raid : raids_) {
            if (const double own = share(raid); own > 0 && (at -= own) <= 0) {
                (void)begin(one.is.village, raid.first);
                return;
            }
        }
    }

    // So many come from one side of the village.
    void send(Now& one, int many, bool leader) {
        const std::string& faction = one.is.raiders.empty() ? one.is.holder : one.is.raiders;
        const auto found = raids_.find(faction);
        if (found == raids_.end() || found->second.creatures.empty()) return;
        std::vector<std::string> bag;
        std::uniform_real_distribution<double> turn(0, 6.28318), aside(-5, 5);
        std::optional<Vec3> from;
        for (int i = 0; i < 24 && !from; ++i) {
            const double angle = turn(random_), far = one.is.raiders.empty() ? kind_.reach * standsWithin : kind_.at;
            from = groundAt(one.is.place.x + std::cos(angle) * far, one.is.place.z + std::sin(angle) * far, one.is.place.y);
        }
        if (!from) return;
        for (int i = 0; i < many + (leader && !found->second.leader.empty() ? 1 : 0); ++i) {
            if (bag.empty()) {
                bag = found->second.creatures;
                std::shuffle(bag.begin(), bag.end(), random_);
            }
            std::string name = found->second.leader;
            if (i < many) {
                name = bag.back();
                bag.pop_back();
            }
            std::optional<Vec3> at;
            for (int tries = 0; tries < 8 && !at; ++tries) at = groundAt(from->x + aside(random_), from->z + aside(random_), static_cast<int>(from->y));
            Vec3 feet = at.value_or(*from);
            for (const auto& object : scene_.empty() ? std::vector<ObjectData>{} : project_->game().scenes.at(scene_).objects) {
                if (object.name == name) feet.y += (object.body ? object.body->size.y : 2) / 2 + 0.05;
            }
            const ObjectId made = project_->make(name, &feet);
            for (const auto& object : project_->objects()) {
                if (object.id == made) one.creatures.push_back(object.name);
            }
        }
    }
    [[nodiscard]] std::optional<Vec3> groundAt(double x, double z, int near) const {
        const BlockGrid* grid = blocks_->find(scene_);
        const BlockPlace at = blockAt({x, static_cast<double>(near), z});
        const auto isAir = [&](int y) { return grid->at({at.x, y, at.z}) == air; };
        // From above, so that nobody comes out of a cave.
        for (int y = near + 24; grid && y > near - 24; --y) {
            const BlockId below = grid->at({at.x, y - 1, at.z});
            if (below == air) continue;
            const BlockKind& kind = grid->kinds().kind(below);
            if (!kind.fluid.empty()) return std::nullopt;
            if (!kind.solid) continue;
            if (isAir(y + 1) && isAir(y + 2) && (isAir(y) || !grid->kinds().kind(grid->at({at.x, y, at.z})).solid)) return Vec3{static_cast<double>(at.x), static_cast<double>(y), static_cast<double>(at.z)};
            return std::nullopt;
        }
        return std::nullopt;
    }

    // Somebody who found no way for a while, such as at the bottom of a hole, gets out of there.
    void help(ObjectId object, Now::Waits& waits, const Vec3& at, const Vec3& totem, bool stays, double most) {
        if (stays || away(waits.at, at) > 1.5) waits = {at, 0};
        else if ((waits.since += looksEvery) >= most) {
            waits.since = 0;
            for (int tries = 0; tries < 12; ++tries) {
                std::uniform_real_distribution<double> part(0.3, 0.6), aside(-4, 4);
                const double along = part(random_);
                const auto to = groundAt(at.x + (totem.x - at.x) * along + aside(random_), at.z + (totem.z - at.z) * along + aside(random_), static_cast<int>(totem.y));
                if (!to) continue;
                Scene* now = world_->findScene(scene_);
                Placement place = now->placement(object);
                place.position = {to->x, to->y + physics_->body(scene_, object).size.y / 2 + 0.05, to->z};
                now->place(object, place);
                return;
            }
        }
    }

    // Raiders go to the totem, and so do those of the village who fight.
    void lead(Now& one, const Village& village, const std::vector<std::pair<std::string, Vec3>>& around) {
        const Vec3 totem = middleOf(one.is.place);
        const auto close = [&](const Vec3& at) { return std::hypot(at.x - totem.x, at.z - totem.z) <= kind_.reach * standsWithin; };
        // Once they have the totem some stay with it, and the others go after those who live there.
        std::vector<Vec3> homes;
        if (one.is.wave > 0 && one.is.holder == one.is.raiders) {
            for (const auto& [object, person] : people_->here()) {
                if (scene()->has(object) && std::any_of(village.people.begin(), village.people.end(), [&](const Person& other) { return other.id == person.id; })) homes.push_back(scene()->placement(object).position);
            }
        }
        for (std::size_t i = 0; i < one.creatures.size(); ++i) {
            const std::string& name = one.creatures[i];
            const PlacedObject* object = project_->find(name);
            if (!object || !object->data || !scene()->has(object->id)) continue;
            const Vec3 at = scene()->placement(object->id).position;
            if (factions_->fighting(object->id)) { // that can take a while, but not when a wall is in between
                help(object->id, one.waits[name], at, totem, false, waitsFor * 2);
                continue;
            }
            const std::optional<Vec3> after = !homes.empty() && i >= guardsAtTotem ? std::optional(homes[i % homes.size()]) : std::nullopt;
            const bool hunts = std::any_of(around.begin(), around.end(), [&](const auto& player) { return away(player.second, at) <= std::min(object->data->chases, huntsWithin); });
            if (hunts) project_->direct(object->id, std::nullopt);
            else if (after) {
                project_->direct(object->id, Errand{.goal = after, .determined = true});
                one.waits.erase(name);
                continue;
            } else project_->direct(object->id, close(at) ? Errand{} : Errand{.goal = totem, .determined = true});
            help(object->id, one.waits[name], at, totem, close(at), hunts ? waitsFor * 2 : waitsFor);
        }
        const bool alarm = !one.is.raiders.empty() || !one.is.taker.empty();
        for (const auto& id : one.called) people_->setTrip(id, std::nullopt);
        one.called.clear();
        if (!alarm || factions_->ofPerson(village.people.front()) == one.is.raiders) return;
        for (const auto& person : village.people) {
            if (!people_->fights(person.id)) continue;
            people_->setTrip(person.id, Trip{.goal = {totem.x, static_cast<double>(one.is.place.y), totem.z}});
            one.called.push_back(person.id);
        }
    }

    // ---- What everybody gets to know ----

    void tell(const Now& one, const std::string& what) {
        inform(); // so that guests know who it is about
        for (const auto& [name, at] : players()) {
            if (away(at, middleOf(one.is.place)) > awakeWithin) continue;
            if (name.empty()) {
                (void)commands_->run(kind_.when.at(what), {scene_, project_->player(), 0});
                if (!project_ || !scene()) return;
            } else {
                for (const auto& player : network_->players()) {
                    if (player.name == name) network_->send(channel, "when;" + what, player.number);
                }
            }
        }
    }
    void inform() {
        if (network_->role() != NetworkRole::host) return;
        if (network_->players().size() < 2) return last_.clear();
        for (const auto& [id, one] : now_) {
            const TotemState& is = one.is;
            std::ostringstream text;
            text << "is;" << id << ';' << is.place.x << ' ' << is.place.y << ' ' << is.place.z << ';' << is.home << ';' << is.holder << ';' << is.taker << ';' << std::lround(is.share * 100) << ';' << is.raiders << ';' << is.wave << ';' << is.left;
            std::string& last = last_[id];
            // Now and then also when nothing changed, for those who came later.
            if (last == text.str() && std::uniform_int_distribution<int>(0, 9)(random_) > 0) continue;
            last = text.str();
            network_->send(channel, last);
        }
    }
    void fromHost(const std::string& text) {
        const auto all = parts(text, ';', true);
        if (all.size() == 2 && all[0] == "when" && kind_.when.contains(all[1])) {
            (void)commands_->run(kind_.when.at(all[1]), {scene_, project_->player(), 0});
        } else if (all.size() == 10 && all[0] == "is") {
            TotemState& is = now_[all[1]].is;
            is.village = all[1];
            std::istringstream(all[2]) >> is.place.x >> is.place.y >> is.place.z;
            is.home = all[3];
            is.holder = all[4];
            is.taker = all[5];
            is.share = numberIn(all[6]).value_or(0) / 100;
            is.raiders = all[7];
            is.wave = static_cast<int>(numberIn(all[8]).value_or(0));
            is.left = static_cast<std::size_t>(std::max(numberIn(all[9]).value_or(0), 0.0));
        }
    }
    void fromGuest(int number, const std::string& text) {
        const auto all = parts(text, ';');
        const auto found = all.size() == 2 && all[0] == "claim" ? now_.find(all[1]) : now_.end();
        if (found == now_.end()) return;
        for (const auto& one : network_->players()) {
            if (one.number == number) found->second.claimers.insert(one.name);
        }
    }

    World* world_ = nullptr;
    Physics* physics_ = nullptr;
    Blocks* blocks_ = nullptr;
    Commands* commands_ = nullptr;
    Interface* interface_ = nullptr;
    Day* day_ = nullptr;
    Network* network_ = nullptr;
    People* people_ = nullptr;
    Factions* factions_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    Subscription heard_;
    std::string scene_;
    RaidsKind kind_;
    std::map<std::string, RaidKind> raids_; // by faction
    std::map<std::string, Now> now_;        // by village
    std::map<std::string, std::string> saved_, last_;
    double untilLook_ = 0;
    std::mt19937 random_{std::random_device{}()};
};

} // namespace

std::unique_ptr<Module> makeRaids() { return std::make_unique<RaidsModule>(); }

} // namespace accursed

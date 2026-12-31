// Made by AI
#include "accursed/bosses/bosses.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <random>
#include <sstream>
#include <vector>

#include "accursed/blocks/blocks.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/network/network.hpp"
#include "accursed/project/game_part.hpp"
#include "accursed/project/project.hpp"
#include "accursed/project/text_file.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double seenWithin = 40;    // blocks at which a boss is on the screen
constexpr double fightsWithin = 24;  // blocks to a player at which it uses its moves
constexpr double usesWithin = 8;     // blocks between a guest and the place of their rite
constexpr double blinkLeast = 3, blinkMost = 7; // blocks from the player
constexpr const char* channel = "bosses";

struct BossKind { // [boss]
    std::string name, file, object, title, life = "life";
    int line = 0;
    std::vector<std::string> moves, rageMoves; // commands
    double every = 6, rageEvery = 3, rageBelow = 0; // seconds, seconds, and a part of its life
    std::string whenRaging, shownWhen;
};
struct RiteKind { // [rite]
    std::string name, file, title, when, whenText, does;
    int line = 0, reach = 5;
    std::vector<std::pair<std::string, int>> needs; // blocks
    bool takes = true; // the block that it begins with
};

std::vector<std::string> parts(const std::string& text, char between) {
    std::vector<std::string> all;
    std::istringstream words(text);
    for (std::string one; std::getline(words, one, between);) {
        if (one = trimmed(one); !one.empty()) all.push_back(one);
    }
    return all;
}
[[noreturn]] void wrong(const Section& section, const std::string& what) { throw ProjectError(section.file, section.line, what); }
double within(const Section& section, Fields& fields, const std::string& key, double usual, double least, double most) {
    const double value = fields.number(key, usual);
    if (!(value >= least && value <= most)) wrong(section, "'" + key + "' is out of range");
    return value;
}

BossKind readBoss(const Section& section) {
    Fields fields(section);
    BossKind made{.name = section.name, .file = section.file, .line = section.line};
    if (made.name.empty()) wrong(section, "This needs a name, such as [boss reaper]");
    made.object = fields.text("object", made.name);
    made.title = fields.text("title", made.name);
    made.life = fields.text("life", made.life);
    made.moves = parts(fields.text("moves", ""), '|');
    made.every = within(section, fields, "every", made.every, 0.2, 1000);
    made.rageBelow = within(section, fields, "rages below", made.rageBelow, 0, 1);
    made.rageMoves = parts(fields.text("rage moves", ""), '|');
    made.rageEvery = within(section, fields, "rage every", made.every / 2, 0.2, 1000);
    made.whenRaging = fields.text("when raging", "");
    made.shownWhen = fields.text("shown when", "");
    if (made.moves.empty()) wrong(section, "Say what it does, such as: moves = blink | make wisp here");
    fields.finish();
    return made;
}
RiteKind readRite(const Section& section) {
    Fields fields(section);
    RiteKind made{.name = section.name, .file = section.file, .line = section.line};
    if (made.name.empty() || made.name.find(';') != std::string::npos) wrong(section, "This needs a name without a ;, such as [rite reaper]");
    made.title = fields.text("title", made.name);
    for (const auto& one : parts(fields.text("needs", ""), ',')) {
        const auto space = one.find(' ');
        const auto count = space == std::string::npos ? std::nullopt : numberIn(one.substr(0, space));
        if (!count || *count < 1 || *count > 1000) wrong(section, "'needs' has numbers and blocks, such as: 9 obsidian, 3 torch");
        made.needs.push_back({trimmed(one.substr(space + 1)), static_cast<int>(*count)});
    }
    made.reach = static_cast<int>(within(section, fields, "reach", made.reach, 1, 16));
    made.when = fields.text("when", "");
    made.whenText = fields.text("when not", "It is not the right time");
    made.does = fields.text("does", "");
    made.takes = fields.yes("takes", made.takes);
    if (made.does.empty()) wrong(section, "Say what happens, such as: does = make reaper here");
    fields.finish();
    return made;
}

class BossesModule final : public Module, public Bosses, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-bosses", {0, 1}, {{"bosses", {1, 0}}},
                {{"world", {1, 0}}, {"blocks", {1, 1}}, {"commands", {1, 0}}, {"interface", {1, 0}}, {"gameplay", {1, 0}}, {"network", {1, 3}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        blocks_ = &kernel.get<Blocks>();
        commands_ = &kernel.get<Commands>();
        interface_ = &kernel.get<Interface>();
        gameplay_ = &kernel.get<Gameplay>();
        network_ = &kernel.get<Network>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        heard_ = kernel.messages().subscribe<ChannelHeard>([this](const ChannelHeard& message) {
            if (message.channel == channel && project_ && scene()) guest() ? fromHost(message.text) : fromGuest(message.from, message.text);
        });
        commands_->add({"rite", "rite <rite>: does a [rite] at this block, when everything that it needs is around it", [this](const std::string& rest, const Doer& doer) {
            const RiteKind* kind = riteNamed(rest);
            if (!kind || !project_ || !doer.at) return;
            if (const std::string needs = missing(rest, *doer.at); !needs.empty()) return interface_->say(needs);
            const BlockPlace place = blockAt(*doer.at);
            if (guest()) network_->send(channel, "rite;" + rest + ";" + std::to_string(place.x) + ";" + std::to_string(place.y) + ";" + std::to_string(place.z));
            else begin(*kind, place);
        }, [this](const std::string& rest) {
            if (!riteNamed(rest)) throw CommandError("There is no [rite " + rest + "]");
        }});
        commands_->add({"blink", "blink: the creature that does this is suddenly somewhere else, close to a player", [this](const std::string&, const Doer& doer) {
            if (!project_ || !scene() || doer.object == 0 || !scene()->has(doer.object)) return;
            if (!guest()) return blink(doer.object, doer.player);
            for (const auto& one : project_->objects()) {
                if (one.id == doer.object) network_->send(channel, "blink;" + network_->nameThere(one.name));
            }
        }, [](const std::string& rest) {
            if (!rest.empty()) throw CommandError("'" + rest + "' does not belong here");
        }});
        commands_->addReader([this](const std::string& name, const Doer&) -> std::optional<std::string> {
            if (bosses_.empty() || (name != "boss" && name != "boss life")) return std::nullopt;
            const auto [object, kind] = nearest();
            if (!object) return name == "boss" ? "none" : "0";
            return name == "boss" ? interface_->translate(kind->title) : std::to_string(static_cast<int>(std::ceil(lifeOf(*object, *kind) * 100)));
        });
        kernel.provide<Bosses>(*this);
    }
    void stop() noexcept override {
        heard_.reset();
        parts_->remove(*this);
        bosses_.clear();
        rites_.clear();
        fights_.clear();
        project_ = nullptr;
    }

    // ---- The contract ----

    ObjectId near() const override {
        const auto found = nearest();
        return found.first ? found.first->id : 0;
    }
    std::string missing(const std::string& rite, const Vec3& at) const override {
        const RiteKind* kind = riteNamed(rite);
        const BlockGrid* grid = project_ ? blocks_->find(scene_) : nullptr;
        if (!kind || !grid) return interface_->translate("This does nothing here");
        const BlockPlace middle = blockAt(at);
        std::map<std::string, int> there;
        for (int x = middle.x - kind->reach; x <= middle.x + kind->reach; ++x) {
            for (int y = middle.y - kind->reach; y <= middle.y + kind->reach; ++y) {
                for (int z = grid->flat() ? middle.z : middle.z - kind->reach; z <= (grid->flat() ? middle.z : middle.z + kind->reach); ++z) {
                    if (const BlockId block = grid->at({x, y, z}); block != air) ++there[grid->kinds().kind(block).name];
                }
            }
        }
        std::string all;
        for (const auto& [block, count] : kind->needs) {
            const int left = count - there[block];
            if (left > 0) all += (all.empty() ? "" : ", ") + std::to_string(left) + " " + titleOf(block);
        }
        if (!all.empty()) return interface_->translate("Around this has to be") + ": " + all;
        if (!kind->when.empty() && !commands_->isSo(kind->when, {scene_, project_->player(), 0, at})) return interface_->translate(kind->whenText);
        return "";
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"boss", "rite"}; }
    void load(const GameData& game) override {
        std::vector<BossKind> bosses;
        std::vector<RiteKind> rites;
        for (const auto& [scene, section] : game.others) {
            const auto twice = [&, &here = section](const auto& all) {
                if (std::any_of(all.begin(), all.end(), [&](const auto& one) { return one.name == here.name; })) wrong(here, "There are two of these named '" + here.name + "'");
            };
            if (section.kind == "boss") {
                twice(bosses);
                bosses.push_back(readBoss(section));
            } else if (section.kind == "rite") {
                twice(rites);
                rites.push_back(readRite(section));
            }
        }
        bosses_ = std::move(bosses);
        rites_ = std::move(rites);
        fights_.clear();
    }
    void check(const GameData& game) override {
        const auto checked = [&](const std::string& line, const std::string& file, int at) {
            try {
                if (!line.empty()) commands_->check(line);
            } catch (const std::exception& problem) {
                throw ProjectError(file, at, problem.what());
            }
        };
        for (const auto& boss : bosses_) {
            for (const auto* moves : {&boss.moves, &boss.rageMoves}) {
                for (const auto& move : *moves) checked(move, boss.file, boss.line);
            }
            checked(boss.whenRaging, boss.file, boss.line);
            if (!boss.shownWhen.empty()) checked("if " + boss.shownWhen + ": pause", boss.file, boss.line);
            if (!gameplay_->values().contains(boss.life)) throw ProjectError(boss.file, boss.line, "There is no [value " + boss.life + "]");
            const bool known = std::any_of(game.scenes.begin(), game.scenes.end(), [&](const auto& scene) {
                return std::any_of(scene.second.objects.begin(), scene.second.objects.end(), [&](const ObjectData& one) { return one.name == boss.object; });
            });
            if (!known) throw ProjectError(boss.file, boss.line, "There is no [object " + boss.object + "]");
        }
        for (const auto& rite : rites_) {
            checked(rite.does, rite.file, rite.line);
            if (!rite.when.empty()) checked("if " + rite.when + ": pause", rite.file, rite.line);
        }
    }
    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
        fights_.clear();
        const BlockGrid* grid = blocks_->find(scene_);
        for (const auto& rite : rites_) {
            for (const auto& [block, count] : rite.needs) {
                if (grid && !grid->kinds().find(block)) throw ProjectError(rite.file, rite.line, "There is no [block " + block + "]");
            }
        }
    }
    void leave() override {
        project_ = nullptr;
        scene_.clear();
        fights_.clear();
    }
    void removed(const PlacedObject& object) override { fights_.erase(object.id); }

    void tick(double seconds) override {
        if (bosses_.empty() || !project_ || !scene() || project_->paused()) return;
        struct Turn {
            ObjectId object, whom;
            std::string name, commands;
        };
        std::vector<Turn> turns; // commands can make and take away objects, so they come after this
        for (const auto& object : project_->objects()) {
            const BossKind* kind = object.data ? bossOf(object.data->name) : nullptr;
            if (!kind || !scene()->has(object.id)) continue;
            const double life = lifeOf(object, *kind); // also remembers how much it had at first
            if (guest()) continue;
            Fight& now = fights_[object.id];
            const Vec3 at = scene()->placement(object.id).position;
            ObjectId whom = 0;
            double least = fightsWithin;
            for (const ObjectId player : project_->everyone()) {
                if (!scene()->has(player)) continue;
                if (const double far = away(at, scene()->placement(player).position); far <= least) {
                    least = far;
                    whom = player;
                }
            }
            if (whom == 0) continue;
            if (!now.rages && life < kind->rageBelow) {
                now.rages = true;
                now.bag.clear();
                now.rests = std::min(now.rests, 0.5);
                if (!kind->whenRaging.empty()) turns.push_back({object.id, whom, object.name, kind->whenRaging});
            }
            if ((now.rests -= seconds) > 0) continue;
            now.rests = now.rages ? kind->rageEvery : kind->every;
            if (now.bag.empty()) {
                now.bag = kind->moves;
                if (now.rages) now.bag.insert(now.bag.end(), kind->rageMoves.begin(), kind->rageMoves.end());
                std::shuffle(now.bag.begin(), now.bag.end(), random_);
            }
            turns.push_back({object.id, whom, object.name, now.bag.back()});
            now.bag.pop_back();
        }
        for (const auto& turn : turns) {
            if (!scene()->has(turn.object)) continue;
            if (turn.whom == project_->player()) (void)commands_->run(turn.commands, {scene_, turn.whom, turn.object});
            else {
                for (const auto& one : network_->players()) {
                    if (network_->figure(one.number) == turn.whom) network_->send(channel, "move;" + turn.name + ";" + indexOf(turn.commands, turn.object), one.number);
                }
            }
        }
    }

private:
    struct Fight {
        double rests = 2, most = 0;
        bool rages = false;
        std::vector<std::string> bag;
    };

    [[nodiscard]] bool guest() const { return network_->role() == NetworkRole::guest; }
    [[nodiscard]] const Scene* scene() const { return world_->findScene(scene_); }
    [[nodiscard]] static double away(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }
    [[nodiscard]] const RiteKind* riteNamed(const std::string& name) const {
        const auto found = std::find_if(rites_.begin(), rites_.end(), [&](const RiteKind& one) { return one.name == name; });
        return found == rites_.end() ? nullptr : &*found;
    }
    [[nodiscard]] const BossKind* bossOf(const std::string& object) const {
        const auto found = std::find_if(bosses_.begin(), bosses_.end(), [&](const BossKind& one) { return one.object == object; });
        return found == bosses_.end() ? nullptr : &*found;
    }
    // Every line that it can run: its moves, those of its rage, and the one when that begins.
    [[nodiscard]] static std::vector<std::string> linesOf(const BossKind& kind) {
        std::vector<std::string> all = kind.moves;
        all.insert(all.end(), kind.rageMoves.begin(), kind.rageMoves.end());
        all.push_back(kind.whenRaging);
        return all;
    }
    [[nodiscard]] std::string indexOf(const std::string& line, ObjectId object) const {
        for (const auto& one : project_->objects()) {
            const BossKind* kind = one.id == object ? bossOf(one.data->name) : nullptr;
            if (!kind) continue;
            const auto all = linesOf(*kind);
            return std::to_string(std::find(all.begin(), all.end(), line) - all.begin());
        }
        return "";
    }
    [[nodiscard]] std::string titleOf(const std::string& block) const {
        const auto& all = gameplay_->items();
        const auto found = all.find(block);
        return found == all.end() ? block : interface_->translate(found->second.title);
    }
    [[nodiscard]] double lifeOf(const PlacedObject& object, const BossKind& kind) const {
        const double life = gameplay_->value(kind.life, object.name);
        double& most = fights_[object.id].most;
        most = std::max(most, life);
        return most > 0 ? std::clamp(life / most, 0.0, 1.0) : 0;
    }
    [[nodiscard]] std::pair<const PlacedObject*, const BossKind*> nearest() const {
        std::pair<const PlacedObject*, const BossKind*> found{nullptr, nullptr};
        if (!project_ || !scene() || !scene()->has(project_->player())) return found;
        const Vec3 at = scene()->placement(project_->player()).position;
        double least = seenWithin;
        for (const auto& one : project_->objects()) {
            const BossKind* kind = one.data ? bossOf(one.data->name) : nullptr;
            if (!kind || !scene()->has(one.id) || (!kind->shownWhen.empty() && !commands_->isSo(kind->shownWhen, {scene_, project_->player(), one.id}))) continue;
            if (const double far = away(at, scene()->placement(one.id).position); far <= least) {
                least = far;
                found = {&one, kind};
            }
        }
        return found;
    }

    void begin(const RiteKind& kind, const BlockPlace& place) {
        if (kind.takes) blocks_->setBlock(scene_, place, air);
        (void)commands_->run(kind.does, {scene_, project_->player(), 0, Vec3{static_cast<double>(place.x), place.y + 1.0, static_cast<double>(place.z)}});
    }
    void blink(ObjectId object, ObjectId player) {
        const BlockGrid* grid = blocks_->find(scene_);
        const ObjectId whom = player != 0 && scene()->has(player) ? player : project_->player();
        if (!grid || !scene()->has(whom)) return;
        const Vec3 at = scene()->placement(whom).position;
        double tall = 2;
        for (const auto& one : project_->objects()) {
            if (one.id == object && one.data->body) tall = one.data->body->size.y;
        }
        std::uniform_real_distribution<double> turn(0, 6.28318), far(blinkLeast, blinkMost);
        for (int i = 0; i < 40; ++i) {
            const double angle = turn(random_), reach = far(random_);
            BlockPlace feet = blockAt({at.x + std::cos(angle) * reach, at.y, at.z + (grid->flat() ? 0 : std::sin(angle) * reach)});
            for (int dy = 3; dy >= -4; --dy) {
                const BlockPlace to{feet.x, feet.y + dy, feet.z};
                const BlockId below = grid->at({to.x, to.y - 1, to.z});
                if (below == air || !grid->kinds().kind(below).solid) continue;
                bool room = true;
                for (int up = 0; up < static_cast<int>(std::ceil(tall)) && room; ++up) room = grid->at({to.x, to.y + up, to.z}) == air;
                if (!room) continue;
                Scene* now = world_->findScene(scene_);
                Placement place = now->placement(object);
                place.position = {static_cast<double>(to.x), to.y + tall / 2 + 0.02, static_cast<double>(to.z)};
                now->place(object, place);
                return;
            }
        }
    }

    // The host tells: "move;object;number of its line". Guests ask: "rite;name;x;y;z" and "blink;object".
    void fromHost(const std::string& text) {
        const auto all = parts(text, ';');
        const PlacedObject* object = all.size() == 3 && all[0] == "move" ? project_->find(network_->nameHere(all[1])) : nullptr;
        const BossKind* kind = object ? bossOf(object->data->name) : nullptr;
        const auto which = kind ? numberIn(all[2]) : std::nullopt;
        if (!which || *which < 0) return;
        const auto lines = linesOf(*kind);
        if (*which < static_cast<double>(lines.size())) (void)commands_->run(lines[static_cast<std::size_t>(*which)], {scene_, project_->player(), object->id});
    }
    void fromGuest(int number, const std::string& text) {
        const auto all = parts(text, ';');
        const ObjectId figure = network_->figure(number);
        if (all.empty() || figure == 0 || !scene()->has(figure)) return;
        const Vec3 at = scene()->placement(figure).position;
        if (all[0] == "blink" && all.size() == 2) {
            const PlacedObject* object = project_->find(all[1]);
            if (object && bossOf(object->data->name) && scene()->has(object->id) && away(at, scene()->placement(object->id).position) <= seenWithin) blink(object->id, figure);
        } else if (all[0] == "rite" && all.size() == 5) {
            const RiteKind* kind = riteNamed(all[1]);
            const auto x = numberIn(all[2]), y = numberIn(all[3]), z = numberIn(all[4]);
            if (!kind || !x || !y || !z || away(at, {*x, *y, *z}) > usesWithin) return;
            const Vec3 place{*x, *y + 0.5, *z};
            const BlockPlace block = blockAt(place);
            if (blocks_->find(scene_) && blocks_->find(scene_)->at(block) != air && missing(all[1], place).empty()) begin(*kind, block);
        }
    }

    World* world_ = nullptr;
    Blocks* blocks_ = nullptr;
    Commands* commands_ = nullptr;
    Interface* interface_ = nullptr;
    Gameplay* gameplay_ = nullptr;
    Network* network_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    Subscription heard_;
    std::string scene_;
    std::vector<BossKind> bosses_;
    std::vector<RiteKind> rites_;
    mutable std::map<ObjectId, Fight> fights_;
    std::mt19937 random_{std::random_device{}()};
};

} // namespace

std::unique_ptr<Module> makeBosses() { return std::make_unique<BossesModule>(); }

} // namespace accursed

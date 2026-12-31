// Made by AI
#include "accursed/dangers/dangers.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <utility>
#include <vector>

#include "accursed/blocks/blocks.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/network/network.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/project/project.hpp"
#include "accursed/project/text_file.hpp"
#include "accursed/senses/senses.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double nextTo = 0.02; // meters between somebody and a block that they still touch

struct Danger { // [danger lava]
    std::string name;
    std::vector<std::string> blocks;
    std::string hurts, hurtsPlayer, life;
    double every = 0.5;
    std::string file;
    int line = 0;
    double left = 0; // seconds until it hurts again
};
struct Own { // of an [object]
    std::set<std::string> safe;
    std::optional<double> shuns; // light above this, from 0 to 1
    std::string values;
};

std::vector<std::string> namesOf(const std::string& text) {
    std::vector<std::string> all;
    std::istringstream words(text);
    for (std::string name; std::getline(words, name, ',');) {
        if (!trimmed(name).empty()) all.push_back(trimmed(name));
    }
    return all;
}

class DangersModule final : public Module, public Dangers, public GamePart, public Warner {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-dangers", {0, 1}, {{"dangers", {1, 0}}},
                {{"world", {1, 0}}, {"physics", {1, 0}}, {"blocks", {1, 0}}, {"commands", {1, 0}}, {"network", {1, 0}}, {"senses", {1, 1}}, {"game parts", {1, 2}}}};
    }
    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        physics_ = &kernel.get<Physics>();
        blocks_ = &kernel.get<Blocks>();
        commands_ = &kernel.get<Commands>();
        network_ = &kernel.get<Network>();
        senses_ = &kernel.get<Senses>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        kernel.provide<Dangers>(*this);
    }
    void stop() noexcept override {
        parts_->remove(*this);
        project_ = nullptr;
        dangers_.clear();
        own_.clear();
        byBlock_.clear();
    }

    std::string in(const Vec3& low, const Vec3& high) const override {
        std::string found;
        touched(low, high, [&](std::size_t number) {
            found = dangers_[number].name;
            return true;
        });
        return found;
    }

    // ---- For the project, which asks before a creature goes somewhere ----

    bool isBad(ObjectId npc, const Vec3& low, const Vec3& high) const override {
        if (npc != asked_) { // it asks about many places, one after another
            const PlacedObject* object = objectOf(npc);
            if (!object) return false;
            asked_ = npc;
            askedOwn_ = &ownOf(*object);
            askedEthereal_ = object->data->ethereal;
        }
        const Own& own = *askedOwn_;
        // Nothing holds on to one that goes through walls, but light does shine on it.
        if (!askedEthereal_ && touched(low, high, [&](std::size_t number) { return !own.safe.contains(dangers_[number].name); })) return true;
        return own.shuns && senses_->light({(low.x + high.x) / 2, (low.y + high.y) / 2, (low.z + high.z) / 2}) > *own.shuns;
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"danger"}; }
    std::vector<std::string> objectSettings() const override { return {"safe from", "shuns light"}; }

    void load(const GameData& game) override {
        std::vector<Danger> dangers;
        std::map<std::pair<std::string, std::string>, Own> own;
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "danger") continue;
            const auto wrong = [&section = section](const std::string& problem) { throw ProjectError(section.file, section.line, problem); };
            if (!scene.empty()) wrong("[danger] belongs into game.txt");
            if (section.name.empty()) wrong("A [danger] needs a name, such as: [danger lava]");
            if (std::any_of(dangers.begin(), dangers.end(), [&](const Danger& one) { return one.name == section.name; })) wrong("There are two [danger " + section.name + "]");
            Fields fields(section);
            Danger made{.name = section.name, .blocks = namesOf(fields.text("blocks", "")), .hurts = fields.text("hurts", ""), .hurtsPlayer = fields.text("hurts player", ""), .life = fields.text("life", "life"), .every = fields.number("every", 0.5), .file = section.file, .line = section.line};
            if (made.blocks.empty()) wrong("A [danger] needs 'blocks', such as: blocks = lava, cactus");
            if (!(made.every >= 0.05 && made.every <= 1000)) wrong("'every' should be from 0.05 to 1000 seconds");
            fields.finish();
            dangers.push_back(std::move(made));
        }
        for (const auto& [name, scene] : game.scenes) {
            for (const auto& object : scene.objects) {
                const Section section = othersOf(object);
                Fields fields(section);
                Own one;
                for (const auto& each : namesOf(fields.text("safe from", ""))) {
                    if (std::none_of(dangers.begin(), dangers.end(), [&](const Danger& danger) { return danger.name == each; })) throw ProjectError(section.file, section.line, "There is no [danger " + each + "]");
                    one.safe.insert(each);
                }
                if (fields.find("shuns light")) {
                    one.shuns = fields.number("shuns light", 0);
                    if (!(*one.shuns >= 0 && *one.shuns <= 1)) throw ProjectError(section.file, section.line, "'shuns light' should be from 0 to 1");
                }
                one.values = fields.text("values", "");
                own[{name, object.name}] = std::move(one);
            }
        }
        dangers_ = std::move(dangers);
        own_ = std::move(own);
        kinds_ = nullptr;
        asked_ = 0;
    }
    void check(const GameData& game) override {
        for (const auto& one : dangers_) {
            const auto wrong = [&](const std::string& problem) { throw ProjectError(one.file, one.line, problem); };
            for (const auto* line : {&one.hurts, &one.hurtsPlayer}) {
                if (line->empty()) continue;
                try {
                    commands_->check(*line);
                } catch (const std::exception& error) {
                    wrong(error.what());
                }
            }
            for (const auto& [name, scene] : game.scenes) {
                if (!scene.landscape) continue;
                const BlockKinds& kinds = *scene.landscape->kinds;
                for (const auto& block : one.blocks) {
                    bool known = kinds.find(block).has_value();
                    for (std::size_t id = 1; id <= kinds.count() && !known; ++id) known = kinds.kind(static_cast<BlockId>(id)).fluid == block;
                    if (!known) wrong("There is no [block " + block + "]");
                }
            }
        }
    }

    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
        kinds_ = nullptr;
        asked_ = 0;
        project.useWarner(this);
    }
    void leave() override {
        if (project_) project_->useWarner(nullptr);
        project_ = nullptr;
        asked_ = 0;
    }
    void removed(const PlacedObject&) override { asked_ = 0; }

    void tick(double seconds) override {
        if (!project_ || dangers_.empty() || project_->paused() || seconds <= 0) return;
        find();
        const Scene* scene = world_->findScene(scene_);
        if (byBlock_.empty() || !scene) return;
        std::set<std::size_t> now;
        for (std::size_t i = 0; i < dangers_.size(); ++i) {
            if ((dangers_[i].left -= seconds) > 0) continue;
            dangers_[i].left = dangers_[i].every;
            now.insert(i);
        }
        if (now.empty()) return;
        const bool guest = network_->role() == NetworkRole::guest;
        std::vector<std::pair<ObjectId, std::string>> all; // commands can take away objects
        for (const auto& object : project_->objects()) {
            const bool player = object.id == project_->player();
            // Each computer hurts its own player, and the host all the others.
            if ((!player && (guest || !object.data->npc || object.data->ethereal)) || !scene->has(object.id) || !physics_->hasBody(scene_, object.id)) continue;
            const Own& own = ownOf(object);
            const Vec3 at = scene->placement(object.id).position, half = geometry::times(physics_->body(scene_, object.id).size, 0.5);
            std::set<std::size_t> met;
            touched(geometry::minus(at, half), geometry::plus(at, half), [&](std::size_t number) {
                if (now.contains(number) && !own.safe.contains(dangers_[number].name)) met.insert(number);
                return false;
            });
            for (const std::size_t number : met) {
                const Danger& one = dangers_[number];
                const std::string& commands = player ? one.hurtsPlayer : one.hurts;
                // Somebody without any life of their own can not lose it.
                if (!commands.empty() && (player || own.values.find(one.life) != std::string::npos)) all.push_back({object.id, commands});
            }
        }
        for (const auto& [id, commands] : all) {
            if (world_->findScene(scene_)->has(id)) (void)commands_->run(commands, {scene_, project_->player(), id});
        }
    }

private:
    [[nodiscard]] const PlacedObject* objectOf(ObjectId id) const {
        if (!project_) return nullptr;
        const auto& all = project_->objects();
        const auto found = std::find_if(all.begin(), all.end(), [&](const PlacedObject& one) { return one.id == id; });
        return found == all.end() ? nullptr : &*found;
    }
    [[nodiscard]] const Own& ownOf(const PlacedObject& object) const {
        static const Own none;
        const auto found = own_.find({scene_, object.data->name});
        return found == own_.end() ? none : found->second;
    }
    // Which blocks of this scene are in a danger.
    void find() const {
        const BlockGrid* grid = blocks_->find(scene_);
        if (!grid) {
            byBlock_.clear();
            kinds_ = nullptr;
            return;
        }
        if (kinds_ == &grid->kinds()) return;
        kinds_ = &grid->kinds();
        byBlock_.clear();
        // Different amounts of a fluid are blocks of their own.
        for (std::size_t id = 1; id <= kinds_->count(); ++id) {
            const BlockKind& kind = kinds_->kind(static_cast<BlockId>(id));
            for (std::size_t i = 0; i < dangers_.size(); ++i) {
                const auto& names = dangers_[i].blocks;
                if (std::find(names.begin(), names.end(), kind.name) != names.end() || (!kind.fluid.empty() && std::find(names.begin(), names.end(), kind.fluid) != names.end())) byBlock_.emplace(static_cast<BlockId>(id), i);
            }
        }
    }
    // Calls each for the dangers in reach, until it says that this is enough. True when it did.
    template <typename Each>
    bool touched(const Vec3& low, const Vec3& high, const Each& each) const {
        find();
        const BlockGrid* grid = byBlock_.empty() ? nullptr : blocks_->find(scene_);
        if (!grid) return false;
        const BlockPlace first = blockAt({low.x - nextTo, low.y - nextTo, low.z - nextTo}), last = blockAt({high.x + nextTo, high.y + nextTo, high.z + nextTo});
        for (int y = first.y; y <= last.y; ++y) {
            for (int z = first.z; z <= last.z; ++z) {
                for (int x = first.x; x <= last.x; ++x) {
                    const BlockId id = grid->at({x, y, z});
                    if (id == air) continue;
                    if (const auto found = byBlock_.find(id); found != byBlock_.end() && each(found->second)) return true;
                }
            }
        }
        return false;
    }

    World* world_ = nullptr;
    Physics* physics_ = nullptr;
    Blocks* blocks_ = nullptr;
    Commands* commands_ = nullptr;
    Network* network_ = nullptr;
    Senses* senses_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    std::string scene_;
    std::vector<Danger> dangers_;
    std::map<std::pair<std::string, std::string>, Own> own_;
    mutable std::map<BlockId, std::size_t> byBlock_;
    mutable const BlockKinds* kinds_ = nullptr; // those that byBlock_ is about
    mutable ObjectId asked_ = 0;
    mutable const Own* askedOwn_ = nullptr;
    mutable bool askedEthereal_ = false;
};

} // namespace

std::unique_ptr<Module> makeDangers() { return std::make_unique<DangersModule>(); }

} // namespace accursed

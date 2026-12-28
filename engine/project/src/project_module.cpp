// Builds scenes from a game's data and runs the simple behaviours that need no
// code: player controls, and what happens when a player touches something.

#include "accursed/project/project.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "accursed/kernel/kernel.hpp"
#include "accursed/platform/platform.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

constexpr double secondsBetweenChecks = 0.5; // how often to look for saved files
constexpr double buildReach = 6;             // meters from the player to a block they can change

struct Player {
    ObjectId id = 0;
    Placement start;
    double speed = 0, jump = 0;
};

// The parts of a running scene that the text files gave a behaviour.
struct Behaviours {
    std::vector<Player> players;
    std::map<ObjectId, TouchAction> touched;
};

class ProjectModule final : public Module, public Project {
public:
    explicit ProjectModule(std::filesystem::path folder) : folder_(std::move(folder)) {}

    ModuleInfo info() const override {
        return {"accursed-project",
                {0, 1},
                {{"project", {1, 0}}},
                {{"platform", {1, 1}}, {"world", {1, 0}}, {"physics", {1, 0}}, {"rendering", {1, 7}}, {"blocks", {1, 0}}}};
    }

    void start(Kernel& kernel) override {
        platform_ = &kernel.get<Platform>();
        world_ = &kernel.get<World>();
        physics_ = &kernel.get<Physics>();
        rendering_ = &kernel.get<Rendering>();
        blocks_ = &kernel.get<Blocks>();
        buttons_ = kernel.messages().subscribe<MouseButtonChanged>([this](const MouseButtonChanged& change) { build(change); });
        keys_ = kernel.messages().subscribe<KeyChanged>([this](const KeyChanged& change) {
            if (change.down) chooseBlock(change.key);
            if (change.down) held_.insert(change.key);
            else held_.erase(change.key);
        });
        touches_ = kernel.messages().subscribe<Touched>([this](const Touched& message) { onTouched(message); });

        saved_ = saveTimes(folder_);
        GameData game = loadGame(folder_);
        checkScenes(game);
        game_ = std::move(game);
        enter(game_.start);
        kernel.provide<Project>(*this);
    }

    void update(double seconds) override {
        sinceCheck_ += seconds;
        if (sinceCheck_ >= secondsBetweenChecks) {
            sinceCheck_ = 0;
            reloadIfSaved();
        }
        if (!next_.empty()) enter(std::exchange(next_, {}));
        control();
    }

    void stop() noexcept override {
        keys_.reset();
        touches_.reset();
        buttons_.reset();
        held_.clear();
        running_ = {};
        current_.clear();
        next_.clear();
        problem_.clear();
        sinceCheck_ = 0;
    }

    const std::string& currentScene() const override { return current_; }
    const std::string& problem() const override { return problem_; }

    void goTo(const std::string& scene) override {
        if (!game_.scenes.contains(scene)) throw ProjectError("There is no scene named '" + scene + "'");
        next_ = scene;
    }

private:
    // Builds every scene once, so a mistake is found now and not halfway through the game.
    void checkScenes(const GameData& game) {
        for (const auto& [name, scene] : game.scenes) {
            const std::string trial = "checking " + name;
            try {
                (void)build(scene, trial);
                if (!scene.camera.empty() && !rendering_->cameras().has(scene.camera)) {
                    throw ProjectError(scene.file, 1, "There is no camera named '" + scene.camera + "'");
                }
            } catch (...) {
                if (world_->findScene(trial)) world_->removeScene(trial);
                throw;
            }
            world_->removeScene(trial);
        }
    }

    Behaviours build(const SceneData& data, const std::string& name) {
        try {
            EnvironmentChoice choice = data.environment;
            // "2d" is close enough to "2D".
            for (const auto& known : world_->environments().environmentNames()) {
                if (lowercase(known) == lowercase(choice.environment)) choice.environment = known;
            }
            world_->createScene(name, choice);
            if (data.gravity) physics_->setGravity(name, *data.gravity);
        } catch (const std::exception& error) {
            throw ProjectError(data.file, 1, error.what());
        }

        Scene& scene = *world_->findScene(name);
        const Landscape* landscape = nullptr;
        if (data.landscape) {
            try {
                blocks_->addWorld(name, data.landscape->kinds, data.landscape->settings, data.landscape->view);
                landscape = &blocks_->find(name)->landscape();
            } catch (const std::exception& error) {
                throw ProjectError(data.landscape->file, data.landscape->line, error.what());
            }
        }
        Behaviours made;
        const auto& style = scene.environment().style;
        for (const auto& given : data.objects) {
            const ObjectData object = fitted(given, style && style->thirdDirection == "height");
            try {
                for (const auto& place : placesOf(object, landscape)) add(scene, object, place, made);
            } catch (const std::exception& error) {
                throw ProjectError(object.file, object.line, error.what());
            }
        }
        return made;
    }

    void add(Scene& scene, const ObjectData& object, const Placement& placement, Behaviours& made) {
        const ObjectId id = scene.add(placement);
        if (object.look) rendering_->setLook(scene.name(), id, *object.look);
        std::vector<Light> lights = object.glow;
        if (object.light) lights.push_back(*object.light);
        if (!lights.empty()) rendering_->setLights(scene.name(), id, std::move(lights));
        if (object.body) physics_->setBody(scene.name(), id, *object.body);
        if (object.player) made.players.push_back({id, scene.placement(id), object.speed, object.jump});
        if (object.touched.kind != TouchAction::Kind::nothing) made.touched[id] = object.touched;
    }

    // Always starts the scene from the beginning.
    void enter(const std::string& name) {
        if (!current_.empty()) world_->removeScene(current_);
        current_.clear();
        const SceneData& data = game_.scenes.at(name);
        running_ = build(data, name);
        current_ = name;
        if (data.camera.empty()) rendering_->show(name);
        else rendering_->show(name, data.camera);
        rendering_->setBackground(data.background);
        rendering_->setDaylight(data.daylight);
        look(data.lookAt);
        if (!running_.players.empty()) look(running_.players.front().start.position);
        showTitle();
    }

    void look(const Vec3& focus) {
        rendering_->lookAt(focus);
        if (blocks_->find(current_)) blocks_->lookAt(current_, focus);
    }

    // The number keys choose what to build with.
    void chooseBlock(const std::string& key) {
        if (current_.empty()) return;
        const auto& landscape = game_.scenes.at(current_).landscape;
        if (!landscape || !landscape->build || key.size() != 1 || key[0] < '1' || key[0] > '9') return;
        const std::size_t number = static_cast<std::size_t>(key[0] - '0');
        if (number > landscape->kinds->count()) return;
        chosen_ = static_cast<BlockId>(number);
        platform_->setTitle(game_.title + " - building with " + landscape->kinds->kind(chosen_).name);
    }

    // The left button digs, and the right button builds.
    void build(const MouseButtonChanged& change) {
        const bool digging = change.button == MouseButton::left;
        if (!change.down || (!digging && change.button != MouseButton::right) || current_.empty()) return;
        const BlockGrid* grid = blocks_->find(current_);
        const Scene& scene = *world_->findScene(current_);
        if (!grid || !game_.scenes.at(current_).landscape->build || running_.players.empty() || !scene.has(running_.players.front().id)) return;

        const Sight sight = rendering_->sightAt(change.x + 0.5, change.y + 0.5);
        BlockPlace place;
        if (grid->flat()) {
            place = blockAt({sight.from.x, sight.from.y, 0});
            const auto filled = [&](int x, int y) { return grid->at({place.x + x, place.y + y, 0}) != air; };
            if (filled(0, 0) != digging) return;
            if (!digging && !filled(1, 0) && !filled(-1, 0) && !filled(0, 1) && !filled(0, -1)) return; // nothing to attach it to
        } else {
            const auto hit = firstBlock(*grid, sight.from, sight.direction, 100);
            if (!hit || hit->block == hit->before) return;
            place = digging ? hit->block : hit->before;
        }
        const Vec3 middle{static_cast<double>(place.x), place.y + 0.5, static_cast<double>(place.z)};
        const Vec3 player = scene.placement(running_.players.front().id).position;
        if (std::hypot(middle.x - player.x, middle.y - player.y, middle.z - player.z) > buildReach) return;
        if (digging) {
            // The very bottom stays, so nobody can fall out of the world.
            if (place.y > grid->landscape().lowest()) blocks_->setBlock(current_, place, air);
            return;
        }
        const BlockId block = chosen_ <= grid->kinds().count() ? chosen_ : BlockId{1};
        for (const auto& other : running_.players) {
            if (!scene.has(other.id) || !grid->kinds().kind(block).solid) continue;
            const Vec3 at = scene.placement(other.id).position, size = physics_->body(current_, other.id).size;
            if (std::abs(at.x - middle.x) < (size.x + 1) / 2 && std::abs(at.y - middle.y) < (size.y + 1) / 2 &&
                (grid->flat() || std::abs(at.z - middle.z) < (size.z + 1) / 2)) return; // someone is standing there
        }
        blocks_->setBlock(current_, place, block);
    }

    void reloadIfSaved() {
        const SaveTimes now = saveTimes(folder_);
        if (now == saved_) return;
        saved_ = now;
        try {
            GameData game = loadGame(folder_);
            checkScenes(game);
            game_ = std::move(game);
            problem_.clear();
            // Stay in the scene being worked on, if it still exists.
            next_ = game_.scenes.contains(current_) ? current_ : game_.start;
        } catch (const std::exception& error) {
            problem_ = error.what();
            showTitle();
        }
    }

    void showTitle() { platform_->setTitle(problem_.empty() ? game_.title : "PROBLEM: " + problem_); }

    void onTouched(const Touched& message) {
        if (message.scene != current_) return;
        react(message.first, message.second);
        react(message.second, message.first);
    }

    void react(ObjectId player, ObjectId object) {
        const auto action = running_.touched.find(object);
        const bool isPlayer = std::any_of(running_.players.begin(), running_.players.end(),
                                          [&](const Player& other) { return other.id == player; });
        if (!isPlayer || action == running_.touched.end()) return;
        switch (action->second.kind) {
        case TouchAction::Kind::disappear:
            world_->findScene(current_)->remove(object);
            running_.touched.erase(action);
            break;
        case TouchAction::Kind::restart: next_ = current_; break;
        case TouchAction::Kind::goTo: next_ = action->second.scene; break;
        case TouchAction::Kind::nothing: break;
        }
    }

    [[nodiscard]] double held(const char* key, const char* other) const {
        return held_.contains(key) || held_.contains(other) ? 1 : 0;
    }

    void control() {
        Scene& scene = *world_->findScene(current_);
        const Environment& environment = scene.environment();
        // Which directions are walking and which is up depends on the environment.
        const bool zIsHeight = environment.style && environment.style->thirdDirection == "height";
        const bool walksDeep = !environment.style && environment.space->limit(Vec3{0, 0, 1}).z == 1;
        const double across = held("right", "d") - held("left", "a");
        const double along = held("up", "w") - held("down", "s");
        const double fallLimit = game_.scenes.at(current_).fallLimit;

        for (const auto& player : running_.players) {
            if (!scene.has(player.id)) continue;
            Vec3 velocity = physics_->body(current_, player.id).velocity;
            velocity.x = across * player.speed;
            if (zIsHeight) velocity.y = along * player.speed;
            if (walksDeep) velocity.z = along * player.speed;
            if (held_.contains("space") && physics_->onGround(current_, player.id)) {
                (zIsHeight ? velocity.z : velocity.y) = player.jump;
            }
            const Vec3 position = scene.placement(player.id).position;
            if ((zIsHeight ? position.z : position.y) < fallLimit) {
                scene.place(player.id, player.start);
                velocity = {};
            }
            physics_->setVelocity(current_, player.id, velocity);
        }
        if (!running_.players.empty() && scene.has(running_.players.front().id)) {
            look(scene.placement(running_.players.front().id).position);
        }
    }

    std::filesystem::path folder_;
    GameData game_;
    SaveTimes saved_;
    double sinceCheck_ = 0;
    std::string problem_;
    std::string current_, next_;
    Behaviours running_;
    std::set<std::string> held_;
    Platform* platform_ = nullptr;
    World* world_ = nullptr;
    Physics* physics_ = nullptr;
    Rendering* rendering_ = nullptr;
    Blocks* blocks_ = nullptr;
    BlockId chosen_ = 1;
    Subscription keys_, touches_, buttons_;
};

} // namespace

std::unique_ptr<Module> makeProject(std::filesystem::path folder) {
    return std::make_unique<ProjectModule>(std::move(folder));
}

} // namespace accursed

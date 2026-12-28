// Builds scenes from a game's data and runs the simple behaviours that need no
// code: player controls, and what happens when a player touches something.

#include "accursed/project/project.hpp"

#include <algorithm>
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
                {{"platform", {1, 0}}, {"world", {1, 0}}, {"physics", {1, 0}}, {"rendering", {1, 0}}}};
    }

    void start(Kernel& kernel) override {
        platform_ = &kernel.get<Platform>();
        world_ = &kernel.get<World>();
        physics_ = &kernel.get<Physics>();
        rendering_ = &kernel.get<Rendering>();
        keys_ = kernel.messages().subscribe<KeyChanged>([this](const KeyChanged& change) {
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
        Behaviours made;
        for (const auto& object : data.objects) {
            try {
                for (int x = 0; x < object.copies.at(0); ++x) {
                    for (int y = 0; y < object.copies.at(1); ++y) {
                        for (int z = 0; z < object.copies.at(2); ++z) {
                            Placement placement = object.placement;
                            placement.position.x += x * object.spacing.x;
                            placement.position.y += y * object.spacing.y;
                            placement.position.z += z * object.spacing.z;
                            add(scene, object, placement, made);
                        }
                    }
                }
            } catch (const std::exception& error) {
                throw ProjectError(object.file, object.line, error.what());
            }
        }
        return made;
    }

    void add(Scene& scene, const ObjectData& object, const Placement& placement, Behaviours& made) {
        const ObjectId id = scene.add(placement);
        if (object.look) rendering_->setLook(scene.name(), id, *object.look);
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
        rendering_->lookAt(data.lookAt);
        showTitle();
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
            rendering_->lookAt(scene.placement(running_.players.front().id).position);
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
    Subscription keys_, touches_;
};

} // namespace

std::unique_ptr<Module> makeProject(std::filesystem::path folder) {
    return std::make_unique<ProjectModule>(std::move(folder));
}

} // namespace accursed

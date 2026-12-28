// Builds scenes from a game's data and runs the simple behaviours that need no
// code: player controls, and what happens when a player touches something.

#include "accursed/project/project.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <utility>
#include <vector>

#include "accursed/animation/animation.hpp"
#include "accursed/audio/audio.hpp"
#include "accursed/input/input.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/platform/platform.hpp"
#include "accursed/rigging/rigging.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

constexpr double secondsBetweenChecks = 0.5; // how often to look for saved files
constexpr double buildReach = 6;             // meters from the player to a block they can change
constexpr double walkSpeed = 4;              // meters per second at which the walk animation has its own speed
constexpr double npcTurnSpeed = 270;         // degrees per second
constexpr double wanderPart = 0.5;           // of its speed, when an NPC is only walking around
constexpr double shortestRest = 1, longestRest = 4; // seconds between two walks
constexpr double longestWalk = 12;           // seconds before an NPC picks another place
constexpr double deepestDrop = 3;            // meters an NPC dares to go down at once
constexpr double givesUp = 1.5;              // times how near a player had to come, before an NPC stops chasing
constexpr double eyeHeight = 0.375;          // above the middle, as a part of the whole height
constexpr double sampleSize = 0.35;          // of the small block that shows how the next one will be turned
constexpr double pointerSpeed = 0.9;         // of the window's height each second, with a controller
constexpr double stepLength = 1.6;           // meters between two footsteps that can be heard

// A player or an NPC.
struct Character {
    ObjectId id = 0;
    Placement start;
    double speed = 0, jump = 0, watches = 0;
    std::string animation; // while standing still
    Facing facing;         // at first
    bool rigged = false;
    double wanders = 0, chases = 0;
    std::string stepSound, jumpSound, chaseSound; // or empty
    double walked = 0; // meters since the last footstep

    // What an NPC is doing now. Directions are the model's own: y is up.
    enum class Doing { resting, wandering, chasing } doing = Doing::resting;
    double left = shortestRest; // seconds until it does something else
    Vec3 goal;                  // where it is walking to
};

// An object that makes a sound by itself.
struct Noise {
    ObjectId id = 0;
    std::string sound;
    double every = 0; // seconds, or 0 for all the time
    double left = 0;  // until the next time
};

// The parts of a running scene that the text files gave a behaviour.
struct Behaviours {
    std::vector<Character> players, npcs;
    std::map<ObjectId, TouchAction> touched;
    std::map<ObjectId, std::string> touchSounds;
    std::vector<Noise> noises;
};

class ProjectModule final : public Module, public Project {
public:
    ProjectModule(std::filesystem::path folder, std::function<GameExtras()> extras) : folder_(std::move(folder)), extras_(std::move(extras)) {}

    ModuleInfo info() const override {
        return {"accursed-project",
                {0, 1},
                {{"project", {1, 0}}},
                {{"platform", {1, 1}}, {"world", {1, 0}}, {"physics", {1, 3}}, {"rendering", {1, 8}}, {"rigging", {1, 0}}, {"animation", {1, 0}}, {"blocks", {1, 1}}, {"audio", {1, 0}}, {"input", {1, 0}}}};
    }

    void start(Kernel& kernel) override {
        platform_ = &kernel.get<Platform>();
        world_ = &kernel.get<World>();
        physics_ = &kernel.get<Physics>();
        rendering_ = &kernel.get<Rendering>();
        rigging_ = &kernel.get<Rigging>();
        animation_ = &kernel.get<Animation>();
        blocks_ = &kernel.get<Blocks>();
        audio_ = &kernel.get<Audio>();
        input_ = &kernel.get<Input>();
        doings_ = kernel.messages().subscribe<ActionChanged>([this](const ActionChanged& change) {
            if (change.down && !current_.empty()) act(change.action);
        });
        touches_ = kernel.messages().subscribe<Touched>([this](const Touched& message) { onTouched(message); });

        saved_ = saveTimes(folder_);
        GameData game = loadGame(folder_, extras_ ? extras_() : GameExtras{});
        checkScenes(game);
        game_ = std::move(game);
        for (const auto& action : game_.actions) input_->setAction(action);
        audio_->setSounds(game_.sounds);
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
        point(seconds);
        control();
        roam(seconds);
        watch();
        for (auto* all : {&running_.players, &running_.npcs}) {
            for (auto& one : *all) {
                animate(one);
                step(one, seconds);
            }
        }
        makeNoises(seconds);
        hear();
        showSample();
    }

    void stop() noexcept override {
        doings_.reset();
        touches_.reset();
        pointer_.reset();
        sample_ = 0;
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
        for (const auto& clip : game.clips) animation_->setClip(clip);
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
        const std::string animation = object.animation.empty() ? "stand" : object.animation;
        if (object.rig) {
            rigging_->setRig(scene.name(), id, *object.rig, *object.look);
            rigging_->face(scene.name(), id, object.facing);
            animation_->play(scene.name(), id, animation);
        } else {
            if (object.look) rendering_->setLook(scene.name(), id, *object.look);
            std::vector<Light> lights = object.glow;
            if (object.light) lights.push_back(*object.light);
            if (!lights.empty()) rendering_->setLights(scene.name(), id, std::move(lights));
        }
        if (object.body) physics_->setBody(scene.name(), id, *object.body);
        if (object.player || object.npc) {
            (object.player ? made.players : made.npcs).push_back({id, scene.placement(id), object.speed, object.jump, object.watches, animation, object.facing, object.rig != nullptr, object.wanders, object.chases, object.stepSound, object.jumpSound, object.chaseSound});
        }
        if (object.touched.kind != TouchAction::Kind::nothing) made.touched[id] = object.touched;
        if (!object.touchSound.empty()) made.touchSounds[id] = object.touchSound;
        if (!object.sound.empty()) made.noises.push_back({id, object.sound, object.soundEvery});
    }

    // Always starts the scene from the beginning.
    void enter(const std::string& name) {
        if (!current_.empty()) world_->removeScene(current_);
        current_.clear();
        sample_ = 0;
        const SceneData& data = game_.scenes.at(name);
        goal_.clear();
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

    // What happens once, when a key goes down. Walking and jumping are in control().
    void act(const std::string& action) {
        if (action == "dig" || action == "build") dig(action == "dig");
        if (!builds()) return;
        const int count = static_cast<int>(blocks_->find(current_)->kinds().count());
        int chosen = nextBlock();
        if (action == "next block") chosen = chosen % count + 1;
        else if (action == "previous block") chosen = (chosen + count - 2) % count + 1;
        else if (action.starts_with("block ") && action.size() == 7) chosen = action[6] - '0';
        else if (action == "turn block") blockTurn_ = after(blockTurn_, blockTurn(Turn{0, 90, 0}));
        else if (action == "turn block forwards") blockTurn_ = after(blockTurn_, blockTurn(Turn{90, 0, 0}));
        else if (action == "turn block sideways") blockTurn_ = after(blockTurn_, blockTurn(Turn{0, 0, 90}));
        else return;
        if (chosen < 1 || chosen > count) return;
        chosen_ = static_cast<BlockId>(chosen);
        showBlock();
    }
    [[nodiscard]] bool builds() const {
        return !current_.empty() && game_.scenes.at(current_).landscape && game_.scenes.at(current_).landscape->build;
    }

    [[nodiscard]] BlockId nextBlock() const { return chosen_ <= blocks_->find(current_)->kinds().count() ? chosen_ : BlockId{1}; }

    void showBlock() {
        const Turn turn = degreesOf(blockTurn_);
        const auto whole = [](double degrees) { return std::to_string(static_cast<int>(degrees)); };
        std::string title = game_.title + " - building with " + blocks_->find(current_)->kinds().kind(nextBlock()).name;
        if (blockTurn_ != BlockTurn{}) title += ", turned " + whole(turn.x) + ", " + whole(turn.y) + ", " + whole(turn.z);
        platform_->setTitle(title);
    }

    // The place that a click there would dig up or build in, if it is close enough.
    [[nodiscard]] std::optional<BlockPlace> placeAt(double x, double y, bool digging) const {
        if (!builds() || running_.players.empty()) return std::nullopt;
        const BlockGrid* grid = blocks_->find(current_);
        const Scene& scene = *world_->findScene(current_);
        if (!grid || !scene.has(running_.players.front().id)) return std::nullopt;
        const Sight sight = rendering_->sightAt(x, y);
        BlockPlace place;
        if (grid->flat()) {
            place = blockAt({sight.from.x, sight.from.y, 0});
            const auto filled = [&](int dx, int dy) { return grid->at({place.x + dx, place.y + dy, 0}) != air; };
            if (filled(0, 0) != digging) return std::nullopt;
            if (!digging && !filled(1, 0) && !filled(-1, 0) && !filled(0, 1) && !filled(0, -1)) return std::nullopt; // nothing to attach it to
        } else {
            const auto hit = firstBlock(*grid, sight.from, sight.direction, 100);
            if (!hit || hit->block == hit->before) return std::nullopt;
            place = digging ? hit->block : hit->before;
        }
        const Vec3 middle = middleOf(place), player = scene.placement(running_.players.front().id).position;
        if (std::hypot(middle.x - player.x, middle.y - player.y, middle.z - player.z) > buildReach) return std::nullopt;
        if (digging) {
            // The very bottom stays, so nobody can fall out of the world.
            return place.y > grid->landscape().lowest() ? std::optional(place) : std::nullopt;
        }
        for (const auto* all : {&running_.players, &running_.npcs}) {
            for (const auto& other : *all) {
                if (!scene.has(other.id) || !grid->kinds().kind(nextBlock()).solid) continue;
                const Vec3 at = scene.placement(other.id).position, size = physics_->body(current_, other.id).size;
                if (std::abs(at.x - middle.x) < (size.x + 1) / 2 && std::abs(at.y - middle.y) < (size.y + 1) / 2 &&
                    (grid->flat() || std::abs(at.z - middle.z) < (size.z + 1) / 2)) return std::nullopt; // someone is standing there
            }
        }
        return place;
    }

    static Vec3 middleOf(const BlockPlace& place) { return {static_cast<double>(place.x), place.y + 0.5, static_cast<double>(place.z)}; }

    // Digs up the block that is pointed at, or builds one there.
    void dig(bool digging) {
        const auto pointer = input_->pointer();
        if (!pointer) return;
        const auto place = placeAt(pointer->x, pointer->y, digging);
        if (!place) return;
        const BlockGrid& grid = *blocks_->find(current_);
        const auto& sounds = game_.scenes.at(current_).landscape->sounds;
        if (const auto made = sounds.find(grid.kinds().kind(digging ? grid.at(*place) : nextBlock()).name); made != sounds.end()) {
            const std::string& sound = digging ? made->second.dig : made->second.build;
            if (!sound.empty()) audio_->playAt(sound, current_, middleOf(*place));
        }
        if (digging) blocks_->setBlock(current_, *place, air);
        else blocks_->setBlock(current_, *place, nextBlock(), blockTurn_);
    }

    // A small block where the mouse is, turned like the one that would be built there.
    void showSample() {
        Scene& scene = *world_->findScene(current_);
        const auto place = pointer_ ? placeAt(pointer_->first, pointer_->second, false) : std::nullopt;
        if (!place) {
            if (sample_ != 0 && scene.has(sample_)) scene.remove(sample_);
            sample_ = 0;
            return;
        }
        const Placement at{middleOf(*place), {}};
        const std::pair now{nextBlock(), blockTurn_};
        if (sample_ == 0 || !scene.has(sample_)) sample_ = scene.add(at);
        else if (now == shownSample_) {
            if (scene.placement(sample_).position != at.position) scene.place(sample_, at);
            return;
        } else scene.place(sample_, at);
        shownSample_ = now;
        Look look{.size = {}, .layer = 1, .parts = turned(blocks_->find(current_)->kinds().kind(now.first), now.second).parts};
        for (auto& part : look.parts) {
            part.position = geometry::times(geometry::minus(part.position, {0, 0.5, 0}), sampleSize);
            part.size = geometry::times(part.size, sampleSize);
        }
        rendering_->setLook(current_, sample_, look);
    }
    void reloadIfSaved() {
        const SaveTimes now = saveTimes(folder_);
        if (now == saved_) return;
        saved_ = now;
        try {
            GameData game = loadGame(folder_, extras_ ? extras_() : GameExtras{});
            checkScenes(game);
            game_ = std::move(game);
            for (const auto& action : game_.actions) input_->setAction(action);
            audio_->setSounds(game_.sounds);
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
                                          [&](const Character& other) { return other.id == player; });
        if (!isPlayer) return;
        if (const auto sound = running_.touchSounds.find(object); sound != running_.touchSounds.end()) play(object, sound->second);
        if (action == running_.touched.end()) return;
        switch (action->second.kind) {
        case TouchAction::Kind::disappear:
            world_->findScene(current_)->remove(object);
            running_.touched.erase(action);
            break;
        case TouchAction::Kind::restart: next_ = current_; break;
        case TouchAction::Kind::sendBack:
            for (const auto& one : running_.players) {
                if (one.id == player) toStart(one);
            }
            break;
        case TouchAction::Kind::goTo: next_ = action->second.scene; break;
        case TouchAction::Kind::nothing: break;
        }
    }

    void toStart(const Character& one) {
        world_->findScene(current_)->place(one.id, one.start);
        physics_->setVelocity(current_, one.id, {});
    }

    // How far the player goes one way instead of the other, from -1 to 1.
    [[nodiscard]] double between(const char* less, const char* more) const { return input_->amount(more) - input_->amount(less); }

    // Follows the mouse, or moves the pointer with a controller. That one is drawn as a cross.
    void point(double seconds) {
        const double x = between("look left", "look right"), y = between("look up", "look down");
        const WindowSize size = platform_->windowSize();
        if ((x != 0 || y != 0) && size.height > 0) {
            const Pointer from = input_->pointer().value_or(Pointer{size.width / 2.0, size.height / 2.0});
            const double far_ = pointerSpeed * size.height * seconds;
            input_->setPointer({std::clamp(from.x + x * far_, 0.0, size.width - 1.0), std::clamp(from.y + y * far_, 0.0, size.height - 1.0), true});
        }
        const auto now = input_->pointer();
        if (now && (!pointer_ || *pointer_ != std::pair{now->x, now->y})) {
            pointer_ = {now->x, now->y};
            pointed_ = true;
        }
        if (now && now->byController) {
            const int half = cross()->width / 2;
            rendering_->setPicture("pointer", cross(), static_cast<int>(now->x) - half, static_cast<int>(now->y) - half);
        } else rendering_->setPicture("pointer", nullptr, 0, 0);
    }

    // White with a dark edge, so it can be seen on anything.
    static const std::shared_ptr<const Image>& cross() {
        static const std::shared_ptr<const Image> picture = [] {
            constexpr int size = 23, middle = size / 2;
            Image image{size, size, std::vector<std::uint8_t>(size * size * 4)};
            for (int y = 0; y < size; ++y) {
                for (int x = 0; x < size; ++x) {
                    const int thin = std::min(std::abs(x - middle), std::abs(y - middle));
                    if (thin > 2) continue;
                    const auto at = static_cast<std::size_t>((y * size + x) * 4);
                    const bool inside = thin <= 1 && x > 0 && y > 0 && x < size - 1 && y < size - 1;
                    for (std::size_t i = 0; i < 3; ++i) image.pixels[at + i] = inside ? 255 : 0;
                    image.pixels[at + 3] = 255;
                }
            }
            return std::make_shared<const Image>(std::move(image));
        }();
        return picture;
    }

    void control() {
        Scene& scene = *world_->findScene(current_);
        const Environment& environment = scene.environment();
        // Which directions are walking and which is up depends on the environment.
        const bool zIsHeight = environment.style && environment.style->thirdDirection == "height";
        const bool walksDeep = !environment.style && environment.space->limit(Vec3{0, 0, 1}).z == 1;
        zIsHeight_ = zIsHeight;
        const double across = between("walk left", "walk right");
        const double along = between("walk down", "walk up");
        const double fallLimit = game_.scenes.at(current_).fallLimit;
        // In 3D, up walks away from the camera, whichever way it looks.
        const Vec3 away = walksDeep ? awayFromCamera() : Vec3{0, 0, 1};
        const Vec3 walking{across * away.z + along * away.x, 0, along * away.z - across * away.x};

        for (const auto& player : running_.players) {
            if (!scene.has(player.id)) continue;
            Vec3 velocity = physics_->body(current_, player.id).velocity;
            velocity.x = (walksDeep ? walking.x : across) * player.speed;
            if (zIsHeight) velocity.y = along * player.speed;
            if (walksDeep) velocity.z = walking.z * player.speed;
            if (input_->held("jump") && physics_->onGround(current_, player.id)) {
                (zIsHeight ? velocity.z : velocity.y) = player.jump;
                play(player.id, player.jumpSound);
            }
            const Vec3 position = scene.placement(player.id).position;
            if ((zIsHeight ? position.z : position.y) < fallLimit) {
                scene.place(player.id, player.start);
                velocity = {};
            }
            physics_->setVelocity(current_, player.id, velocity);
            if (player.rigged) lookAround(player, walksDeep ? walking : Vec3{across, 0, zIsHeight ? along : 0.0});
        }
        if (!running_.players.empty() && scene.has(running_.players.front().id)) {
            look(scene.placement(running_.players.front().id).position);
        }
    }

    // Along the ground, with length 1.
    [[nodiscard]] Vec3 awayFromCamera() const {
        const WindowSize size = platform_->windowSize();
        const Vec3 way = rendering_->sightAt(size.width / 2.0, size.height / 2.0).direction;
        const double length = std::hypot(way.x, way.z);
        return length > 1e-6 ? Vec3{way.x / length, 0, way.z / length} : Vec3{0, 0, 1};
    }

    // ---- Turning and moving models. Directions here are the model's own: y is up. ----

    [[nodiscard]] Vec3 upright(const Vec3& v) const { return zIsHeight_ ? geometry::swapUp(v) : v; }

    [[nodiscard]] Vec3 eyesOf(const Character& one) const {
        Vec3 eyes = upright(world_->findScene(current_)->placement(one.id).position);
        eyes.y += upright(physics_->body(current_, one.id).size).y * eyeHeight;
        return eyes;
    }

    // Players face the way they walk, and look at what the mouse points at.
    void lookAround(const Character& player, const Vec3& walking) {
        Facing wanted = rigging_->facing(current_, player.id);
        const bool walks = walking != Vec3{};
        if (walks) wanted = towards(walking, wanted);
        wanted.up = player.facing.up;
        if (pointer_) {
            const Facing there = towards(geometry::minus(pointedAt(player), eyesOf(player)), wanted);
            wanted.up = there.up;
            if (walks) pointed_ = false;
            else if (pointed_) wanted.across = there.across;
        }
        if (!walks && !pointed_) wanted.across = goal_.contains(player.id) ? goal_.at(player.id) : player.facing.across;
        goal_[player.id] = wanted.across;
        rigging_->turnTo(current_, player.id, wanted);
    }

    // The place in the world under the mouse.
    [[nodiscard]] Vec3 pointedAt(const Character& player) const {
        const Sight sight = rendering_->sightAt(pointer_->first, pointer_->second);
        const Vec3 at = world_->findScene(current_)->placement(player.id).position;
        const BlockGrid* grid = blocks_->find(current_);
        if (grid && !grid->flat()) {
            if (const auto hit = firstBlock(*grid, sight.from, sight.direction, 100)) return middleOf(hit->block);
        }
        // On the ground the player stands on, or in a side view as deep as the player.
        const Environment& environment = world_->findScene(current_)->environment();
        const bool side = environment.style ? !zIsHeight_ : environment.space->limit(Vec3{0, 0, 1}).z == 0;
        const int d = side || zIsHeight_ ? 2 : 1;
        const double half = side ? 0 : geometry::part(physics_->body(current_, player.id).size, d) / 2;
        const double speed = geometry::part(sight.direction, d), far_ = geometry::part(at, d) - half - geometry::part(sight.from, d);
        const double distance = std::abs(speed) > 1e-6 && far_ / speed > 0 ? std::min(far_ / speed, 100.0) : 100.0;
        return upright(geometry::plus(sight.from, geometry::times(sight.direction, distance)));
    }

    // ---- NPCs that walk ----

    double chance(double from, double to) { return std::uniform_real_distribution<double>(from, to)(random_); }

    // NPCs walk to places around where they started, and some come after a player.
    void roam(double seconds) {
        Scene& scene = *world_->findScene(current_);
        const Environment& environment = scene.environment();
        const bool deep = zIsHeight_ || (!environment.style && environment.space->limit(Vec3{0, 0, 1}).z == 1);
        for (auto& npc : running_.npcs) {
            if (!scene.has(npc.id) || (npc.wanders <= 0 && npc.chases <= 0)) continue;
            const Body& body = physics_->body(current_, npc.id);
            if (body.kind != BodyKind::moving) continue;
            const Vec3 at = upright(scene.placement(npc.id).position), home = upright(npc.start.position);
            if (at.y < game_.scenes.at(current_).fallLimit) {
                toStart(npc);
                npc.doing = Character::Doing::resting;
                continue;
            }
            npc.left -= seconds;

            const bool wasChasing = npc.doing == Character::Doing::chasing;
            double nearest = npc.chases * (wasChasing ? givesUp : 1);
            if (wasChasing) npc.doing = Character::Doing::resting; // unless a player is still near
            for (const auto& player : running_.players) {
                if (!scene.has(player.id)) continue;
                const Vec3 there = upright(scene.placement(player.id).position), way = geometry::minus(there, at);
                const double distance = std::sqrt(geometry::dot(way, way));
                if (distance >= nearest) continue;
                nearest = distance;
                npc.goal = there;
                npc.doing = Character::Doing::chasing;
            }
            if (!wasChasing && npc.doing == Character::Doing::chasing) play(npc.id, npc.chaseSound);
            if (wasChasing && npc.doing != Character::Doing::chasing) npc.left = shortestRest;
            if (npc.doing == Character::Doing::resting && npc.left <= 0 && npc.wanders > 0) {
                const double angle = chance(0, 2 * 3.14159265358979), far_ = npc.wanders * std::sqrt(chance(0, 1));
                npc.goal = deep ? geometry::plus(home, {std::cos(angle) * far_, 0, std::sin(angle) * far_}) : geometry::plus(home, {chance(-npc.wanders, npc.wanders), 0, 0});
                npc.doing = Character::Doing::wandering;
                npc.left = longestWalk;
            }

            Vec3 velocity = upright(body.velocity);
            velocity.x = velocity.z = 0;
            if (npc.doing != Character::Doing::resting) {
                const bool wanders = npc.doing == Character::Doing::wandering;
                const Vec3 way{npc.goal.x - at.x, 0, deep ? npc.goal.z - at.z : 0};
                const double distance = std::hypot(way.x, way.z);
                const Vec3 step = distance > 0.25 ? geometry::times(way, 1 / distance) : Vec3{};
                const Going going = distance > 0.25 ? goingTo(npc, at, upright(body.size), step) : Going::arrived;
                if (going == Going::walk || going == Going::jump) {
                    const double speed = npc.speed * (wanders ? wanderPart : 1);
                    velocity.x = step.x * speed;
                    velocity.z = step.z * speed;
                    if (going == Going::jump) {
                        velocity.y = npc.jump;
                        play(npc.id, npc.jumpSound);
                    }
                }
                if (wanders && (going == Going::arrived || going == Going::stuck || npc.left <= 0)) {
                    npc.doing = Character::Doing::resting;
                    npc.left = chance(shortestRest, longestRest);
                }
            }
            physics_->setVelocity(current_, npc.id, upright(velocity));
        }
    }

    enum class Going { walk, jump, stuck, arrived };

    // Whether an NPC can take its next step. It jumps onto a block, and stops at walls and deep drops.
    [[nodiscard]] Going goingTo(const Character& npc, const Vec3& at, const Vec3& size, const Vec3& step) const {
        if (!physics_->onGround(current_, npc.id)) return Going::walk; // in the air, so it is too late to choose
        const Vec3 ahead = geometry::plus(at, geometry::times(step, std::max(size.x, size.z) / 2 + 0.25));
        const double feet = at.y - size.y / 2;
        const auto solid = [&](double from, double to) {
            return physics_->solidIn(current_, upright({ahead.x - 0.1, from, ahead.z - 0.1}), upright({ahead.x + 0.1, to, ahead.z + 0.1}));
        };
        if (solid(feet + 0.05, feet + size.y - 0.05)) return solid(feet + 1.05, feet + 1 + size.y) ? Going::stuck : Going::jump;
        if (solid(feet - deepestDrop - 0.1, feet + 0.05)) return Going::walk;
        // Some environments have a floor of their own.
        const Vec3 below{ahead.x, feet - deepestDrop, ahead.z};
        return upright(world_->findScene(current_)->environment().space->limit(upright(below))).y > below.y ? Going::walk : Going::stuck;
    }

    // NPCs face the way they walk. Otherwise they turn to a player who is near, and back again afterwards.
    void watch() {
        const Scene& scene = *world_->findScene(current_);
        for (const auto& npc : running_.npcs) {
            if (!scene.has(npc.id) || !npc.rigged) continue;
            const Vec3 eyes = eyesOf(npc);
            const Vec3 velocity = upright(physics_->body(current_, npc.id).velocity);
            const bool walks = std::hypot(velocity.x, velocity.z) > 0.1;
            // One that has walked keeps facing the way it went.
            Facing wanted = npc.facing;
            if (npc.wanders > 0 || npc.chases > 0) wanted.across = rigging_->facing(current_, npc.id).across;
            if (walks) wanted = towards({velocity.x, 0, velocity.z}, wanted);
            double nearest = npc.doing == Character::Doing::chasing ? npc.chases * givesUp : walks ? 0 : npc.watches;
            for (const auto& player : running_.players) {
                if (!scene.has(player.id)) continue;
                const Vec3 way = geometry::minus(eyesOf(player), eyes);
                const double distance = std::sqrt(geometry::dot(way, way));
                if (distance >= nearest) continue;
                nearest = distance;
                wanted = towards(way, npc.facing);
            }
            rigging_->turnTo(current_, npc.id, wanted, npcTurnSpeed);
        }
    }

    // Chooses the animation that fits what a player or NPC is doing.
    void animate(const Character& one) {
        if (!one.rigged || !world_->findScene(current_)->has(one.id)) return;
        const Vec3 velocity = upright(physics_->body(current_, one.id).velocity);
        const double along = std::hypot(velocity.x, velocity.z);
        const bool ground = physics_->onGround(current_, one.id);
        if (!ground && velocity.y > 0.5) animation_->play(current_, one.id, "jump");
        else if (!ground && velocity.y < -3) animation_->play(current_, one.id, "fall"); // not for one small step down
        else if (ground && along > 0.3) animation_->play(current_, one.id, "walk", std::clamp(along / walkSpeed, 0.4, 2.0));
        else if (ground) animation_->play(current_, one.id, one.animation);
    }

    // ---- Sounds ----

    void play(ObjectId object, const std::string& sound) {
        if (!sound.empty() && world_->findScene(current_)->has(object)) audio_->play(sound, current_, object);
    }

    // A footstep for every so many meters on the ground.
    void step(Character& one, double seconds) {
        if (one.stepSound.empty() || !world_->findScene(current_)->has(one.id)) return;
        const Vec3 velocity = upright(physics_->body(current_, one.id).velocity);
        const double speed = std::hypot(velocity.x, velocity.z);
        if (speed < 0.3 || !physics_->onGround(current_, one.id)) return;
        one.walked += speed * seconds;
        if (one.walked < stepLength) return;
        one.walked = std::fmod(one.walked, stepLength);
        play(one.id, one.stepSound);
    }

    void makeNoises(double seconds) {
        std::erase_if(running_.noises, [&](Noise& noise) {
            if (!world_->findScene(current_)->has(noise.id)) return true;
            if (noise.every <= 0) {
                audio_->play(noise.sound, current_, noise.id, true); // goes on by itself from now on
                return true;
            }
            noise.left -= seconds;
            if (noise.left <= 0) {
                play(noise.id, noise.sound);
                noise.left = noise.every;
            }
            return false;
        });
    }

    // The first player hears everything, and left and right are those of the picture.
    void hear() {
        const Scene& scene = *world_->findScene(current_);
        const bool deep = !scene.environment().style && scene.environment().space->limit(Vec3{0, 0, 1}).z == 1;
        const Vec3 away = deep ? awayFromCamera() : Vec3{0, 0, 1};
        const bool player = !running_.players.empty() && scene.has(running_.players.front().id);
        audio_->setListener({current_, player ? scene.placement(running_.players.front().id).position : game_.scenes.at(current_).lookAt, {away.z, 0, -away.x}});
    }

    std::filesystem::path folder_;
    std::function<GameExtras()> extras_;
    GameData game_;
    SaveTimes saved_;
    double sinceCheck_ = 0;
    std::string problem_;
    std::string current_, next_;
    Behaviours running_;
    Platform* platform_ = nullptr;
    World* world_ = nullptr;
    Physics* physics_ = nullptr;
    Rendering* rendering_ = nullptr;
    Rigging* rigging_ = nullptr;
    Animation* animation_ = nullptr;
    Blocks* blocks_ = nullptr;
    Audio* audio_ = nullptr;
    Input* input_ = nullptr;
    BlockId chosen_ = 1;
    BlockTurn blockTurn_; // of the next block
    ObjectId sample_ = 0; // shows that block where the mouse is, or 0
    std::pair<BlockId, BlockTurn> shownSample_;
    bool zIsHeight_ = false;
    std::optional<std::pair<double, double>> pointer_; // the mouse or the cross, once it has moved
    bool pointed_ = false;                             // whether it moved since the player last walked
    std::map<ObjectId, double> goal_;                  // the way each player was last turning to
    std::minstd_rand random_{7}; // the same every time, so a game can be tested
    Subscription doings_, touches_;
};

} // namespace

std::unique_ptr<Module> makeProject(std::filesystem::path folder, std::function<GameExtras()> extras) {
    return std::make_unique<ProjectModule>(std::move(folder), std::move(extras));
}

} // namespace accursed

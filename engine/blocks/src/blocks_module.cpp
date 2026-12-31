// Made by AI
// Shows the chunks around the point of interest and lets physics feel the ground.

#include <algorithm>
#include <chrono>
#include <deque>
#include <cmath>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "accursed/blocks/blocks.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr int firstChunks = 150;         // drawn at once when a world opens
constexpr double secondsPerUpdate = 0.003; // spent on new chunks after that, so walking stays smooth
constexpr int leastPerUpdate = 2;        // even on a slow computer
constexpr int leastChanged = 24;         // chunks where a block changed that are always drawn again at once
constexpr int layer = -1;                // in 2D, behind ordinary objects

class SolidBlocks final : public Terrain {
public:
    explicit SolidBlocks(std::shared_ptr<const BlockGrid> grid) : grid_(std::move(grid)) {}

    void boxes(const Vec3& low, const Vec3& high, const Visit& visit, bool oozes) const override {
        BlockPlace first = blockAt(low), last = blockAt(high);
        if (grid_->flat()) first.z = last.z = 0;
        first.y = std::max(first.y, grid_->lowest());
        last.y = std::min(last.y, grid_->highest() - 1);
        for (int y = first.y; y <= last.y; ++y) {
            for (int z = first.z; z <= last.z; ++z) {
                for (int x = first.x; x <= last.x; ++x) {
                    if (const Panels panels = grid_->panelsAt({x, y, z}); panels != Panels{}) {
                        for (int side = 0; side < 6; ++side) {
                            if (panels[static_cast<std::size_t>(side)] == air) continue;
                            const SolidBox box = panelBox(side);
                            visit({box.middle.x + x, box.middle.y + y, box.middle.z + z}, box.size);
                        }
                    }
                    const BlockId id = grid_->at({x, y, z});
                    if (id == air || (oozes && grid_->kinds().kind(id).bars)) continue;
                    const BlockTurn turn = grid_->turnAt({x, y, z});
                    const std::uint32_t rules = grid_->rulesAt({x, y, z});
                    for (const auto& box : grid_->kinds().boxes(id)) {
                        if (!isShown(box.rule, rules)) continue;
                        const Vec3 middle = turned(box.middle, turn);
                        visit({middle.x + x, middle.y + y, middle.z + z}, turnedSize(box.size, turn));
                    }
                }
            }
        }
    }

private:
    std::shared_ptr<const BlockGrid> grid_;
};

struct BlockWorld {
    std::shared_ptr<BlockGrid> grid;
    int view = 4; // in chunks
    BlockPlace middle;
    int lowest = 0, highest = 0;       // when waiting was worked out
    bool ready = false;
    std::vector<BlockPlace> waiting;   // chunks still to draw, the nearest one last
    std::set<BlockPlace> stale;        // chunks that changed
    std::deque<BlockPlace> changed;    // the same ones, in the order in which they did
    std::map<BlockPlace, ObjectId> shown; // 0 for a chunk with nothing to see
};

class BlocksModule final : public Module, public Blocks {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-blocks", {0, 1}, {{"blocks", {1, 8}}}, {{"world", {1, 0}}, {"physics", {1, 1}}, {"rendering", {1, 7}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        physics_ = &kernel.get<Physics>();
        rendering_ = &kernel.get<Rendering>();
        messages_ = &kernel.messages();
        sceneRemoved_ = kernel.messages().subscribe<SceneRemoved>([this](const SceneRemoved& m) { worlds_.erase(m.scene); });
        kernel.provide<Blocks>(*this);
    }

    void update(double) override {
        for (auto& [name, blocks] : worlds_) {
            if (Scene* scene = world_->findScene(name)) refresh(*scene, blocks);
        }
    }

    void stop() noexcept override {
        sceneRemoved_.reset();
        worlds_.clear();
        layers_.clear();
        world_ = nullptr;
        physics_ = nullptr;
        rendering_ = nullptr;
    }

    void addWorld(const std::string& name, std::shared_ptr<const BlockKinds> kinds, const LandscapeSettings& given, double view) override {
        Scene* scene = world_->findScene(name);
        if (!scene) throw BlocksError("There is no scene named '" + name + "'");
        const Environment& environment = scene->environment();
        if (environment.style) throw BlocksError("Landscapes work in 2D and 3D worlds, but not yet in 2.5D");
        if (!kinds) throw BlocksError("A world of blocks needs some kinds of blocks");
        for (const BlockId id : {given.surface, given.under, given.deep}) {
            if (id > kinds->count()) throw BlocksError("A landscape uses a block that does not exist");
        }
        LandscapeSettings settings = given;
        settings.flat = environment.space->limit(Vec3{0, 0, 1}).z == 0;
        const auto maker = shapes_.find(settings.shape);
        const auto made_ = [&](const LandscapeSettings& one) {
            auto land = maker != shapes_.end() && one.shape == settings.shape ? maker->second(one) : shapes_.contains(one.shape) ? shapes_.at(one.shape)(one) : makeLandscape(one);
            if (!land) throw BlocksError("There is no landscape shape named '" + one.shape + "'");
            for (const auto& [own, add] : layers_) land = add(land, one, *kinds);
            return land;
        };
        auto landscape = made_(settings);
        if (!settings.regions.empty()) {
            std::map<int, std::shared_ptr<const Landscape>> all{{0, landscape}};
            for (const auto& one : settings.regions) all[one.region] = made_(one);
            landscape = makeRegions(std::move(all));
        }

        BlockWorld made;
        made.grid = std::make_shared<BlockGrid>(std::move(kinds), landscape, settings.flat, settings.daylightReach);
        made.view = std::max(static_cast<int>(std::ceil(view / chunkSize)), 1);
        physics_->setTerrain(name, std::make_shared<SolidBlocks>(made.grid));
        worlds_[name] = std::move(made);
    }

    const BlockGrid* find(const std::string& scene) const override {
        const auto found = worlds_.find(scene);
        return found == worlds_.end() ? nullptr : found->second.grid.get();
    }

    static bool joining(const BlockWorld& blocks, const BlockPlace& place) {
        const BlockId block = blocks.grid->at(place);
        return block != air && !blocks.grid->kinds().kind(block).rules.empty();
    }
    void setBlock(const std::string& scene, const BlockPlace& place, BlockId block, BlockTurn turn) override {
        BlockWorld& blocks = get(scene);
        if (block > blocks.grid->kinds().count()) throw BlocksError("There is no block number " + std::to_string(block));
        const auto isRound = [&](BlockId id) { return id != air && blocks.grid->kinds().kind(id).round; };
        const bool round = isRound(block) || isRound(blocks.grid->at(place));
        blocks.grid->set(place, block, turn);
        // The way a trunk goes shows in those around it, also at its corners.
        for (int i = 0; round && i < 27; ++i) again(blocks, BlockGrid::chunkOf({place.x + (i % 3 - 1) * 2, place.y + (i / 3 % 3 - 1) * 2, place.z + (i / 9 - 1) * 2}));
        messages_->publish(BlockChanged{scene, place, block, turn});
        daylightChanged(blocks, place);
        // The chunks next to it may now show or hide a side.
        for (const BlockPlace& step : {BlockPlace{}, {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}) {
            again(blocks, BlockGrid::chunkOf({place.x + step.x, place.y + step.y, place.z + step.z}));
            // Blocks that join in a row look further.
            if (joining(blocks, {place.x + step.x, place.y + step.y, place.z + step.z})) again(blocks, BlockGrid::chunkOf({place.x + step.x * joinReach, place.y + step.y * joinReach, place.z + step.z * joinReach}));
        }
    }

    void setPanel(const std::string& scene, const BlockPlace& place, int side, BlockId block) override {
        BlockWorld& blocks = get(scene);
        if (block > blocks.grid->kinds().count()) throw BlocksError("There is no block number " + std::to_string(block));
        if (!blocks.grid->canPanel(place, side, block) || blocks.grid->panelAt(place, side) == block) return;
        blocks.grid->setPanel(place, side, block);
        messages_->publish(PanelChanged{scene, place, side, block});
        again(blocks, BlockGrid::chunkOf(place));
        for (int next = 0; next < 6; ++next) again(blocks, BlockGrid::chunkOf(placeBeside(place, next)));
    }

    void showParts(const std::string& scene, PartsShown parts) override {
        BlockWorld& blocks = get(scene);
        if (blocks.grid->shownParts() == parts) return;
        blocks.grid->show(parts);
        for (const auto& [chunk, object] : blocks.shown) again(blocks, chunk);
    }

    // Digging lets daylight in, all the way down.
    static void daylightChanged(BlockWorld& blocks, const BlockPlace& place) {
        if (blocks.grid->daylightReach() <= 0) return;
        const int near_ = static_cast<int>(std::ceil((blocks.grid->daylightReach() + 1) / chunkSize));
        const BlockPlace middle = BlockGrid::chunkOf(place);
        for (const auto& [chunk, object] : blocks.shown) {
            if (std::abs(chunk.x - middle.x) <= near_ && chunk.y <= middle.y + near_) again(blocks, chunk);
        }
    }
    static void again(BlockWorld& blocks, const BlockPlace& chunk) {
        if (blocks.stale.insert(chunk).second) blocks.changed.push_back(chunk);
    }

    void lookAt(const std::string& scene, Vec3 focus) override {
        BlockWorld& blocks = get(scene);
        const BlockPlace middle = BlockGrid::chunkOf(blockAt(focus));
        if (middle != blocks.middle) blocks.waiting.clear();
        if (middle != blocks.middle && blocks.ready) wanted(blocks, middle);
        blocks.middle = middle;
    }

    void addLayer(const std::string& name, LayerMaker maker) override { layers_[name] = std::move(maker); }
    void addShape(const std::string& name, ShapeMaker maker) override {
        if (name.empty() || !maker) throw BlocksError("A landscape shape needs a name and a way to make it");
        if (!shapes_.emplace(name, std::move(maker)).second) throw BlocksError("There is already a landscape shape named '" + name + "'");
    }

private:
    BlockWorld& get(const std::string& scene) {
        const auto found = worlds_.find(scene);
        if (found == worlds_.end()) throw BlocksError("Scene '" + scene + "' has no blocks");
        return found->second;
    }

    static bool tooFar(const BlockWorld& blocks, const BlockPlace& chunk, const BlockPlace& middle, int spare) {
        const auto apart = [](int a, int b) { return std::abs(a - b); };
        return std::max({apart(chunk.x, middle.x), apart(chunk.y, middle.y), apart(chunk.z, middle.z)}) > blocks.view + spare;
    }

    // Lists the chunks in view that are not drawn yet.
    static void wanted(BlockWorld& blocks, const BlockPlace& middle) {
        const BlockGrid& grid = *blocks.grid;
        blocks.waiting.clear();
        blocks.lowest = grid.lowest();
        blocks.highest = grid.highest();
        const int low = std::max(BlockGrid::chunkOf({0, grid.lowest(), 0}).y, middle.y - blocks.view);
        const int high = std::min(BlockGrid::chunkOf({0, grid.highest() - 1, 0}).y, middle.y + blocks.view);
        const int deep = grid.flat() ? 0 : blocks.view;
        for (int y = low; y <= high; ++y) {
            for (int z = (grid.flat() ? 0 : middle.z) - deep; z <= (grid.flat() ? 0 : middle.z) + deep; ++z) {
                for (int x = middle.x - blocks.view; x <= middle.x + blocks.view; ++x) {
                    if (!blocks.shown.contains({x, y, z})) blocks.waiting.push_back({x, y, z});
                }
            }
        }
        const auto distance = [&](const BlockPlace& p) {
            const int x = p.x - middle.x, y = p.y - middle.y, z = p.z - middle.z;
            return x * x + y * y + z * z;
        };
        std::sort(blocks.waiting.begin(), blocks.waiting.end(), [&](const auto& a, const auto& b) {
            return std::pair(-distance(a), a) < std::pair(-distance(b), b);
        });
    }

    void refresh(Scene& scene, BlockWorld& blocks) {
        using Clock = std::chrono::steady_clock;
        const auto began = Clock::now();
        const int least = blocks.ready ? leastPerUpdate : firstChunks;
        if (!blocks.ready || blocks.lowest != blocks.grid->lowest() || blocks.highest != blocks.grid->highest()) wanted(blocks, blocks.middle);
        blocks.ready = true;
        // Those that changed first come first. When very many change, the rest has to wait.
        int drawn = 0;
        while (!blocks.changed.empty()) {
            if (drawn >= leastChanged && std::chrono::duration<double>(Clock::now() - began).count() > secondsPerUpdate) break;
            const BlockPlace chunk = blocks.changed.front();
            blocks.changed.pop_front();
            blocks.stale.erase(chunk);
            if (!blocks.shown.contains(chunk)) continue;
            draw(scene, blocks, chunk);
            ++drawn;
        }
        for (int done = 0; !blocks.waiting.empty(); ++done) {
            if (done >= least && std::chrono::duration<double>(Clock::now() - began).count() > secondsPerUpdate) break;
            draw(scene, blocks, blocks.waiting.back());
            blocks.waiting.pop_back();
        }
        // A little further than the view, so walking back and forth does not redo the same chunks.
        std::erase_if(blocks.shown, [&](const auto& entry) {
            if (!tooFar(blocks, entry.first, blocks.middle, 1)) return false;
            if (entry.second != 0 && scene.has(entry.second)) scene.remove(entry.second);
            return true;
        });
        if (blocks.grid->chunksKept() > 4 * (blocks.shown.size() + 64)) blocks.grid->forget(blocks.middle, blocks.view + 2);
    }

    void draw(Scene& scene, BlockWorld& blocks, const BlockPlace& chunk) {
        ObjectId& object = blocks.shown[chunk];
        const auto shape = blocks.grid->chunkShape(chunk, blocks.grid->flat());
        if (!shape.solid && !shape.clear) {
            if (object != 0 && scene.has(object)) scene.remove(object);
            object = 0;
            return;
        }
        if (object == 0) object = scene.add({blocks.grid->chunkMiddle(chunk), {}});
        constexpr double wide = chunkSize;
        Look look{.layer = layer};
        for (const auto& mesh : {shape.solid, shape.clear}) {
            if (mesh) look.parts.push_back({.size = {wide, wide, wide}, .color = {1, 1, 1}, .mesh = mesh, .skin = blocks.grid->kinds().picture()});
        }
        rendering_->setLook(scene.name(), object, std::move(look));
        if (blocks.grid->kinds().anyLight()) rendering_->setLights(scene.name(), object, blocks.grid->chunkLights(chunk));
    }

    World* world_ = nullptr;
    Physics* physics_ = nullptr;
    Rendering* rendering_ = nullptr;
    MessageBus* messages_ = nullptr;
    std::map<std::string, ShapeMaker> shapes_;
    std::map<std::string, BlockWorld> worlds_;
    std::map<std::string, LayerMaker> layers_;
    Subscription sceneRemoved_;
};

} // namespace

std::unique_ptr<Module> makeBlocks() { return std::make_unique<BlocksModule>(); }

} // namespace accursed

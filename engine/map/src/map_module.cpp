// Made by AI
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <sstream>

#include "accursed/blocks/blocks.hpp"
#include "accursed/building/building.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/map/map.hpp"
#include "accursed/project/game_part.hpp"
#include "accursed/project/project.hpp"
#include "accursed/project/text_file.hpp"
#include "accursed/rigging/rigging.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double workSeconds = 0.0015, openSeconds = 0.005; // of each frame, at most, for reading blocks. The second is while the map is open
constexpr int above = 32;              // blocks over the ground in which the highest one is looked for
constexpr int deepest = 12;            // blocks of water that make it darker
constexpr double darker = 0.045;       // for each of those
constexpr double slope = 0.07;         // light or shadow for each block that the ground goes up or down
constexpr int nearParts = 3;           // parts around the player that are there already, so that they are read as they are
constexpr double drawsEvery = 0.25;    // seconds
constexpr int largePixels = 512, smallPixels = 160;
constexpr std::size_t mostListed = 8;  // landmarks in the menu
constexpr double marksShowFrom = 300; // meters away that a mark is on the edge of the small map
constexpr int partWide = chunkSize;
constexpr const char* menuName = "map";
constexpr const char* smallName = "map"; // of the picture for [image]
constexpr Color empty{0.10f, 0.09f, 0.08f};

using PartPlace = std::pair<int, int>;
int down(int at) { return (at >= 0 ? at : at - partWide + 1) / partWide; }
PartPlace partOf(int x, int z) { return {down(x), down(z)}; }

// 16 x 16 columns of the world, from above.
struct Part {
    std::array<Color, partWide * partWide> colors{};
    std::array<int, partWide * partWide> heights{};
    bool ready = false;
};
std::size_t slotOf(int x, int z) { return static_cast<std::size_t>((z - down(z) * partWide) * partWide + (x - down(x) * partWide)); }

struct MapKind { // [map]
    bool there = false;
    std::string file;
    int line = 0;
    std::string title = "Map";
    int sight = 72;                          // blocks around the player that come on the map
    std::vector<int> sizes{128, 256, 512, 1024}; // blocks across
    int start = 1;                           // of those, counted from 0
    int small = 0;                           // blocks across for the picture "map", or 0
};
struct Landmark { // [landmark village]
    std::string file, title;
    int line = 0;
    std::vector<std::string> kinds;
    Color color{1, 0.3f, 0.25f};
};

class MapModule final : public Module, public WorldMap, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-map", {0, 1}, {{"map", {1, 0}}},
                {{"world", {1, 0}}, {"blocks", {1, 4}}, {"world building", {2, 6}}, {"commands", {1, 0}}, {"interface", {1, 7}}, {"rigging", {1, 0}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        blocks_ = &kernel.get<Blocks>();
        building_ = &kernel.get<WorldBuilding>();
        commands_ = &kernel.get<Commands>();
        interface_ = &kernel.get<Interface>();
        rigging_ = &kernel.get<Rigging>();
        game_ = &kernel.get<GameParts>();
        game_->add(*this);
        changed_ = kernel.messages().subscribe<BlockChanged>([this](const BlockChanged& message) {
            if (message.scene == scene_ && parts_.contains(partOf(message.place.x, message.place.z))) columns_.insert({message.place.x, message.place.z});
        });
        marked_ = kernel.messages().subscribe<MapMarked>([this](const MapMarked& message) {
            marks_[{message.scene, message.from}] = message.marks;
            spotsFor_ = {};
        });
        commands_->add({"map", "map: opens the map of where the player was", [this](const std::string&, const Doer&) { open(); }, [](const std::string& rest) {
            if (!rest.empty()) throw CommandError("'" + rest + "' does not belong here");
        }});
        kernel.provide<WorldMap>(*this);
    }
    void stop() noexcept override {
        changed_.reset();
        marked_.reset();
        marks_.clear();
        game_->remove(*this);
        kind_ = {};
        project_ = nullptr;
        forget();
    }

    // ---- The contract ----

    bool isKnown(int x, int z) const override { return parts_.contains(partOf(x, z)); }
    Color colorAt(int x, int z) const override {
        const auto found = parts_.find(partOf(x, z));
        return found == parts_.end() || !found->second.ready ? Color{0, 0, 0} : found->second.colors[slotOf(x, z)];
    }
    Image picture(int x, int z, int across, int pixels) const override {
        across = std::clamp(across, 1, 1 << 16);
        pixels = std::clamp(pixels, 1, 4096);
        Image image{pixels, pixels, std::vector<std::uint8_t>(static_cast<std::size_t>(pixels) * static_cast<std::size_t>(pixels) * 4)};
        const double step = static_cast<double>(across) / pixels;
        std::vector<int> before(static_cast<std::size_t>(pixels), noHeight), columns(static_cast<std::size_t>(pixels));
        for (int i = 0; i < pixels; ++i) columns[static_cast<std::size_t>(i)] = static_cast<int>(std::floor(x - across / 2.0 + (i + 0.5) * step + 0.5));
        int lastZ = 0;
        std::vector<int> row(static_cast<std::size_t>(pixels), noHeight);
        for (int i = 0; i < pixels; ++i) {
            const int atZ = static_cast<int>(std::floor(z + across / 2.0 - (i + 0.5) * step + 0.5));
            if (i > 0 && atZ != lastZ) before = row; // the heights to the north, for light and shadow
            lastZ = atZ;
            const Part* part = nullptr;
            std::optional<int> partX;
            for (int j = 0; j < pixels; ++j) {
                const auto n = static_cast<std::size_t>(j);
                const int atX = columns[n];
                if (!partX || *partX != down(atX)) {
                    partX = down(atX);
                    const auto found = parts_.find({*partX, down(atZ)});
                    part = found == parts_.end() || !found->second.ready ? nullptr : &found->second;
                }
                Color color = empty;
                row[n] = noHeight;
                if (part) {
                    const std::size_t slot = slotOf(atX, atZ);
                    row[n] = part->heights[slot];
                    const auto lit = static_cast<float>(before[n] == noHeight ? 1 : 1 + std::clamp((row[n] - before[n]) * slope, -0.28, 0.2));
                    color = part->colors[slot];
                    for (float* one : {&color.red, &color.green, &color.blue}) *one *= lit;
                }
                put(image, j, i, color);
            }
        }
        return image;
    }
    void open() override {
        const BlockGrid* grid = blocks_->find(scene_);
        const auto at = playerAt();
        if (!kind_.there || !project_ || !grid || grid->flat() || !at) return interface_->say(interface_->translate("There is no map of this place"));
        const BlockPlace place = blockAt(at->position);
        x_ = place.x;
        z_ = place.z;
        follows_ = true;
        left_ = {0, 0};
        turnTo();
        MenuData menu{.title = interface_->translate(kind_.title), .text = "", .choices = {}, .pauses = false, .name = menuName};
        menu.image = [this] { return large_; };
        menu.dragged = [this](double right, double down) { drag(right * across(), down * across()); };
        menu.scrolled = [this](int by) { resize(-by); };
        menu.again = 0.5;
        menu.refill = [this](MenuData& data) { fill(data); };
        interface_->open(std::move(menu));
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"map", "landmark"}; }
    void load(const GameData& game) override {
        MapKind kind;
        std::vector<Landmark> landmarks;
        for (const auto& [scene, section] : game.others) {
            const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
            Fields fields(section);
            if (section.kind == "landmark") {
                if (section.name.empty()) wrong("This needs a name, such as [landmark village]");
                Landmark one{.file = section.file, .title = fields.text("title", section.name), .line = section.line};
                one.kinds = wordsIn(fields.text("kinds", section.name));
                one.color = fields.color("color", one.color);
                fields.finish();
                landmarks.push_back(std::move(one));
            }
            if (section.kind != "map") continue;
            if (kind.there) wrong("There is more than one [map]");
            const auto whole = [&](const std::string& key, int usual, int least, int most) {
                const double value = fields.number(key, usual);
                if (!(value >= least && value <= most)) wrong("'" + key + "' should be from " + std::to_string(least) + " to " + std::to_string(most));
                return static_cast<int>(value);
            };
            kind.there = true;
            kind.file = section.file;
            kind.line = section.line;
            kind.title = fields.text("title", kind.title);
            kind.sight = whole("sight", kind.sight, 8, 160);
            kind.small = whole("small", kind.small, 0, 512);
            if (const std::string sizes = fields.text("sizes", ""); !sizes.empty()) {
                kind.sizes.clear();
                for (const auto& word : wordsIn(sizes)) {
                    const auto size = numberIn(word);
                    if (!size || !(*size >= 16 && *size <= 4096)) wrong("'sizes' should be numbers of blocks from 16 to 4096, such as: sizes = 128, 256, 512");
                    kind.sizes.push_back(static_cast<int>(*size));
                }
                if (kind.sizes.empty()) wrong("'sizes' should have at least one number of blocks");
                std::sort(kind.sizes.begin(), kind.sizes.end());
            }
            kind.start = std::min(static_cast<int>(kind.sizes.size()) - 1, 1);
            fields.finish();
        }
        kind_ = std::move(kind);
        landmarks_ = std::move(landmarks);
        size_ = static_cast<std::size_t>(kind_.start);
    }
    void check(const GameData&) override {
        for (const auto& one : landmarks_) {
            for (const auto& kind : one.kinds) {
                if (!building_->isStructure(kind)) throw ProjectError(one.file, one.line, "There is no [structure], [building], [village] or [dungeon] named '" + kind + "'");
            }
        }
    }
    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
        forget();
        remember();
    }
    void leave() override {
        keep();
        forget();
        project_ = nullptr;
        scene_.clear();
    }
    // Only where the player was. The colors follow from the world.
    void save(SaveData& to) const override {
        if (!kind_.there) return;
        auto all = kept_;
        if (!scene_.empty()) all[scene_] = known();
        for (const auto& [scene, rows] : all) {
            for (const auto& [z, line] : rows) to["map"][scene + "/" + std::to_string(z)] = line;
        }
    }
    void restore(const SaveData& from) override {
        forget();
        kept_.clear();
        if (const auto group = from.find("map"); group != from.end()) {
            for (const auto& [key, line] : group->second) {
                const auto slash = key.rfind('/');
                if (slash == std::string::npos) continue;
                if (const auto z = numberIn(key.substr(slash + 1)); z && std::abs(*z) < 1e7) kept_[key.substr(0, slash)][static_cast<int>(*z)] = line;
            }
        }
        remember();
    }

    void tick(double seconds) override {
        const BlockGrid* grid = project_ && kind_.there ? blocks_->find(scene_) : nullptr;
        const auto at = playerAt();
        if (!grid || grid->flat() || !at) return;
        if (kinds_ != &grid->kinds() || learned_ != grid->kinds().count()) learn(grid->kinds());
        const BlockPlace place = blockAt(at->position);
        const bool opened = interface_->menu() && interface_->menu()->name == menuName;
        if (const PartPlace now = partOf(place.x, place.z); !seenFrom_ || *seenFrom_ != now) {
            seenFrom_ = now;
            see(place);
            if (!opened) nearestFirst(place.x, place.z);
        }
        read(*grid, opened ? openSeconds : workSeconds);
        if ((untilDraw_ -= seconds) > 0 && !drawNow_) return;
        untilDraw_ = drawsEvery;
        if (opened) {
            if (follows_) {
                x_ = place.x;
                z_ = place.z;
            }
            renew(large_, drawn(x_, z_, across(), largePixels, true));
        }
        drawNow_ = false;
        if (kind_.small <= 0) return;
        if (renew(small_, drawn(place.x, place.z, kind_.small, smallPixels, false))) interface_->givePicture(smallName, small_);
    }

private:
    static constexpr int noHeight = -1000000;
    using Rows = std::map<int, std::string>; // for each row of parts, those that are known, such as "-3..4, 7"

    static std::vector<std::string> wordsIn(const std::string& text) {
        std::vector<std::string> all;
        std::istringstream from(text);
        for (std::string one; std::getline(from, one, ',');) {
            if (one = trimmed(one); !one.empty()) all.push_back(one);
        }
        return all;
    }
    static void put(Image& image, int x, int y, const Color& color) {
        if (x < 0 || y < 0 || x >= image.width || y >= image.height) return;
        std::uint8_t* pixel = &image.pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(x)) * 4];
        const auto whole = [](float part) { return static_cast<std::uint8_t>(std::clamp(part, 0.0f, 1.0f) * 255 + 0.5f); };
        pixel[0] = whole(color.red);
        pixel[1] = whole(color.green);
        pixel[2] = whole(color.blue);
        pixel[3] = 255;
    }
    [[nodiscard]] int across() const { return kind_.sizes.at(std::min(size_, kind_.sizes.size() - 1)); }
    [[nodiscard]] std::optional<Placement> playerAt() const {
        const Scene* scene = project_ ? world_->findScene(scene_) : nullptr;
        const ObjectId player = project_ ? project_->player() : 0;
        if (!scene || player == 0 || !scene->has(player)) return std::nullopt;
        return scene->placement(player);
    }
    void forget() {
        parts_.clear();
        todo_.clear();
        columns_.clear();
        seenFrom_.reset();
        spots_.clear();
        spotsFor_ = {};
        large_ = small_ = nullptr;
        interface_->givePicture(smallName, nullptr);
        kinds_ = nullptr;
        untilDraw_ = 0;
    }

    // ---- What is known ----

    [[nodiscard]] Rows known() const {
        std::map<int, std::vector<int>> all;
        for (const auto& [place, part] : parts_) all[place.second].push_back(place.first); // from low to high
        Rows rows;
        for (const auto& [z, xs] : all) {
            std::string& line = rows[z];
            for (std::size_t i = 0; i < xs.size();) {
                std::size_t last = i;
                while (last + 1 < xs.size() && xs[last + 1] == xs[last] + 1) ++last;
                line += (line.empty() ? "" : ", ") + std::to_string(xs[i]) + (last > i ? ".." + std::to_string(xs[last]) : "");
                i = last + 1;
            }
        }
        return rows;
    }
    void keep() {
        if (!scene_.empty() && !parts_.empty()) kept_[scene_] = known();
    }
    void remember() {
        const auto found = kept_.find(scene_);
        if (scene_.empty() || found == kept_.end()) return;
        for (const auto& [z, line] : found->second) {
            for (const auto& word : wordsIn(line)) {
                const auto dots = word.find("..");
                const auto first = numberIn(word.substr(0, dots)), last = dots == std::string::npos ? first : numberIn(word.substr(dots + 2));
                if (!first || !last || std::abs(*first) > 1e7 || *last < *first || *last - *first > 1e5) continue;
                for (int x = static_cast<int>(*first); x <= static_cast<int>(*last); ++x) add({x, z});
            }
        }
    }
    void add(const PartPlace& place) {
        if (parts_.try_emplace(place).second) todo_.push_back(place);
    }
    void see(const BlockPlace& from) {
        const auto [px, pz] = partOf(from.x, from.z);
        const int reach = kind_.sight / partWide + 1;
        for (int x = px - reach; x <= px + reach; ++x) {
            for (int z = pz - reach; z <= pz + reach; ++z) {
                const double far = std::hypot((x + 0.5) * partWide - from.x, (z + 0.5) * partWide - from.z);
                if (far <= kind_.sight) add({x, z});
            }
        }
    }
    void nearestFirst(int x, int z) {
        const auto far = [&](const PartPlace& one) { return std::abs((one.first + 0.5) * partWide - x) + std::abs((one.second + 0.5) * partWide - z); };
        std::sort(todo_.begin(), todo_.end(), [&](const PartPlace& a, const PartPlace& b) { return far(a) < far(b); });
    }

    // ---- Reading the blocks ----

    // The average of what one sees of a block from above.
    void learn(const BlockKinds& kinds) {
        kinds_ = &kinds;
        learned_ = kinds.count();
        looks_.assign(learned_ + 1, {});
        for (std::size_t i = 1; i <= learned_; ++i) {
            const auto id = static_cast<BlockId>(i);
            const BlockKind& kind = kinds.kind(id);
            Look& look = looks_[i];
            look.fluid = !kind.fluid.empty();
            look.seen = kind.solid || look.fluid;
            if (!look.seen) continue;
            look.color = colorFromAbove(kinds, id);
        }
    }

    // The highest block of a column, and its color.
    void readColumn(const BlockGrid& grid, Part& part, int x, int z, bool near) const {
        const Landscape& land = grid.landscape();
        const int from = std::min(land.top(x, z) + above, grid.highest());
        std::array<BlockId, chunkSize> made{};
        std::optional<int> low;
        const auto at = [&](int y) -> BlockId {
            if (near) return grid.at({x, y, z});
            if (const auto change = grid.changes().find({x, y, z}); change != grid.changes().end()) return change->second.block;
            if (const int wanted = down(y) * chunkSize; !low || *low != wanted) {
                low = wanted;
                made.fill(air);
                land.column(x, z, wanted, made);
            }
            return made[static_cast<std::size_t>(y - *low)];
        };
        const std::size_t slot = slotOf(x, z);
        part.colors[slot] = empty;
        part.heights[slot] = noHeight;
        for (int y = from; y >= grid.lowest(); --y) {
            const BlockId block = at(y);
            if (block == air || block >= looks_.size() || !looks_[block].seen) continue;
            part.heights[slot] = y;
            Color color = looks_[block].color;
            if (looks_[block].fluid) {
                int deep = 1;
                while (deep < deepest && y - deep >= grid.lowest()) {
                    const BlockId below = at(y - deep);
                    if (below == air || below >= looks_.size() || !looks_[below].fluid) break;
                    ++deep;
                }
                for (float* one : {&color.red, &color.green, &color.blue}) *one = static_cast<float>(*one * (1 - darker * (deep - 1)));
            }
            part.colors[slot] = color;
            return;
        }
    }
    void read(const BlockGrid& grid, double most) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(most);
        const auto late = [&] { return std::chrono::steady_clock::now() >= end; };
        const auto near = [&](const PartPlace& place) { return seenFrom_ && std::max(std::abs(place.first - seenFrom_->first), std::abs(place.second - seenFrom_->second)) <= nearParts; };
        while (!columns_.empty() && !late()) {
            const auto [x, z] = *columns_.begin();
            columns_.erase(columns_.begin());
            const auto part = parts_.find(partOf(x, z));
            if (part != parts_.end() && part->second.ready) readColumn(grid, part->second, x, z, near(part->first));
        }
        while (!todo_.empty() && !late()) {
            const PartPlace place = todo_.front();
            if (!reading_ || reading_->first != place) reading_ = {place, 0};
            Part& part = parts_[place];
            int& column = reading_->second;
            for (; column < partWide * partWide && !late(); ++column) readColumn(grid, part, place.first * partWide + column % partWide, place.second * partWide + column / partWide, near(place));
            if (column < partWide * partWide) return;
            part.ready = true;
            reading_.reset();
            todo_.pop_front();
        }
    }

    // ---- The picture and the menu ----

    struct Spot {
        std::string title, name;
        Color color;
        int x = 0, z = 0;
    };
    // Landmarks on the part of the map that is shown. Only those at places that are known.
    const std::vector<Spot>& spots(int x, int z, int reach) const {
        const std::array<int, 4> now{x, z, reach, static_cast<int>(parts_.size())};
        if (spotsFor_ == now) return spots_;
        spotsFor_ = now;
        spots_.clear();
        std::map<std::string, const Landmark*> marks;
        std::vector<std::string> kinds;
        for (const auto& mark : landmarks_) {
            for (const auto& kind : mark.kinds) {
                if (marks.emplace(kind, &mark).second) kinds.push_back(kind);
            }
        }
        const auto settlements = kinds.empty() ? std::vector<Settlement>{} : building_->settlements(scene_, {x, 0, z}, reach, kinds);
        for (const auto& one : settlements) {
            const Landmark& mark = *marks.at(one.kind);
            if (isKnown(one.middle.x, one.middle.z)) spots_.push_back({mark.title, one.name, mark.color, one.middle.x, one.middle.z});
        }
        for (const MapMark& one : markedHere()) {
            if (std::max(std::abs(one.x - x), std::abs(one.z - z)) <= reach) spots_.push_back({one.title, "", one.color, one.x, one.z});
        }
        const auto far = [&](const Spot& one) { return std::hypot(one.x - x, one.z - z); };
        std::stable_sort(spots_.begin(), spots_.end(), [&](const Spot& a, const Spot& b) { return far(a) < far(b); });
        return spots_;
    }
    // What other parts of the game have marked in this scene.
    [[nodiscard]] std::vector<MapMark> markedHere() const {
        std::vector<MapMark> all;
        for (const auto& [from, some] : marks_) {
            if (from.first == scene_) all.insert(all.end(), some.begin(), some.end());
        }
        return all;
    }
    static void diamond(Image& image, double x, double y, int size, const Color& color) {
        for (int i = -size - 2; i <= size + 2; ++i) {
            for (int j = -size - 2; j <= size + 2; ++j) {
                const int far = std::abs(i) + std::abs(j);
                if (far <= size + 2) put(image, static_cast<int>(x) + i, static_cast<int>(y) + j, far > size ? Color{0, 0, 0} : color);
            }
        }
    }
    [[nodiscard]] Image drawn(int x, int z, int wide, int pixels, bool withSpots) const {
        Image image = picture(x, z, wide, pixels);
        const double scale = static_cast<double>(pixels) / wide;
        const auto toX = [&](double at) { return (at - x) * scale + pixels / 2.0; };
        const auto toY = [&](double at) { return (z - at) * scale + pixels / 2.0; };
        const int size = std::max(pixels / 80, 3);
        if (withSpots) {
            for (const auto& one : spots(x, z, wide / 2)) diamond(image, toX(one.x), toY(one.z), size, one.color);
        } else {
            // On the small map those that are near are at its edge, so that one knows where to go.
            for (const MapMark& one : markedHere()) {
                const double most = std::max(std::abs(one.x - x), std::abs(one.z - z)), edge = wide / 2.0 - (size + 2) / scale;
                if (most > marksShowFrom) continue;
                const double part = most > edge ? edge / most : 1;
                diamond(image, toX(x + (one.x - x) * part), toY(z + (one.z - z) * part), size, one.color);
            }
        }
        // Every player is an arrow, the own one white.
        const Scene* scene = world_->findScene(scene_);
        for (const auto& object : project_->objects()) {
            if (!object.data->player || !scene || !scene->has(object.id)) continue;
            const Placement at = scene->placement(object.id);
            const double angle = rigging_->rig(scene_, object.id) ? rigging_->facing(scene_, object.id).across * 0.01745329252 : 0;
            arrow(image, toX(at.position.x), toY(at.position.z), -std::sin(angle), std::cos(angle), size * 1.7, object.id == project_->player() ? Color{} : Color{1, 0.85f, 0.2f});
        }
        return image;
    }
    // aimX and aimY are where it points in the picture.
    static void arrow(Image& image, double x, double y, double aimX, double aimY, double size, const Color& color) {
        const auto inside = [&](double i, double j, double large) {
            const double along = i * aimX + j * aimY, beside = std::abs(i * aimY - j * aimX);
            return along > -large * 0.8 && along < large && beside < (large - along) * 0.45;
        };
        const int reach = static_cast<int>(size) + 4;
        for (int i = -reach; i <= reach; ++i) {
            for (int j = -reach; j <= reach; ++j) {
                if (inside(i, j, size)) put(image, static_cast<int>(x) + i, static_cast<int>(y) + j, color);
                else if (inside(i, j, size + 2.5)) put(image, static_cast<int>(x) + i, static_cast<int>(y) + j, {0, 0, 0});
            }
        }
    }

    // Keeps the old picture when nothing in it is different.
    static bool renew(std::shared_ptr<const Image>& old, Image made) {
        if (old && old->width == made.width && old->pixels == made.pixels) return false;
        old = std::make_shared<const Image>(std::move(made));
        return true;
    }
    // Shows another part, and reads the blocks there first.
    void turnTo() {
        nearestFirst(x_, z_);
        drawNow_ = true;
        renew(large_, drawn(x_, z_, across(), largePixels, true));
    }
    void resize(int by) {
        size_ = static_cast<std::size_t>(std::clamp(static_cast<int>(size_) + by, 0, static_cast<int>(kind_.sizes.size()) - 1));
        turnTo();
    }
    // Pulls the land along by this many blocks, so that one looks at what is on the other side. What is less than a block is kept.
    void drag(double right, double down) {
        left_.first -= right;
        left_.second += down;
        const double x = std::trunc(left_.first), z = std::trunc(left_.second);
        if (x == 0 && z == 0) return;
        left_ = {left_.first - x, left_.second - z};
        follows_ = false;
        x_ += static_cast<int>(x);
        z_ += static_cast<int>(z);
        turnTo();
    }
    void fill(MenuData& data) {
        data.choices.clear();
        const auto say = [this](const std::string& text) { return interface_->translate(text); };
        const auto moved = [this](int x, int z) {
            follows_ = false;
            x_ += x * across() / 4;
            z_ += z * across() / 4;
            turnTo();
        };
        MenuChoice wide{.text = say("Width"), .chosen = {}, .closes = false};
        wide.value = [this] { return std::to_string(across()) + " m"; };
        wide.turned = [this](int by) { resize(by); };
        data.choices.push_back(std::move(wide));
        MenuChoice east{.text = say("West and east"), .chosen = {}, .closes = false};
        east.value = [this] { return std::to_string(x_); };
        east.turned = [moved](int by) { moved(by, 0); };
        data.choices.push_back(std::move(east));
        MenuChoice north{.text = say("South and north"), .chosen = {}, .closes = false};
        north.value = [this] { return std::to_string(z_); };
        north.turned = [moved](int by) { moved(0, by); };
        data.choices.push_back(std::move(north));
        data.choices.push_back({.text = say("Back to me"), .chosen = [this] {
                                    follows_ = true;
                                    if (const auto at = playerAt()) {
                                        x_ = blockAt(at->position).x;
                                        z_ = blockAt(at->position).z;
                                    }
                                    turnTo();
                                }, .closes = false});
        const auto all = spots(x_, z_, across() / 2);
        for (std::size_t i = 0; i < all.size() && i < mostListed; ++i) {
            const Spot& one = all[i];
            data.choices.push_back({.text = one.name.empty() ? say(one.title) : one.name + ", " + say(one.title), .chosen = [this, x = one.x, z = one.z] {
                                        follows_ = false;
                                        x_ = x;
                                        z_ = z;
                                        turnTo();
                                    }, .closes = false});
        }
    }

    struct Look {
        bool seen = false, fluid = false;
        Color color;
    };

    World* world_ = nullptr;
    Blocks* blocks_ = nullptr;
    WorldBuilding* building_ = nullptr;
    Commands* commands_ = nullptr;
    Interface* interface_ = nullptr;
    Rigging* rigging_ = nullptr;
    GameParts* game_ = nullptr;
    Project* project_ = nullptr;
    Subscription changed_, marked_;
    std::map<std::pair<std::string, std::string>, std::vector<MapMark>> marks_; // by scene and who sent them

    MapKind kind_;
    std::vector<Landmark> landmarks_;
    std::string scene_;
    std::map<std::string, Rows> kept_;     // for each scene that is not running
    std::map<PartPlace, Part> parts_;      // everything that is known
    std::deque<PartPlace> todo_;           // that has to be read
    std::set<std::pair<int, int>> columns_; // that changed
    std::optional<std::pair<PartPlace, int>> reading_;
    std::optional<PartPlace> seenFrom_;
    const BlockKinds* kinds_ = nullptr;
    std::size_t learned_ = 0;
    std::vector<Look> looks_;              // by the number of the block

    int x_ = 0, z_ = 0;                    // the middle of the open map
    std::size_t size_ = 0;
    bool follows_ = true, drawNow_ = false;
    std::pair<double, double> left_{0, 0}; // blocks that were pulled, but are not a whole one yet
    double untilDraw_ = 0;
    std::shared_ptr<const Image> large_, small_;
    mutable std::vector<Spot> spots_;
    mutable std::array<int, 4> spotsFor_{};
};

} // namespace

std::unique_ptr<Module> makeWorldMap() { return std::make_unique<MapModule>(); }

} // namespace accursed

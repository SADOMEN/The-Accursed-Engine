// Made by AI
#include "accursed/building/building.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <sstream>
#include <utility>
#include <vector>

#include "accursed/commands/commands.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/project/project.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

constexpr int freeStart = 3; // blocks around 0, 0 where nothing grows, because players usually start there

// From 0 to 1, always the same for the same place.
double chance(std::uint32_t seed, int x, int z, std::uint32_t what) {
    std::uint32_t h = seed * 0x9E3779B1u + what * 0x7F4A7C15u + 0x51ED270Bu;
    for (const int value : {x, z}) {
        h ^= static_cast<std::uint32_t>(value) * 0x85EBCA6Bu;
        h = (h ^ (h >> 15)) * 0xC2B2AE35u;
        h ^= h >> 13;
    }
    return h / 4294967296.0;
}
int cellOf(int value, int size) { return value >= 0 ? value / size : (value + 1) / size - 1; }

// As it is in the files.
struct BiomeData {
    std::string name, scene, surface, under;
    std::string file;
    int line = 0;
};
struct GrowthData {
    std::string name, scene, block, structure, on;
    std::vector<std::string> biomes;
    int every = 8;
    double chance = 1;
    int sink = 0;
    std::optional<Vec3> at; // one, at this place
    bool ground = true;     // whether the height of at is measured from the ground
    std::string file;
    int line = 0;
};

// The same, for one landscape, with the numbers of its blocks.
struct Biome {
    std::string name;
    BlockId surface = air, under = air; // or air to leave it
};
struct Growth {
    struct Piece {
        int y = 0;
        BlockId block = air;
    };
    std::map<std::pair<int, int>, std::vector<Piece>> columns; // by x and z from its middle
    int reach = 0;
    std::vector<std::size_t> biomes; // empty for all of them
    BlockId on = air;                // or air for any
    int every = 8, sink = 0;
    double chance = 1;
    std::optional<Vec3> at;
    bool ground = true;
};

// Another landscape, with more on it.
class Grown final : public Landscape {
public:
    Grown(std::shared_ptr<const Landscape> base, const LandscapeSettings& settings, std::vector<Biome> biomes, double biomeSize, std::vector<Growth> growths, int above)
        : base_(std::move(base)), s_(settings), biomes_(std::move(biomes)), biomeSize_(biomeSize), growths_(std::move(growths)), above_(above) {}

    int surface(int x, int z) const override { return base_->surface(x, z); }
    int lowest() const override { return base_->lowest(); }
    int highest() const override { return base_->highest() + above_; }

    void column(int x, int z, int lowY, std::span<BlockId, chunkSize> blocks) const override {
        base_->column(x, z, lowY, blocks);
        if (!biomes_.empty()) {
            const Biome& biome = biomes_[biomeAt(x, z)];
            const int top = surface(x, z);
            for (int i = 0; i < chunkSize; ++i) {
                BlockId& block = blocks[static_cast<std::size_t>(i)];
                if (block == air) continue;
                const int y = lowY + i;
                if (y == top - 1 && biome.surface != air) block = biome.surface;
                else if (y < top - 1 && y >= top - 1 - s_.topsoil && biome.under != air) block = biome.under;
            }
        }
        for (std::size_t i = 0; i < growths_.size(); ++i) grow(growths_[i], static_cast<std::uint32_t>(i), x, z, lowY, blocks);
    }

private:
    // The world is split between places spread around it, each with a biome.
    [[nodiscard]] std::size_t biomeAt(int x, int z) const {
        const int size = static_cast<int>(biomeSize_), cx = cellOf(x, size), cz = cellOf(z, size);
        double nearest = 1e30;
        std::size_t best = 0;
        for (int dx = -1; dx <= 1; ++dx) {
            for (int dz = s_.flat ? 0 : -1; dz <= (s_.flat ? 0 : 1); ++dz) {
                const int ax = cx + dx, az = cz + dz;
                const double px = (ax + chance(s_.seed, ax, az, 1001)) * size - x, pz = s_.flat ? 0 : (az + chance(s_.seed, ax, az, 1002)) * size - z;
                const double away = px * px + pz * pz;
                if (away >= nearest) continue;
                nearest = away;
                best = std::min(static_cast<std::size_t>(chance(s_.seed, ax, az, 1003) * static_cast<double>(biomes_.size())), biomes_.size() - 1);
            }
        }
        return best;
    }

    void grow(const Growth& one, std::uint32_t number, int x, int z, int lowY, std::span<BlockId, chunkSize> blocks) const {
        if (one.at) {
            const BlockPlace at = blockAt(*one.at);
            put(one, at.x, at.y + (one.ground ? surface(at.x, at.z) : 0), at.z, x, z, lowY, blocks);
            return;
        }
        for (int cx = cellOf(x - one.reach, one.every); cx <= cellOf(x + one.reach, one.every); ++cx) {
            for (int cz = s_.flat ? 0 : cellOf(z - one.reach, one.every); cz <= (s_.flat ? 0 : cellOf(z + one.reach, one.every)); ++cz) {
                if (chance(s_.seed, cx, cz, number * 3 + 1) >= one.chance) continue;
                const int ox = cx * one.every + static_cast<int>(chance(s_.seed, cx, cz, number * 3 + 2) * one.every);
                const int oz = s_.flat ? 0 : cz * one.every + static_cast<int>(chance(s_.seed, cx, cz, number * 3 + 3) * one.every);
                if (std::abs(ox - x) > one.reach || std::abs(oz - z) > one.reach) continue;
                if (std::abs(ox) <= freeStart + one.reach && std::abs(oz) <= freeStart + one.reach) continue;
                const std::size_t biome = biomes_.empty() ? 0 : biomeAt(ox, oz);
                if (!one.biomes.empty() && std::find(one.biomes.begin(), one.biomes.end(), biome) == one.biomes.end()) continue;
                const BlockId ground = !biomes_.empty() && biomes_[biome].surface != air ? biomes_[biome].surface : s_.surface;
                if (one.on != air && one.on != ground) continue;
                put(one, ox, surface(ox, oz), oz, x, z, lowY, blocks);
            }
        }
    }

    static void put(const Growth& one, int ox, int oy, int oz, int x, int z, int lowY, std::span<BlockId, chunkSize> blocks) {
        const auto found = one.columns.find({x - ox, z - oz});
        if (found == one.columns.end()) return;
        for (const auto& piece : found->second) {
            const int i = oy - one.sink + piece.y - lowY;
            if (i >= 0 && i < chunkSize) blocks[static_cast<std::size_t>(i)] = piece.block;
        }
    }

    std::shared_ptr<const Landscape> base_;
    LandscapeSettings s_;
    std::vector<Biome> biomes_;
    double biomeSize_;
    std::vector<Growth> growths_;
    int above_;
};

// "[blocks]" says which letter is which block. "[layer]" is a piece seen from above, from the lowest
// one up, and "[wall]" a piece seen from the front, from the nearest one back.
Structure readStructure(const std::vector<Section>& sections, const std::string& name) {
    Structure made{.name = name};
    std::map<char, std::string> letters;
    std::vector<std::vector<std::string>> pieces;
    std::string kind;
    const auto wrong = [](const Section& section, int line, const std::string& what) { throw ProjectError(section.file, line, what); };
    for (const auto& section : sections) {
        if (section.kind.empty() && section.settings.empty()) continue;
        if (section.kind == "blocks") {
            for (const auto& setting : section.settings) {
                if (setting.key.size() != 1 || setting.key == "." || setting.key == "_") wrong(section, setting.line, "Use one letter for each block, such as: w = wood");
                letters[setting.key[0]] = setting.value;
            }
        } else if (section.kind == "layer" || section.kind == "wall") {
            if (!kind.empty() && kind != section.kind) wrong(section, section.line, "Use only [layer] or only [wall] in one structure");
            kind = section.kind;
            pieces.emplace_back();
            for (const auto& setting : section.settings) {
                for (const char letter : setting.value) {
                    if (letter != '.' && letter != '_' && !letters.contains(letter)) wrong(section, setting.line, std::string("There is no '") + letter + "' in [blocks]. Use . for nothing and _ for a hole");
                }
                pieces.back().push_back(setting.value);
            }
        } else wrong(section, section.line, "A structure has [blocks], and then [layer] or [wall]");
    }
    std::size_t wide = 0, rows = 0;
    for (const auto& piece : pieces) {
        rows = std::max(rows, piece.size());
        for (const auto& row : piece) wide = std::max(wide, row.size());
    }
    if (wide == 0) throw ProjectError("structures/" + name + ".txt", 1, "This structure has no blocks");
    if (wide > 64 || rows > 64 || pieces.size() > 64) throw ProjectError("structures/" + name + ".txt", 1, "A structure can be 64 blocks wide, high and deep at most");
    const int middleX = static_cast<int>(wide) / 2, middleZ = static_cast<int>(kind == "layer" ? rows : pieces.size()) / 2;
    for (std::size_t p = 0; p < pieces.size(); ++p) {
        for (std::size_t r = 0; r < pieces[p].size(); ++r) {
            for (std::size_t c = 0; c < pieces[p][r].size(); ++c) {
                const char letter = pieces[p][r][c];
                if (letter == '.') continue;
                const int row = static_cast<int>(r), piece = static_cast<int>(p), x = static_cast<int>(c) - middleX;
                // The top row of a layer is the furthest away, like on a map.
                const BlockPlace at = kind == "layer" ? BlockPlace{x, piece, static_cast<int>(rows) - 1 - row - middleZ} : BlockPlace{x, static_cast<int>(rows) - 1 - row, piece - middleZ};
                made.blocks[at] = letter == '_' ? "" : letters.at(letter);
                made.reach = std::max({made.reach, std::abs(at.x), std::abs(at.z)});
                made.highest = std::max(made.highest, at.y);
            }
        }
    }
    return made;
}

class WorldBuildingModule final : public Module, public WorldBuilding, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-world-building", {0, 1}, {{"world building", {1, 0}}}, {{"world", {1, 0}}, {"blocks", {1, 2}}, {"assets", {1, 0}}, {"commands", {1, 0}}, {"game parts", {1, 0}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        blocks_ = &kernel.get<Blocks>();
        assets_ = &kernel.get<Assets>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        blocks_->addLayer("AI_accursed-world-building", [this](std::shared_ptr<const Landscape> base, const LandscapeSettings& settings, const BlockKinds& kinds) { return grown(std::move(base), settings, kinds); });
        auto& commands = kernel.get<Commands>();
        commands.add({"build", "build <structure>: puts a structure where the command is done. Add 'at <x>, <y>, <z>' for another place", [this](const std::string& rest, const Doer& doer) {
            const auto [name, at] = nameAndPlace(rest);
            build(scene_, name, at ? blockAt(*at) : placeOf(doer));
        }, [this](const std::string& rest) {
            const std::string name = nameAndPlace(rest).first;
            if (!structures_.contains(name)) throw CommandError("There is no structure named '" + name + "'");
        }});
        commands.add({"set block", "set block <block> at <x>, <y>, <z>: changes one block. Use 'nothing' to take it away", [this](const std::string& rest, const Doer& doer) {
            const auto [name, at] = nameAndPlace(rest);
            const BlockGrid& grid = gridOf(scene_);
            const auto block = name == "nothing" ? std::optional(air) : grid.kinds().find(name);
            if (!block) throw CommandError("There is no block named '" + name + "' in this scene");
            blocks_->setBlock(scene_, at ? blockAt(*at) : placeOf(doer), *block);
        }, [](const std::string& rest) { (void)nameAndPlace(rest); }});
        kernel.provide<WorldBuilding>(*this);
    }

    void stop() noexcept override {
        parts_->remove(*this);
        structures_.clear();
        biomes_.clear();
        growths_.clear();
        scene_.clear();
    }

    const std::map<std::string, Structure>& structures() const override { return structures_; }

    void build(const std::string& scene, const std::string& name, const BlockPlace& at) override {
        const auto found = structures_.find(name);
        if (found == structures_.end()) throw BlocksError("There is no structure named '" + name + "'");
        const BlockGrid& grid = gridOf(scene);
        for (const auto& [place, block] : found->second.blocks) {
            const auto id = block.empty() ? std::optional(air) : grid.kinds().find(block);
            if (!id) throw BlocksError("The structure '" + name + "' needs a block named '" + block + "', which this scene does not have");
            blocks_->setBlock(scene, {at.x + place.x, at.y + place.y, at.z + place.z}, *id);
        }
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"biome", "plant", "structure"}; }
    std::vector<std::string> sceneSettings() const override { return {"biome size"}; }

    void load(const GameData& game) override {
        std::map<std::string, Structure> structures;
        for (const auto& file : assets_->list("structures", {".txt"})) {
            const std::string name = toText(toPath(file).stem());
            structures[name] = readStructure(parseText(readTextFile(*assets_->find(file), file), file), name);
        }
        std::vector<BiomeData> biomes;
        std::vector<GrowthData> growths;
        std::map<std::string, double> sizes;
        for (const auto& [name, scene] : game.scenes) {
            const Section section = othersOf(scene);
            Fields fields(section);
            sizes[name] = fields.number("biome size", 96);
            if (sizes[name] < 8 || sizes[name] > 10000) throw ProjectError(scene.file, 1, "'biome size' should be from 8 to 10000");
        }
        for (const auto& [scene, section] : game.others) {
            if (section.kind == "biome") {
                Fields fields(section);
                biomes.push_back({section.name, scene, fields.text("surface", ""), fields.text("under", ""), section.file, section.line});
                fields.finish();
                if (section.name.empty()) throw ProjectError(section.file, section.line, "This needs a name, such as [biome desert]");
            } else if (section.kind == "plant" || section.kind == "structure") growths.push_back(readGrowth(section, scene, structures));
        }
        structures_ = std::move(structures);
        biomes_ = std::move(biomes);
        growths_ = std::move(growths);
        sizes_ = std::move(sizes);
    }

    [[nodiscard]] bool shows() const override { return true; }
    void enter(Project&, const RunningScene& scene) override { scene_ = scene.name; }
    void leave() override { scene_.clear(); }

private:
    static std::pair<std::string, std::optional<Vec3>> nameAndPlace(const std::string& rest) {
        const auto at = rest.find(" at ");
        if (at == std::string::npos) {
            if (rest.empty()) throw CommandError("This needs a name");
            return {rest, std::nullopt};
        }
        const Section section{.settings = {{"at", trimmed(rest.substr(at + 4)), "", 0}}};
        try {
            return {trimmed(rest.substr(0, at)), Fields(section).vector("at", {})};
        } catch (const ProjectError&) {
            throw CommandError("'" + trimmed(rest.substr(at + 4)) + "' should be two or three numbers, such as 4, 0, 2");
        }
    }

    [[nodiscard]] const BlockGrid& gridOf(const std::string& scene) const {
        if (const BlockGrid* grid = blocks_->find(scene)) return *grid;
        throw BlocksError("This scene has no [landscape] to build in");
    }

    [[nodiscard]] BlockPlace placeOf(const Doer& doer) const {
        const Scene* scene = world_->findScene(scene_);
        for (const ObjectId id : {doer.object, doer.player}) {
            if (scene && id != 0 && scene->has(id)) return blockAt(scene->placement(id).position);
        }
        throw BlocksError("Say where, such as: at 4, 0, 2");
    }

    static GrowthData readGrowth(const Section& section, const std::string& scene, const std::map<std::string, Structure>& structures) {
        const auto wrong = [&](const std::string& what) { throw ProjectError(section.file, section.line, what); };
        if (section.name.empty()) wrong("This needs a name, such as [" + section.kind + " oak]");
        GrowthData made{.name = section.name, .scene = scene, .file = section.file, .line = section.line};
        Fields fields(section);
        if (section.kind == "plant") made.block = fields.text("block", "");
        if (made.block.empty()) made.structure = fields.text("structure", section.name);
        if (!made.structure.empty() && !structures.contains(made.structure)) wrong("There is no structures/" + made.structure + ".txt");
        const double every = fields.number("every", section.kind == "plant" ? 6 : 48), sink = fields.number("sink", 0);
        made.chance = fields.number("chance", 1);
        made.on = fields.text("on", "");
        std::istringstream names(fields.text("biomes", ""));
        for (std::string name; std::getline(names, name, ',');) made.biomes.push_back(trimmed(name));
        if (fields.find("at")) made.at = fields.vector("at", {});
        made.ground = fields.yes("on ground", true);
        fields.finish();
        if (every < 1 || every > 10000 || every != std::floor(every)) wrong("'every' should be a whole number of meters, from 1");
        if (made.chance < 0 || made.chance > 1) wrong("'chance' should be from 0 to 1");
        if (std::abs(sink) > 64 || sink != std::floor(sink)) wrong("'sink' should be a whole number of meters");
        made.every = static_cast<int>(every);
        made.sink = static_cast<int>(sink);
        return made;
    }

    // Adds what belongs to one scene to its landscape.
    std::shared_ptr<const Landscape> grown(std::shared_ptr<const Landscape> base, const LandscapeSettings& settings, const BlockKinds& kinds) const {
        const auto block = [&](const std::string& name, const std::string& file, int line) {
            if (name.empty()) return air;
            if (const auto id = kinds.find(name)) return *id;
            throw ProjectError(file, line, "There is no block or tile named '" + name + "'");
        };
        const auto here = [&](const std::string& scene) { return scene.empty() || scene == settings.scene; };
        std::vector<Biome> biomes;
        for (const auto& biome : biomes_) {
            if (here(biome.scene)) biomes.push_back({biome.name, block(biome.surface, biome.file, biome.line), block(biome.under, biome.file, biome.line)});
        }
        std::vector<Growth> growths;
        int above = 0;
        for (const auto& data : growths_) {
            if (!here(data.scene)) continue;
            Growth made{.every = data.every, .sink = data.sink, .chance = data.chance, .at = data.at, .ground = data.ground};
            made.on = block(data.on, data.file, data.line);
            for (const auto& name : data.biomes) {
                const auto found = std::find_if(biomes.begin(), biomes.end(), [&](const Biome& biome) { return biome.name == name; });
                if (found == biomes.end()) throw ProjectError(data.file, data.line, "There is no [biome " + name + "]");
                made.biomes.push_back(static_cast<std::size_t>(found - biomes.begin()));
            }
            int tall = 1;
            if (!data.block.empty()) made.columns[{0, 0}] = {{0, block(data.block, data.file, data.line)}};
            else {
                const Structure& structure = structures_.at(data.structure);
                for (const auto& [place, name] : structure.blocks) {
                    if (!settings.flat || place.z == 0) made.columns[{place.x, place.z}].push_back({place.y, block(name, data.file, data.line)});
                }
                made.reach = structure.reach;
                tall = structure.highest + 1;
            }
            // Something at a fixed place can be higher than the hills.
            if (data.at) tall += std::max(static_cast<int>(std::ceil(data.at->y)) + (data.ground ? 0 : -base->highest()), 0);
            above = std::max(above, tall - std::min(data.sink, 0));
            growths.push_back(std::move(made));
        }
        if (biomes.empty() && growths.empty()) return base;
        const auto size = sizes_.find(settings.scene);
        return std::make_shared<const Grown>(std::move(base), settings, std::move(biomes), size == sizes_.end() ? 96 : size->second, std::move(growths), above);
    }

    std::map<std::string, Structure> structures_;
    std::vector<BiomeData> biomes_;
    std::vector<GrowthData> growths_;
    std::map<std::string, double> sizes_; // of biomes, by scene
    std::string scene_;
    World* world_ = nullptr;
    Blocks* blocks_ = nullptr;
    Assets* assets_ = nullptr;
    GameParts* parts_ = nullptr;
};

} // namespace

std::unique_ptr<Module> makeWorldBuilding() { return std::make_unique<WorldBuildingModule>(); }

} // namespace accursed

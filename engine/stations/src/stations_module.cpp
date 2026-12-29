// Made by AI
#include "accursed/stations/stations.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <set>
#include <sstream>
#include <utility>

#include "accursed/building/building.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/gameplay/stations.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/project/project.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr int reach = 4; // blocks from the player to a station that the crafting tab can use

class StationsModule final : public Module, public Stations, public CraftingStations, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-stations", {0, 1}, {{"stations", {1, 1}}}, {{"world", {1, 0}}, {"blocks", {1, 3}}, {"commands", {1, 1}}, {"game parts", {1, 0}}, {"interface", {1, 3}}, {"gameplay", {1, 4}}, {"world building", {2, 0}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        blocks_ = &kernel.get<Blocks>();
        interface_ = &kernel.get<Interface>();
        gameplay_ = &kernel.get<Gameplay>();
        building_ = &kernel.get<WorldBuilding>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        gameplay_->useStations(this);
        kernel.provide<Stations>(*this);
    }
    void stop() noexcept override {
        gameplay_->useStations(nullptr);
        parts_->remove(*this);
        kinds_.clear();
        project_ = nullptr;
    }

    // ---- The contract ----

    const std::map<std::string, StationKind>& kinds() const override { return kinds_; }

    StationState state(const std::string& station, const BlockPlace& at) const override { return stateOf(station, at, nullptr); }
    std::vector<BlockPlace> places(const std::string& station, const BlockPlace& at) const override {
        if (named(station).shape.empty()) return {at};
        std::vector<BlockPlace> all;
        if (!stateOf(station, at, &all).finished()) all.clear();
        return all;
    }
    StationState stateOf(const std::string& station, const BlockPlace& at, std::vector<BlockPlace>* where) const {
        const StationKind& kind = named(station);
        const BlockGrid* grid = blocks_->find(scene_);
        StationState best;
        if (kind.shape.empty() || !grid) return best;
        const auto found = building_->structures().find(kind.shape);
        if (found == building_->structures().end()) return best;
        double bestWorth = 0;
        bool first = true;
        const Vec3 away = awayFrom(at);
        for (const auto& [core, coreBlock] : found->second.blocks) {
            if (coreBlock.block != kind.block) continue;
            for (int quarter = 0; quarter < 4; ++quarter) {
                const BlockTurn turn = blockTurn(Turn{0, quarter * 90.0, 0});
                StationState made;
                std::vector<BlockPlace> all;
                double behind = 0;
                for (const auto& [place, block] : found->second.blocks) {
                    if (block.block.empty()) continue; // what is in a hole does not matter
                    const Vec3 way = geometry::apply(rotationOf(turn), Vec3{static_cast<double>(place.x - core.x), static_cast<double>(place.y - core.y), static_cast<double>(place.z - core.z)});
                    const BlockPlace there{at.x + static_cast<int>(std::lround(way.x)), at.y + static_cast<int>(std::lround(way.y)), at.z + static_cast<int>(std::lround(way.z))};
                    ++made.parts;
                    all.push_back(there);
                    behind += geometry::dot(way, away);
                    const BlockId now = grid->at(there);
                    if (now != air && grid->kinds().kind(now).name == block.block) continue;
                    made.missing.push_back({there, block.block, after(block.turn, turn)});
                    if (now != air) ++made.inTheWay;
                }
                // Mostly built this way already, then the least in the way, and then away from the player.
                const double worth = -1e6 * static_cast<double>(made.missing.size()) - 1e4 * made.inTheWay + behind;
                if (!first && worth <= bestWorth) continue;
                first = false;
                bestWorth = worth;
                best = std::move(made);
                if (where) *where = std::move(all);
            }
        }
        std::stable_sort(best.missing.begin(), best.missing.end(), [](const auto& a, const auto& b) { return a.place.y < b.place.y; });
        return best;
    }

    int build(const std::string& station, const BlockPlace& at) override {
        int built = 0;
        for (const auto& part : state(station, at).missing) {
            const BlockGrid* grid = blocks_->find(scene_);
            const auto block = grid ? grid->kinds().find(part.block) : std::nullopt;
            if (!block || grid->at(part.place) != air) continue;
            const std::string item = itemOf(part.block);
            if (!item.empty() && gameplay_->give(item, -1) != -1) continue;
            blocks_->setBlock(scene_, part.place, *block, part.turn);
            ++built;
        }
        return built;
    }

    // ---- What the crafting menu asks ----

    bool has(const std::string& station) const override { return kinds_.contains(station); }
    std::string title(const std::string& station) const override { return has(station) ? kinds_.at(station).title : station; }
    std::string text(const std::string& station) const override { return has(station) ? kinds_.at(station).text : ""; }
    bool makes(const std::string& station, const std::string& wanted) const override {
        std::set<std::string> seen;
        std::vector<std::string> look{station};
        while (!look.empty()) {
            const std::string one = look.back();
            look.pop_back();
            if (one == wanted) return true;
            if (!has(one) || !seen.insert(one).second) continue;
            for (const auto& next : kinds_.at(one).also) look.push_back(next);
        }
        return false;
    }
    std::vector<std::string> near() const override {
        std::vector<std::string> all;
        for (const auto& [station, at] : within()) {
            if (std::find(all.begin(), all.end(), station) == all.end()) all.push_back(station);
        }
        return all;
    }
    std::vector<std::pair<std::string, BlockPlace>> within() const override {
        std::vector<std::pair<std::string, BlockPlace>> all;
        const auto middle = playerPlace();
        const BlockGrid* grid = blocks_->find(scene_);
        if (!middle || !grid || kinds_.empty()) return all;
        std::map<BlockId, std::vector<std::string>> byBlock;
        for (const auto& [station, kind] : kinds_) {
            if (const auto block = grid->kinds().find(kind.block)) byBlock[*block].push_back(station);
        }
        for (int x = -reach; x <= reach; ++x) {
            for (int y = -reach; y <= reach; ++y) {
                for (int z = -reach; z <= reach; ++z) {
                    const BlockPlace at{middle->x + x, middle->y + y, middle->z + z};
                    const BlockId block = grid->at(at);
                    if (block == air) continue;
                    const auto found = byBlock.find(block);
                    if (found == byBlock.end()) continue;
                    for (const auto& station : found->second) {
                        if (state(station, at).finished()) all.emplace_back(station, at);
                    }
                }
            }
        }
        const auto far = [&](const BlockPlace& at) { return (at.x - middle->x) * (at.x - middle->x) + (at.y - middle->y) * (at.y - middle->y) + (at.z - middle->z) * (at.z - middle->z); };
        std::stable_sort(all.begin(), all.end(), [&](const auto& a, const auto& b) { return far(a.second) < far(b.second); });
        return all;
    }
    std::optional<Vec3> nearest(const std::string& station) const override {
        for (const auto& [name, at] : within()) {
            if (name == station) return Vec3{static_cast<double>(at.x), at.y + 0.5, blocks_->find(scene_)->flat() ? 0.0 : at.z};
        }
        return std::nullopt;
    }
    bool ready(const std::string& station, const Doer& doer) override {
        if (!has(station) || !doer.at) return true; // not from a block, such as from a rule of the game
        const BlockPlace at = blockAt(*doer.at);
        if (state(station, at).finished()) return true;
        showUnfinished(station, at);
        return false;
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"station"}; }

    void load(const GameData& game) override {
        std::map<std::string, StationKind> kinds;
        lines_.clear();
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "station") continue;
            const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
            if (section.name.empty()) wrong("This needs a name, such as [station anvil]");
            if (kinds.contains(section.name)) wrong("There are two of these named '" + section.name + "'");
            Fields fields(section);
            std::string usual = section.name;
            if (usual[0] >= 'a' && usual[0] <= 'z') usual[0] = static_cast<char>(usual[0] - 'a' + 'A');
            StationKind made{.name = section.name, .title = fields.text("title", usual), .text = fields.text("text", ""), .block = fields.text("block", section.name), .shape = fields.text("shape", ""), .also = {}};
            std::istringstream pieces(fields.text("also", ""));
            for (std::string piece; std::getline(pieces, piece, ',');) {
                if (!trimmed(piece).empty()) made.also.push_back(trimmed(piece));
            }
            made.speed = fields.number("speed", 1);
            made.power = fields.number("power", 0);
            made.givesPower = fields.number("gives power", 0);
            made.holds = static_cast<int>(fields.number("holds", 0));
            made.holdsMelted = static_cast<int>(fields.number("holds melted", 0));
            if (made.speed <= 0 || made.power < 0 || made.givesPower < 0 || made.holds < 0 || made.holdsMelted < 0) wrong("'speed' should be more than 0, and 'power', 'gives power', 'holds' and 'holds melted' at least 0");
            fields.finish();
            lines_[section.name] = {section.file, section.line};
            kinds[section.name] = std::move(made);
        }
        kinds_ = std::move(kinds);
    }

    // Structures and blocks are read by now.
    void check(const GameData& game) override {
        for (const auto& [name, kind] : kinds_) {
            const auto wrong = [&, name = name](const std::string& what) { throw ProjectError(lines_.at(name).first, lines_.at(name).second, what); };
            const auto known = [&](const std::string& block) {
                return std::any_of(game.scenes.begin(), game.scenes.end(), [&](const auto& scene) { return scene.second.landscape && scene.second.landscape->kinds->find(block); });
            };
            if (!known(kind.block)) wrong("There is no [block " + kind.block + "]. Say which one with 'block'");
            for (const auto& other : kind.also) {
                if (!kinds_.contains(other)) wrong("'also' has '" + other + "', but there is no [station " + other + "]");
            }
            if (kind.shape.empty()) continue;
            const auto shape = building_->structures().find(kind.shape);
            if (shape == building_->structures().end()) wrong("There is no structures/" + kind.shape + ".txt for its 'shape'");
            bool core = false;
            for (const auto& [place, block] : shape->second.blocks) {
                core = core || block.block == kind.block;
                if (!block.block.empty() && !known(block.block)) wrong("structures/" + kind.shape + ".txt has '" + block.block + "', but there is no such block");
            }
            if (!core) wrong("structures/" + kind.shape + ".txt needs the block '" + kind.block + "' somewhere, because that one is used");
        }
    }

    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
    }
    void leave() override {
        project_ = nullptr;
        scene_.clear();
    }

private:
    [[nodiscard]] const StationKind& named(const std::string& station) const {
        const auto found = kinds_.find(station);
        if (found == kinds_.end()) throw CommandError("There is no [station " + station + "]");
        return found->second;
    }

    [[nodiscard]] std::optional<Vec3> playerAt() const {
        const Scene* scene = project_ ? world_->findScene(scene_) : nullptr;
        if (!scene || !scene->has(project_->player())) return std::nullopt;
        return scene->placement(project_->player()).position;
    }
    [[nodiscard]] std::optional<BlockPlace> playerPlace() const {
        const auto at = playerAt();
        return at ? std::optional(blockAt(*at)) : std::nullopt;
    }
    // From the player to a block, along the ground.
    [[nodiscard]] Vec3 awayFrom(const BlockPlace& at) const {
        const auto from = playerAt();
        if (!from) return {0, 0, 1};
        const Vec3 way{at.x + 0.5 - from->x, 0, at.z + 0.5 - from->z};
        const double far = std::sqrt(geometry::dot(way, way));
        return far > 0 ? geometry::times(way, 1 / far) : Vec3{0, 0, 1};
    }

    [[nodiscard]] std::string itemOf(const std::string& block) const {
        const auto& landscape = project_->game().scenes.at(scene_).landscape;
        if (!landscape) return "";
        const auto found = landscape->sounds.find(block);
        return found == landscape->sounds.end() ? "" : found->second.item;
    }

    // Says what is missing, and builds it from what the player carries.
    void showUnfinished(const std::string& station, const BlockPlace& at) {
        const auto say = [this](const std::string& text) { return interface_->translate(text); };
        MenuData menu{.title = say(kinds_.at(station).title)};
        menu.refill = [this, say, station, at](MenuData& data) {
            data.choices.clear();
            const StationState now = state(station, at);
            std::map<std::string, int> missing;
            for (const auto& part : now.missing) ++missing[part.block];
            bool some = false;
            std::vector<MenuDetail> details{{MenuDetail::Look::title, say("It still needs")}};
            for (const auto& [block, count] : missing) {
                const std::string item = itemOf(block);
                const int have = item.empty() ? count : gameplay_->count(item);
                some = some || have > 0;
                const std::string name = item.empty() ? block : say(gameplay_->items().at(item).title);
                details.push_back({have >= count ? MenuDetail::Look::good : MenuDetail::Look::bad, name + "   " + std::to_string(have) + " / " + std::to_string(count)});
            }
            if (now.inTheWay > 0) details.push_back({MenuDetail::Look::bad, say("Other blocks in the way") + ": " + std::to_string(now.inTheWay)});
            if (!kinds_.at(station).text.empty()) {
                details.push_back({});
                details.push_back({MenuDetail::Look::usual, say(kinds_.at(station).text)});
            }
            data.text = std::to_string(now.parts - static_cast<int>(now.missing.size())) + " / " + std::to_string(now.parts) + " " + say("blocks");
            MenuChoice line{say("Build it with what I carry"), [this, station, at] {
                (void)build(station, at);
                if (!state(station, at).finished()) return;
                interface_->close();
                interface_->say(interface_->translate(kinds_.at(station).title) + ": " + interface_->translate("finished"));
            }, false};
            line.details = [details] { return details; };
            line.dim = !some || now.inTheWay == static_cast<int>(now.missing.size());
            data.choices.push_back(line);
            data.choices.push_back({say("Close"), {}});
            data.choices.back().details = line.details;
        };
        interface_->open(std::move(menu));
    }

    std::map<std::string, StationKind> kinds_;
    std::map<std::string, std::pair<std::string, int>> lines_; // where each one is written
    std::string scene_;
    World* world_ = nullptr;
    Blocks* blocks_ = nullptr;
    Interface* interface_ = nullptr;
    Gameplay* gameplay_ = nullptr;
    WorldBuilding* building_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
};

} // namespace

std::unique_ptr<Module> makeStations() { return std::make_unique<StationsModule>(); }

} // namespace accursed

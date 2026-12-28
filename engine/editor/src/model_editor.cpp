// Made by AI
#include "accursed/editor/model_editor.hpp"

#include "accursed/editor/grid_tools.hpp"
#include "accursed/editor/skin_tools.hpp"
#include "accursed/project/game_files.hpp"
#include "accursed/world/geometry.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <set>
#include <system_error>
#include <utility>

namespace accursed {

namespace {

constexpr std::size_t mostRemembered = 500; // changes that can be undone
constexpr std::size_t mostSkinBytes = 400u << 20; // fewer are kept when their skins take up more than this

std::string freeName(const Model& model, const std::string& wanted) {
    const auto taken = [&](const std::string& name) {
        return std::any_of(model.parts.begin(), model.parts.end(), [&](const ModelPart& part) { return part.name == name; });
    };
    if (!taken(wanted)) return wanted;
    int number = 2;
    while (taken(wanted + " " + std::to_string(number))) ++number;
    return wanted + " " + std::to_string(number);
}

// "left arm" becomes "right arm", and the other way round.
std::string otherSide(const std::string& name) {
    for (const auto& [from, to] : {std::pair<std::string, std::string>{"left", "right"}, {"right", "left"}}) {
        if (const auto at = name.find(from); at != std::string::npos) {
            return name.substr(0, at) + to + name.substr(at + from.size());
        }
    }
    return name;
}

bool same(const std::shared_ptr<const Image>& a, const std::shared_ptr<const Image>& b) {
    return a == b || (a && b && a->width == b->width && a->pixels == b->pixels && a->glow == b->glow && a->surface == b->surface);
}
bool same(const std::shared_ptr<const Mesh>& a, const std::shared_ptr<const Mesh>& b) {
    return a == b || (a && b && a->points == b->points && a->faces == b->faces);
}

bool same(const std::vector<PaintLayer>& a, const std::vector<PaintLayer>& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const PaintLayer& p, const PaintLayer& q) {
        return p.name == q.name && p.shown == q.shown && p.strength == q.strength && same(p.skin, q.skin) && same(p.gridSkin, q.gridSkin);
    });
}

bool same(const Model& a, const Model& b) {
    return a.base == b.base && std::equal(a.parts.begin(), a.parts.end(), b.parts.begin(), b.parts.end(), [](const ModelPart& p, const ModelPart& q) {
        return p.name == q.name && p.position == q.position && p.size == q.size && p.turn.x == q.turn.x && p.turn.y == q.turn.y &&
               p.turn.z == q.turn.z && p.color.red == q.color.red && p.color.green == q.color.green && p.color.blue == q.color.blue &&
               same(p.mesh, q.mesh) && same(p.skin, q.skin) && same(p.gridSkin, q.gridSkin) && same(p.layers, q.layers) && p.grids == q.grids &&
               p.glowStrength == q.glowStrength && p.glowReach == q.glowReach && p.joint == q.joint && p.attachedTo == q.attachedTo && p.bendsWith == q.bendsWith && p.wave == q.wave;
    });
}

} // namespace

const std::vector<ModelKind>& modelKinds() {
    static const std::vector<ModelKind> kinds{
        {"player", "Player"}, {"enemy", "Enemy"}, {"item", "Item"}, {"block", "Block"}, {"tile", "Tile"}};
    return kinds;
}

std::vector<std::string> modelNames(const std::filesystem::path& folder) {
    std::vector<std::string> names;
    std::error_code problem;
    for (std::filesystem::directory_iterator entry(folder, problem), end; !problem && entry != end;
         entry.increment(problem)) {
        if (lowercase(toText(entry->path().extension())) == ".txt") names.push_back(toText(entry->path().stem()));
    }
    // Shorter first when they start the same, so Model_6 comes before Model_10.
    const auto key = [](const std::string& name) {
        const auto end = name.find_last_not_of("0123456789") + 1;
        return std::pair(lowercase(name.substr(0, end)), std::pair(name.size() - end, name.substr(end)));
    };
    std::sort(names.begin(), names.end(), [&](const auto& a, const auto& b) { return key(a) < key(b); });
    return names;
}

std::vector<SavedModel> savedModels(const std::filesystem::path& game) {
    std::vector<SavedModel> found;
    if (game.empty()) return found;
    for (std::size_t kind = 0; kind < modelKinds().size(); ++kind) {
        const auto folder = game / "models" / modelKinds()[kind].folder;
        for (const auto& name : modelNames(folder)) found.push_back({kind, name, folder / toPath(name + ".txt")});
    }
    return found;
}

bool livesInBlock(const ModelKind& kind) { return kind.folder == "block" || kind.folder == "tile"; }

bool fitInBlock(Model& model) {
    if (model.parts.empty()) return false;
    constexpr double spare = 0.001; // as when the game is read
    const Bounds bounds = boundsOf(model);
    const Vec3 size = bounds.size();
    if (std::max({size.x, size.y, size.z}) > 1 + 2 * spare) return false; // too large
    const auto shift = [&](double low, double high, double from, double to) {
        return low < from - spare ? from - low : high > to + spare ? to - high : 0.0;
    };
    const Vec3 by{shift(bounds.low.x, bounds.high.x, -0.5, 0.5), shift(bounds.low.y, bounds.high.y, 0, 1), shift(bounds.low.z, bounds.high.z, -0.5, 0.5)};
    if (by == Vec3{}) return false;
    for (auto& part : model.parts) part.position = geometry::plus(part.position, by);
    return true;
}

namespace {

// Changes model = before into model = after, and keeps everything else as it was written.
std::size_t followModel(const std::filesystem::path& file, const std::string& before, const std::string& after) {
    const std::string text = readTextFile(file, toText(file.filename()));
    const auto clean = [](const std::string& piece) {
        const auto first = piece.find_first_not_of(" \t\r");
        return first == std::string::npos ? std::string() : piece.substr(first, piece.find_last_not_of(" \t\r") - first + 1);
    };
    std::string result;
    std::size_t count = 0;
    for (std::size_t start = 0; start < text.size();) {
        const std::size_t end = std::min(text.find('\n', start), text.size() - 1) + 1;
        std::string line = text.substr(start, end - start);
        start = end;
        const auto equals = line.find('=');
        const std::string ending = line.ends_with("\r\n") ? "\r\n" : line.ends_with("\n") ? "\n" : "";
        const std::string body = line.substr(0, line.size() - ending.size());
        if (equals != std::string::npos && lowercase(clean(body.substr(0, equals))) == "model" && lowercase(clean(body.substr(equals + 1))) == lowercase(before)) {
            line = body.substr(0, equals) + "= " + after + ending;
            ++count;
        }
        result += line;
    }
    if (count == 0) return 0;
    auto unfinished = file;
    unfinished += ".saving";
    {
        std::ofstream stream(unfinished, std::ios::binary);
        stream << result;
        stream.flush();
        if (!stream) throw ProjectError("Could not save " + toText(file));
    }
    std::filesystem::rename(unfinished, file);
    return count;
}

} // namespace

MovedModel moveModel(const std::filesystem::path& game, const SavedModel& model, std::size_t kind, bool replace) {
    namespace fs = std::filesystem;
    const ModelKind &from = modelKinds().at(model.kind), &to = modelKinds().at(kind);
    MovedModel moved{.file = game / "models" / to.folder / toPath(model.name + ".txt")};
    if (model.kind == kind) return moved;
    const fs::path oldPicture = pictureOf(model.file), newPicture = pictureOf(moved.file);
    if (!replace && (fs::exists(moved.file) || fs::exists(newPicture))) {
        throw ProjectError("There is already something named '" + model.name + "' in the folder " + to.folder + ". Give one of them another name first");
    }
    Model loaded = loadModel(model.file, model.name + ".txt"); // a mistake in it comes up before anything moves
    moved.shifted = livesInBlock(to) && fitInBlock(loaded);
    fs::create_directories(moved.file.parent_path());
    if (moved.shifted) {
        saveModel(loaded, moved.file);
        fs::remove(oldPicture);
        fs::remove(model.file);
    } else {
        const bool picture = fs::exists(oldPicture);
        if (picture) fs::rename(oldPicture, newPicture);
        else fs::remove(newPicture); // of the one that is replaced
        try {
            fs::rename(model.file, moved.file);
        } catch (...) {
            std::error_code ignored;
            if (picture) fs::rename(newPicture, oldPicture, ignored);
            throw;
        }
    }
    std::vector<fs::path> files;
    for (fs::recursive_directory_iterator entry(game), end; entry != end; ++entry) {
        if (entry->is_directory() && lowercase(toText(entry->path().filename())) == "models") entry.disable_recursion_pending();
        else if (entry->is_regular_file() && lowercase(toText(entry->path().extension())) == ".txt") files.push_back(entry->path());
    }
    for (const auto& file : files) moved.followed += followModel(file, from.folder + "/" + model.name, to.folder + "/" + model.name);
    return moved;
}

std::vector<std::filesystem::path> gamesNear(std::filesystem::path folder) {
    std::vector<std::filesystem::path> found;
    for (int up = 0; up < 7 && found.empty() && !folder.empty(); ++up) {
        std::error_code problem;
        for (std::filesystem::directory_iterator entry(folder / "games", problem), end; !problem && entry != end; entry.increment(problem)) {
            std::error_code ignored;
            if (std::filesystem::exists(entry->path() / "game.txt", ignored)) found.push_back(entry->path());
        }
        if (folder == folder.parent_path()) break;
        folder = folder.parent_path();
    }
    std::sort(found.begin(), found.end());
    return found;
}

std::string nameProblem(const std::string& name) {
    if (name.empty()) return "Give the model a name first.";
    if (name.size() > 100) return "That name is too long.";
    if (name.find_first_of("\\/:*?\"<>|") != std::string::npos) {
        return "A name cannot use any of these: \\ / : * ? \" < > |";
    }
    if (std::any_of(name.begin(), name.end(), [](char letter) { return letter >= 0 && letter < 32; })) {
        return "That name has a letter that cannot be used.";
    }
    if (name.front() == ' ' || name.front() == '.' || name.back() == ' ' || name.back() == '.') {
        return "A name cannot start or end with a space or a dot.";
    }
    // Windows keeps these for itself.
    const std::string plain = lowercase(name.substr(0, name.find('.')));
    const bool numbered = plain.size() == 4 && (plain.starts_with("com") || plain.starts_with("lpt")) &&
                          plain.back() >= '0' && plain.back() <= '9';
    if (plain == "con" || plain == "prn" || plain == "aux" || plain == "nul" || numbered) {
        return "Windows does not allow that name.";
    }
    return {};
}

void ModelEditor::start(Model model) {
    history_ = {State{std::move(model), {}}};
    at_ = saved_ = 0;
    beforeDrag_.reset();
}

bool ModelEditor::isSelected(std::size_t part) const {
    return std::find(selection().begin(), selection().end(), part) != selection().end();
}

std::optional<std::size_t> ModelEditor::selected() const {
    return selection().empty() ? std::nullopt : std::optional(selection().back());
}

const ModelPart* ModelEditor::selectedPart() const {
    return selection().empty() ? nullptr : &model().parts.at(selection().back());
}

void ModelEditor::select(std::optional<std::size_t> part) { select(part ? Selection{*part} : Selection{}); }

void ModelEditor::select(Selection parts) {
    std::erase_if(parts, [&](std::size_t part) { return part >= model().parts.size(); });
    history_.at(at_).selection = std::move(parts);
}

void ModelEditor::toggle(std::size_t part) {
    Selection parts = selection();
    if (std::erase(parts, part) == 0) parts.push_back(part);
    select(std::move(parts));
}

void ModelEditor::remember(State state) {
    if (same(state.model, model())) {
        history_.at(at_).selection = state.selection;
        return;
    }
    constexpr auto never = std::numeric_limits<std::size_t>::max();
    if (saved_ != never && saved_ > at_) saved_ = never; // the saved version can no longer be reached
    history_.resize(at_ + 1);
    history_.push_back(std::move(state));
    ++at_;
    const auto skinBytes = [&] {
        std::set<const Image*> counted;
        std::size_t bytes = 0;
        for (const auto& old : history_) {
            for (const auto& part : old.model.parts) {
                const auto count = [&](const std::shared_ptr<const Image>& picture) {
                    if (picture && counted.insert(picture.get()).second) bytes += picture->pixels.size() + picture->glow.size() + picture->surface.size() * sizeof(Surface);
                };
                count(part.skin);
                count(part.gridSkin);
                for (const auto& layer : part.layers) count(layer.skin), count(layer.gridSkin);
            }
        }
        return bytes;
    };
    while (history_.size() > mostRemembered || (history_.size() > 2 && skinBytes() > mostSkinBytes)) {
        history_.erase(history_.begin());
        --at_;
        saved_ = saved_ == 0 || saved_ == never ? never : saved_ - 1;
    }
}

void ModelEditor::change(const ModelPart& part) {
    if (selection().empty()) return;
    State state = now();
    ModelPart& old = state.model.parts.at(state.selection.back());
    // What goes along with it has to know its new name.
    const std::string name = old.name;
    old = part;
    if (name != part.name) {
        for (auto& each : state.model.parts) {
            if (each.attachedTo == name) each.attachedTo = part.name;
            if (each.bendsWith == name) each.bendsWith = part.name;
        }
    }
    remember(std::move(state));
}

void ModelEditor::change(Model model) { remember({std::move(model), selection()}); }

void ModelEditor::add(const ShapeKind& shape) {
    State state = now();
    ModelPart part{.name = freeName(state.model, lowercase(shape.name)), .size = {0.25, 0.25, 0.25}, .mesh = shape.mesh};
    if (!state.model.parts.empty()) {
        // On top of everything, where it can be seen.
        const Bounds bounds = boundsOf(state.model);
        part.position = {snap(bounds.middle().x), bounds.high.y + part.size.y / 2, snap(bounds.middle().z)};
    } else {
        part.position.y = part.size.y / 2;
    }
    state.model.parts.push_back(part);
    state.selection = {state.model.parts.size() - 1};
    remember(std::move(state));
}

std::pair<Model, ModelEditor::Selection> ModelEditor::doubled() const {
    std::pair<Model, Selection> result{model(), {}};
    auto& parts = result.first.parts;
    for (const auto i : selection()) {
        ModelPart part = parts.at(i);
        part.name = freeName(result.first, part.name);
        parts.push_back(part);
        result.second.push_back(parts.size() - 1);
    }
    // Copies go along with each other, just as the originals do.
    for (std::size_t i = 0; i < selection().size(); ++i) {
        const std::string& name = model().parts.at(selection()[i]).name;
        for (const auto copy : result.second) {
            if (parts[copy].attachedTo == name) parts[copy].attachedTo = parts.at(result.second[i]).name;
            if (parts[copy].bendsWith == name) parts[copy].bendsWith = parts.at(result.second[i]).name;
        }
    }
    return result;
}

void ModelEditor::copy() {
    if (selection().empty()) return;
    auto [copied, chosen] = doubled();
    Model only;
    for (const auto i : chosen) only.parts.push_back(copied.parts.at(i));
    const double across = boundsOf(only).size().x;
    for (const auto i : chosen) copied.parts.at(i).position.x += across;
    remember({std::move(copied), std::move(chosen)});
}

void ModelEditor::mirror() {
    if (selection().empty()) return;
    State state{model(), {}};
    for (const auto i : selection()) {
        ModelPart part = model().parts.at(i);
        part.name = freeName(state.model, otherSide(part.name));
        part.position.x = -part.position.x;
        part.turn = {part.turn.x, -part.turn.y, -part.turn.z};
        if (part.mesh) {
            Mesh mesh = *part.mesh;
            for (auto& point : mesh.points) point.x = -point.x;
            for (auto& face : mesh.faces) std::reverse(face.begin(), face.end()); // or it would be inside out
            part.mesh = std::make_shared<const Mesh>(std::move(mesh));
        }
        carryPaint(model().parts.at(i), part, true);
        if (part.joint) part.joint->x = -part.joint->x;
        state.model.parts.push_back(part);
        state.selection.push_back(state.model.parts.size() - 1);
    }
    // They go along with what is on their own side, if there is such a part.
    for (const auto i : state.selection) {
        for (std::string* name : {&state.model.parts[i].attachedTo, &state.model.parts[i].bendsWith}) {
            const std::string other = otherSide(*name);
            if (std::any_of(state.model.parts.begin(), state.model.parts.end(), [&](const ModelPart& part) { return part.name == other; })) *name = other;
        }
    }
    remember(std::move(state));
}

void ModelEditor::remove() {
    if (selection().empty() || selection().size() >= model().parts.size()) return;
    State state;
    state.model.base = model().base;
    for (std::size_t i = 0; i < model().parts.size(); ++i) {
        if (isSelected(i)) continue;
        ModelPart part = model().parts[i];
        // Without the part it went along with, it goes along with the next one up.
        for (std::size_t steps = 0; steps < model().parts.size() && !part.attachedTo.empty(); ++steps) {
            const auto parent = std::find_if(model().parts.begin(), model().parts.end(), [&](const ModelPart& each) { return each.name == part.attachedTo; });
            if (parent == model().parts.end()) part.attachedTo.clear();
            else if (isSelected(static_cast<std::size_t>(parent - model().parts.begin()))) part.attachedTo = parent->attachedTo;
            else break;
        }
        state.model.parts.push_back(std::move(part));
    }
    // When the one that others bend with is gone, the first of them takes over.
    for (const auto gone : selection()) {
        const std::string& name = model().parts[gone].name;
        std::string next;
        for (auto& part : state.model.parts) {
            if (part.bendsWith != name) continue;
            part.bendsWith = next;
            if (next.empty()) next = part.name, part.wave = false;
        }
    }
    remember(std::move(state));
}

void ModelEditor::beginDrag() { beforeDrag_ = now(); }

void ModelEditor::drag(const ModelPart& part) {
    if (beforeDrag_ && !selection().empty()) history_.at(at_).model.parts.at(selection().back()) = part;
}

void ModelEditor::drag(Model model) {
    if (beforeDrag_) history_.at(at_).model = std::move(model);
}

void ModelEditor::drag(Model model, Selection selection) {
    if (beforeDrag_) history_.at(at_) = {std::move(model), std::move(selection)};
}

void ModelEditor::endDrag() {
    if (!beforeDrag_) return;
    State result = now();
    cancelDrag();
    remember(std::move(result));
}

void ModelEditor::cancelDrag() {
    if (!beforeDrag_) return;
    history_.at(at_) = std::move(*beforeDrag_);
    beforeDrag_.reset();
}

void ModelEditor::undo() {
    endDrag();
    if (canUndo()) --at_;
}

void ModelEditor::redo() {
    endDrag();
    if (canRedo()) ++at_;
}

double ModelEditor::snap(double value) const { return step > 0 ? std::round(value / step) * step : value; }

} // namespace accursed

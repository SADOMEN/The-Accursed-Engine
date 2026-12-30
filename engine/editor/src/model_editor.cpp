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

bool sameShape(const ModelPart& p, const ModelPart& q) {
    return p.position == q.position && p.size == q.size && p.turn == q.turn && p.color.red == q.color.red && p.color.green == q.color.green && p.color.blue == q.color.blue && p.transparency == q.transparency &&
           same(p.mesh, q.mesh) && p.smooth == q.smooth && p.symmetric == q.symmetric && p.joint == q.joint && p.substance == q.substance && p.glowStrength == q.glowStrength && p.glowReach == q.glowReach;
}

bool samePaint(const ModelPart& p, const ModelPart& q) {
    return same(p.skin, q.skin) && same(p.gridSkin, q.gridSkin) && same(p.layers, q.layers) && p.grids == q.grids;
}

bool same(const Model& a, const Model& b) {
    return a.base == b.base && std::equal(a.parts.begin(), a.parts.end(), b.parts.begin(), b.parts.end(), [](const ModelPart& p, const ModelPart& q) {
        return p.name == q.name && sameShape(p, q) && samePaint(p, q) && p.attachedTo == q.attachedTo && p.bendsWith == q.bendsWith && p.wave == q.wave && p.mirrorOf == q.mirrorOf;
    });
}

// A part as it is on the other side, left to right.
ModelPart otherWay(const ModelPart& given, bool paint) {
    ModelPart part = given;
    part.position.x = -part.position.x;
    part.turn = {part.turn.x, -part.turn.y, -part.turn.z};
    if (part.mesh) {
        Mesh mesh = *part.mesh;
        for (auto& point : mesh.points) point.x = -point.x;
        for (auto& face : mesh.faces) std::reverse(face.begin(), face.end()); // or it would be inside out
        part.mesh = std::make_shared<const Mesh>(std::move(mesh));
    }
    if (paint) carryPaint(given, part, true);
    if (part.joint) part.joint->x = -part.joint->x;
    if (part.substance.paint) {
        const SoftPaint& from = *part.substance.paint;
        auto to = std::make_shared<SoftPaint>();
        constexpr int all = SoftPaint::across;
        for (int z = 0; z < all; ++z) {
            for (int y = 0; y < all; ++y) {
                for (int x = 0; x < all; ++x) {
                    const auto here = SoftPaint::number(x, y, z), there = SoftPaint::number(all - 1 - x, y, z);
                    to->softness[there] = from.softness[here];
                    to->jiggle[there] = from.jiggle[here];
                }
            }
        }
        part.substance.paint = std::move(to);
    }
    return part;
}

const ModelPart* named(const Model& model, const std::string& name) {
    const auto found = std::find_if(model.parts.begin(), model.parts.end(), [&](const ModelPart& part) { return part.name == name; });
    return found == model.parts.end() ? nullptr : &*found;
}

// Parts that are mirror images of each other stay so, whichever of the two was changed. While dragging, paint
// waits until the end. Gives the names of the parts that followed.
std::set<std::string> followMirrors(const Model& before, Model& after, bool dragging) {
    std::set<std::string> followed;
    for (std::size_t i = 0; i < after.parts.size(); ++i) {
        const std::string of = after.parts[i].mirrorOf;
        if (of.empty()) continue;
        const auto* source = named(after, of);
        if (!source || of == after.parts[i].name) {
            after.parts[i].mirrorOf.clear();
            continue;
        }
        const auto j = static_cast<std::size_t>(source - after.parts.data());
        const auto changed = [&](const ModelPart& part) {
            const ModelPart* old = named(before, part.name);
            return !old || !sameShape(*old, part) || (!dragging && !samePaint(*old, part));
        };
        const ModelPart* linked = named(before, after.parts[i].name);
        const bool fromSource = changed(after.parts[j]) || !linked || linked->mirrorOf != of;
        if (!fromSource && !changed(after.parts[i])) continue;
        const ModelPart& from = after.parts[fromSource ? j : i];
        ModelPart& to = after.parts[fromSource ? i : j];
        ModelPart next = otherWay(from, !dragging);
        if (dragging) {
            // Its own paint fits as long as it has the same faces.
            const bool fits = to.mesh ? next.mesh && to.mesh->faces == next.mesh->faces : !next.mesh;
            next.skin = fits ? to.skin : nullptr;
            next.grids = fits ? to.grids : nullptr;
            next.gridSkin = fits ? to.gridSkin : nullptr;
            next.layers = fits ? to.layers : std::vector<PaintLayer>{};
        }
        next.name = to.name;
        next.attachedTo = to.attachedTo;
        next.bendsWith = to.bendsWith;
        next.wave = to.wave;
        next.mirrorOf = to.mirrorOf;
        followed.insert(next.name);
        to = std::move(next);
    }
    return followed;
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
    (void)followMirrors(model(), state.model, false);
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
        std::set<const Mesh*> shapes;
        std::size_t bytes = 0;
        for (const auto& old : history_) {
            for (const auto& part : old.model.parts) {
                const auto count = [&](const std::shared_ptr<const Image>& picture) {
                    if (picture && counted.insert(picture.get()).second) bytes += picture->pixels.size() + picture->glow.size() + picture->surface.size() * sizeof(Surface);
                };
                count(part.skin);
                count(part.gridSkin);
                if (part.mesh && shapes.insert(part.mesh.get()).second) bytes += part.mesh->points.size() * sizeof(Vec3) + part.mesh->faces.size() * 64;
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
            if (each.mirrorOf == name) each.mirrorOf = part.name;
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
    for (std::size_t i = 0; i < result.second.size(); ++i) {
        std::string& of = parts[result.second[i]].mirrorOf;
        const auto source = std::find_if(selection().begin(), selection().end(), [&](std::size_t each) { return model().parts.at(each).name == of; });
        of = source == selection().end() ? "" : parts[result.second[static_cast<std::size_t>(source - selection().begin())]].name;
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
        ModelPart part = otherWay(model().parts.at(i), true);
        part.name = freeName(state.model, otherSide(part.name));
        part.mirrorOf.clear();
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

void ModelEditor::join() {
    if (selection().size() < 2) return;
    const std::size_t active = selection().back();
    std::vector<ModelPart> pieces;
    std::set<std::string> gone;
    for (const auto i : selection()) {
        pieces.push_back(model().parts.at(i));
        if (i != active) gone.insert(pieces.back().name);
    }
    ModelPart whole = joined(pieces);
    // It goes along with the first part further up that is still there.
    for (std::size_t steps = 0; steps < model().parts.size() && (gone.contains(whole.attachedTo) || whole.attachedTo == whole.name); ++steps) {
        const auto parent = std::find_if(model().parts.begin(), model().parts.end(), [&](const ModelPart& part) { return part.name == whole.attachedTo; });
        whole.attachedTo = parent->attachedTo;
    }
    if (whole.attachedTo == whole.name || gone.contains(whole.attachedTo)) whole.attachedTo.clear();
    if (gone.contains(whole.bendsWith)) whole.bendsWith.clear(), whole.wave = false;
    State state;
    state.model.base = model().base;
    for (std::size_t i = 0; i < model().parts.size(); ++i) {
        if (i != active && isSelected(i)) continue;
        ModelPart part = i == active ? whole : model().parts[i];
        if (gone.contains(part.attachedTo)) part.attachedTo = whole.name;
        if (gone.contains(part.bendsWith)) part.bendsWith = whole.name;
        if (i == active) state.selection = {state.model.parts.size()};
        state.model.parts.push_back(std::move(part));
    }
    remember(std::move(state));
}

void ModelEditor::separate(const std::set<FaceId>& faces) {
    const ModelPart* part = selectedPart();
    if (!part) return;
    const Mesh mesh = meshOf(*part);
    std::set<FaceId> rest;
    for (FaceId f = 0; f < mesh.faces.size(); ++f) {
        if (!faces.contains(f)) rest.insert(f);
    }
    if (faces.empty() || rest.empty()) return;
    State state = now();
    ModelPart piece = withMesh(*part, removeFaces(mesh, rest).mesh, true);
    piece.name = freeName(state.model, part->name);
    piece.mirrorOf.clear();
    state.model.parts.at(state.selection.back()) = withMesh(*part, removeFaces(mesh, faces).mesh, true);
    state.model.parts.push_back(std::move(piece));
    state.selection = {state.model.parts.size() - 1};
    remember(std::move(state));
}

void ModelEditor::linkMirror(bool on) {
    if (selection().empty()) return;
    State state = now();
    const auto chosen = state.selection;
    for (const auto i : chosen) {
        const std::string name = state.model.parts.at(i).name;
        // Loose from any other part first.
        state.model.parts[i].mirrorOf.clear();
        for (auto& part : state.model.parts) {
            if (part.mirrorOf == name) part.mirrorOf.clear();
        }
        if (!on) continue;
        const std::string other = otherSide(name);
        const ModelPart* twin = other == name ? nullptr : named(state.model, other);
        const bool alsoChosen = twin && std::find(chosen.begin(), chosen.end(), static_cast<std::size_t>(twin - state.model.parts.data())) != chosen.end();
        if (alsoChosen && static_cast<std::size_t>(twin - state.model.parts.data()) < i) continue; // the first one of the two is the example
        if (twin) {
            state.model.parts.at(static_cast<std::size_t>(twin - state.model.parts.data())).mirrorOf = name;
            continue;
        }
        ModelPart part = otherWay(state.model.parts[i], true);
        part.name = freeName(state.model, other);
        part.mirrorOf = name;
        for (std::string* link : {&part.attachedTo, &part.bendsWith}) {
            if (named(state.model, otherSide(*link))) *link = otherSide(*link);
        }
        state.model.parts.push_back(std::move(part));
    }
    remember(std::move(state));
}

bool ModelEditor::mirrorLinked(std::size_t i) const {
    const ModelPart& part = model().parts.at(i);
    return !part.mirrorOf.empty() || std::any_of(model().parts.begin(), model().parts.end(), [&](const ModelPart& each) { return each.mirrorOf == part.name; });
}

void ModelEditor::beginDrag() {
    beforeDrag_ = now();
    followed_.clear();
}

void ModelEditor::follow() {
    Model& shown = history_.at(at_).model;
    unfollow(shown);
    followed_ = followMirrors(beforeDrag_->model, shown, true);
}

// What only followed goes back to how it was, so that it is clear which part was changed.
void ModelEditor::unfollow(Model& model) const {
    for (auto& part : model.parts) {
        const ModelPart* old = followed_.contains(part.name) ? named(beforeDrag_->model, part.name) : nullptr;
        if (old) part = *old;
    }
}

void ModelEditor::drag(const ModelPart& part) {
    if (!beforeDrag_ || selection().empty()) return;
    history_.at(at_).model.parts.at(selection().back()) = part;
    follow();
}

void ModelEditor::drag(Model model) {
    if (!beforeDrag_) return;
    history_.at(at_).model = std::move(model);
    follow();
}

void ModelEditor::drag(Model model, Selection selection) {
    if (!beforeDrag_) return;
    history_.at(at_) = {std::move(model), std::move(selection)};
    follow();
}

void ModelEditor::endDrag() {
    if (!beforeDrag_) return;
    State result = now();
    unfollow(result.model);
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

#include "accursed/editor/model_editor.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <system_error>
#include <utility>

namespace accursed {

namespace {

constexpr std::size_t mostRemembered = 500; // changes that can be undone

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

bool same(const Model& a, const Model& b) { return writeModel(a) == writeModel(b); }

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
    history_ = {State{std::move(model), std::nullopt}};
    at_ = saved_ = 0;
    beforeDrag_.reset();
}

const ModelPart* ModelEditor::selectedPart() const {
    return now().selected ? &now().model.parts.at(*now().selected) : nullptr;
}

void ModelEditor::select(std::optional<std::size_t> part) {
    if (part && *part >= model().parts.size()) part.reset();
    history_.at(at_).selected = part;
}

void ModelEditor::remember(State state) {
    if (same(state.model, model())) {
        history_.at(at_).selected = state.selected;
        return;
    }
    constexpr auto never = std::numeric_limits<std::size_t>::max();
    if (saved_ != never && saved_ > at_) saved_ = never; // the saved version can no longer be reached
    history_.resize(at_ + 1);
    history_.push_back(std::move(state));
    ++at_;
    if (history_.size() > mostRemembered) {
        history_.erase(history_.begin());
        --at_;
        saved_ = saved_ == 0 || saved_ == never ? never : saved_ - 1;
    }
}

void ModelEditor::change(const ModelPart& part) {
    if (!now().selected) return;
    State state = now();
    state.model.parts.at(*state.selected) = part;
    remember(std::move(state));
}

void ModelEditor::add() {
    State state = now();
    ModelPart part{.name = freeName(state.model, "part"), .size = {0.25, 0.25, 0.25}};
    if (!state.model.parts.empty()) {
        // On top of everything, where it can be seen.
        const Bounds bounds = boundsOf(state.model);
        part.position = {snap(bounds.middle().x), bounds.high.y + part.size.y / 2, snap(bounds.middle().z)};
    } else {
        part.position.y = part.size.y / 2;
    }
    state.model.parts.push_back(part);
    state.selected = state.model.parts.size() - 1;
    remember(std::move(state));
}

void ModelEditor::copy() {
    if (!now().selected) return;
    State state = now();
    ModelPart part = state.model.parts.at(*state.selected);
    part.name = freeName(state.model, part.name);
    part.position.x += part.size.x;
    state.model.parts.push_back(part);
    state.selected = state.model.parts.size() - 1;
    remember(std::move(state));
}

void ModelEditor::mirror() {
    if (!now().selected) return;
    State state = now();
    ModelPart part = state.model.parts.at(*state.selected);
    part.name = freeName(state.model, otherSide(part.name));
    part.position.x = -part.position.x;
    part.turn = {part.turn.x, -part.turn.y, -part.turn.z};
    state.model.parts.push_back(part);
    state.selected = state.model.parts.size() - 1;
    remember(std::move(state));
}

void ModelEditor::remove() {
    if (!now().selected || model().parts.size() < 2) return;
    State state = now();
    state.model.parts.erase(state.model.parts.begin() + static_cast<std::ptrdiff_t>(*state.selected));
    state.selected.reset();
    remember(std::move(state));
}

void ModelEditor::beginDrag() { beforeDrag_ = now(); }

void ModelEditor::drag(const ModelPart& part) {
    if (beforeDrag_ && now().selected) history_.at(at_).model.parts.at(*now().selected) = part;
}

void ModelEditor::endDrag() {
    if (!beforeDrag_) return;
    State result = now();
    history_.at(at_) = std::move(*beforeDrag_);
    beforeDrag_.reset();
    remember(std::move(result));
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

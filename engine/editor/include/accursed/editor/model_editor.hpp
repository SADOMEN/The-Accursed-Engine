// Made by AI
#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "accursed/editor/mesh_tools.hpp"
#include "accursed/project/model.hpp"

namespace accursed {

// One of the editor's modes. To add a mode, add a line to modelKinds() and a
// folder of base models with the same name.
struct ModelKind {
    std::string folder; // in both the game's models folder and the base-models folder
    std::string title;
};
[[nodiscard]] const std::vector<ModelKind>& modelKinds();

// The .txt files in a folder, without the ending, in order. Empty if there is no folder.
[[nodiscard]] std::vector<std::string> modelNames(const std::filesystem::path& folder);

// Every model a game has, in the order of modelKinds() and then by name.
struct SavedModel {
    std::size_t kind = 0; // a line of modelKinds()
    std::string name;
    std::filesystem::path file;
};
[[nodiscard]] std::vector<SavedModel> savedModels(const std::filesystem::path& game);

// The folders with a game.txt in the nearest folder called games, looking in
// this folder and then in the ones around it.
[[nodiscard]] std::vector<std::filesystem::path> gamesNear(std::filesystem::path folder);

// Empty when the name can be used for a file, or else what is wrong with it.
[[nodiscard]] std::string nameProblem(const std::string& name);

// The model being worked on, what is selected, and every change made so far.
// This knows nothing about windows, so it can be tested and reused.
class ModelEditor {
public:
    // Which parts are selected, by number. The last one is the active part:
    // the one whose details are shown and whose shape can be edited.
    using Selection = std::vector<std::size_t>;

    // Begins with a different model and forgets the old changes.
    void start(Model model);

    [[nodiscard]] const Model& model() const { return now().model; }
    [[nodiscard]] const Selection& selection() const { return now().selection; }
    [[nodiscard]] bool isSelected(std::size_t part) const;
    [[nodiscard]] std::optional<std::size_t> selected() const; // the active part
    [[nodiscard]] const ModelPart* selectedPart() const;
    void select(std::optional<std::size_t> part);
    void select(Selection parts);
    void toggle(std::size_t part); // adds it to the selection, or takes it out

    // Each of these can be undone. They do nothing when no part is selected.
    void change(const ModelPart& part); // replaces the active part
    void change(Model model);           // replaces everything
    void add(const ShapeKind& shape = shapeKinds().front());
    void copy();
    void mirror(); // adds the selected parts again on the other side, left to right
    void remove(); // one part always stays

    // The model with a second copy of each selected part, and those copies selected.
    [[nodiscard]] std::pair<Model, Selection> doubled() const;

    // For drags: shows a change without remembering each step of it.
    void beginDrag();
    void drag(const ModelPart& part);
    void drag(Model model);
    void drag(Model model, Selection selection);
    void endDrag();
    void cancelDrag(); // puts everything back

    void undo();
    void redo();
    [[nodiscard]] bool canUndo() const { return at_ > 0; }
    [[nodiscard]] bool canRedo() const { return at_ + 1 < history_.size(); }

    [[nodiscard]] bool changed() const { return at_ != saved_; }
    void markSaved() { saved_ = at_; }

    // Moves and sizes snap to steps of this many units. 0 is no snapping.
    double step = 1.0 / 16;
    [[nodiscard]] double snap(double value) const;

private:
    struct State {
        Model model;
        Selection selection;
    };
    [[nodiscard]] const State& now() const { return history_.at(at_); }
    void remember(State state);

    std::vector<State> history_{State{}};
    std::size_t at_ = 0;
    std::size_t saved_ = 0;
    std::optional<State> beforeDrag_;
};

} // namespace accursed

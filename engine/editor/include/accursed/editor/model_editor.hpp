#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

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

// Empty when the name can be used for a file, or else what is wrong with it.
[[nodiscard]] std::string nameProblem(const std::string& name);

// The model being worked on, what is selected, and every change made so far.
// This knows nothing about windows, so it can be tested and reused.
class ModelEditor {
public:
    // Begins with a different model and forgets the old changes.
    void start(Model model);

    [[nodiscard]] const Model& model() const { return now().model; }
    // Nothing when no part is selected.
    [[nodiscard]] std::optional<std::size_t> selected() const { return now().selected; }
    [[nodiscard]] const ModelPart* selectedPart() const;
    void select(std::optional<std::size_t> part);

    // Each of these can be undone. They do nothing when no part is selected.
    void change(const ModelPart& part); // replaces the selected part
    void add();
    void copy();
    void mirror(); // adds the selected part again on the other side, left to right
    void remove(); // the last part always stays

    // For drags: shows a change without remembering each step of it.
    void beginDrag();
    void drag(const ModelPart& part);
    void endDrag();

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
        std::optional<std::size_t> selected;
    };
    [[nodiscard]] const State& now() const { return history_.at(at_); }
    void remember(State state);

    std::vector<State> history_{State{}};
    std::size_t at_ = 0;
    std::size_t saved_ = 0;
    std::optional<State> beforeDrag_;
};

} // namespace accursed

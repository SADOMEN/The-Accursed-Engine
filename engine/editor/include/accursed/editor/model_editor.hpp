// Made by AI
#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <set>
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

// Blocks and tiles must stay inside one block. Moves the parts there when they stick out
// but would fit. True when it moved them.
bool fitInBlock(Model& model);
[[nodiscard]] bool livesInBlock(const ModelKind& kind); // whether that counts for this kind

// Gives a saved model another kind: its files go to the other folder, and every
// model = ... in the game that names it follows. Fails when there is already one with
// that name, unless it may be replaced.
struct MovedModel {
    std::filesystem::path file;
    std::size_t followed = 0; // lines of the game that were changed
    bool shifted = false;     // by fitInBlock
};
MovedModel moveModel(const std::filesystem::path& game, const SavedModel& model, std::size_t kind, bool replace = false);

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
    // Keeps the selected parts and those on the other side mirror images of each other from now on, whichever
    // of the two is changed. A part whose name has left or right in it uses the one with the other name.
    void linkMirror(bool on);
    [[nodiscard]] bool mirrorLinked(std::size_t part) const;
    void remove(); // one part always stays
    void join();   // makes one part of the selected ones, which keeps the name of the active part
    void separate(const std::set<FaceId>& faces); // makes a new part of some faces of the active part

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
    void follow(); // parts that are mirror images, during a drag
    void unfollow(Model& model) const;

    std::vector<State> history_{State{}};
    std::size_t at_ = 0;
    std::size_t saved_ = 0;
    std::optional<State> beforeDrag_;
    std::set<std::string> followed_;
};

} // namespace accursed

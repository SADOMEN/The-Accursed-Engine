// Made by AI
#pragma once

// The animation that is being made in the animate layer. Every change goes
// through here, so it can be undone.

#include <string>
#include <vector>

#include "accursed/animation/clip.hpp"

namespace accursed {

class ClipEditor {
public:
    void start(Clip clip);
    [[nodiscard]] const Clip& clip() const { return clip_; }

    // Turns a part at a time in seconds. That makes a key, or changes the one that is there.
    // The other times stay as they were: a part that never moved before starts at rest.
    void setPose(const std::string& joint, const JointPose& pose, double time);
    void setPoses(const Pose& pose, double time);
    void removeKeys(double time);
    void setLength(double seconds); // squeezes the keys when they would not fit
    void setRepeat(bool repeat);
    void setHappening(const Happening& happening); // a fall or a hit
    [[nodiscard]] std::vector<double> times() const; // of all keys, in order

    // Everything between these is one step to undo.
    void beginDrag();
    void endDrag();

    void undo();
    void redo();
    [[nodiscard]] bool canUndo() const { return !before_.empty(); }
    [[nodiscard]] bool canRedo() const { return !after_.empty(); }
    [[nodiscard]] bool changed() const { return changed_; } // since it was started or saved
    void rename(const std::string& name) { clip_.name = name; }
    void markSaved() { changed_ = false; }

private:
    void remember();
    void put(const std::string& joint, const JointPose& pose, double time);

    Clip clip_;
    std::vector<Clip> before_, after_;
    bool changed_ = false, dragging_ = false, remembered_ = false;
};

} // namespace accursed

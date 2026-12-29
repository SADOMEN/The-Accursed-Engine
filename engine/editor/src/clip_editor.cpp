// Made by AI
#include "accursed/editor/clip_editor.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double sameTime = 0.002; // seconds. Keys closer than this are one key
constexpr std::size_t mostUndo = 200;

bool same(double a, double b) { return std::abs(a - b) < sameTime; }

} // namespace

void ClipEditor::start(Clip clip) {
    clip_ = std::move(clip);
    before_.clear();
    after_.clear();
    changed_ = dragging_ = remembered_ = false;
}

void ClipEditor::remember() {
    changed_ = true;
    if (dragging_ && std::exchange(remembered_, true)) return;
    before_.push_back(clip_);
    if (before_.size() > mostUndo) before_.erase(before_.begin());
    after_.clear();
}

void ClipEditor::beginDrag() { dragging_ = true, remembered_ = false; }
void ClipEditor::endDrag() { dragging_ = remembered_ = false; }

void ClipEditor::undo() {
    if (before_.empty()) return;
    after_.push_back(std::exchange(clip_, before_.back()));
    before_.pop_back();
    changed_ = true;
}

void ClipEditor::redo() {
    if (after_.empty()) return;
    before_.push_back(std::exchange(clip_, after_.back()));
    after_.pop_back();
    changed_ = true;
}

void ClipEditor::put(const std::string& joint, const JointPose& pose, double time) {
    auto& keys = clip_.joints[joint];
    const auto place = [&](double at, const JointPose& to) {
        const auto found = std::find_if(keys.begin(), keys.end(), [&](const ClipKey& key) { return same(key.time, at); });
        if (found != keys.end()) found->pose = to;
        else keys.insert(std::upper_bound(keys.begin(), keys.end(), at, [](double t, const ClipKey& key) { return t < key.time; }), {at, to});
    };
    const bool first = same(time, 0), last = same(time, clip_.length);
    if (keys.empty() && !first && !(last && clip_.repeat)) place(0, {});
    place(first ? 0 : last ? clip_.length : time, pose);
    if (!clip_.repeat) return;
    // The start and the end of something that repeats are the same moment.
    if (last) place(0, pose);
    else if (first && keys.size() > 1 && same(keys.back().time, clip_.length)) place(clip_.length, pose);
    else if (!first && !same(keys.back().time, clip_.length)) place(clip_.length, JointPose(keys.front().pose));
}

void ClipEditor::setPose(const std::string& joint, const JointPose& pose, double time) {
    remember();
    put(joint, pose, std::clamp(time, 0.0, clip_.length));
}

void ClipEditor::setPoses(const Pose& pose, double time) {
    if (pose.empty()) return;
    remember();
    for (const auto& [joint, each] : pose) put(joint, each, std::clamp(time, 0.0, clip_.length));
}

void ClipEditor::removeKeys(double time) {
    const bool end = clip_.repeat && (same(time, 0) || same(time, clip_.length));
    const auto there = [&](const ClipKey& key) { return same(key.time, time) || (end && (same(key.time, 0) || same(key.time, clip_.length))); };
    if (std::none_of(clip_.joints.begin(), clip_.joints.end(), [&](const auto& each) { return std::any_of(each.second.begin(), each.second.end(), there); })) return;
    remember();
    for (auto& [joint, keys] : clip_.joints) std::erase_if(keys, there);
    std::erase_if(clip_.joints, [](const auto& each) { return each.second.empty(); });
}

void ClipEditor::setLength(double seconds) {
    if (!(seconds > 0) || seconds > 3600 || same(seconds, clip_.length)) return;
    remember();
    const double before = std::exchange(clip_.length, seconds);
    double latest = 0; // apart from the end of something that repeats, which goes along
    const auto ends = [&](const ClipKey& key) { return clip_.repeat && same(key.time, before); };
    for (const auto& [joint, keys] : clip_.joints) {
        for (const auto& key : keys) {
            if (!ends(key)) latest = std::max(latest, key.time);
        }
    }
    const bool fits = latest < seconds - sameTime || (!clip_.repeat && latest <= seconds);
    for (auto& [joint, keys] : clip_.joints) {
        for (auto& key : keys) key.time = ends(key) ? seconds : fits ? key.time : key.time * seconds / before;
    }
}

void ClipEditor::setRepeat(bool repeat) {
    if (repeat == clip_.repeat) return;
    remember();
    clip_.repeat = repeat;
}

void ClipEditor::setHappening(const Happening& happening) {
    if (happening == clip_.happening) return;
    remember();
    clip_.happening = happening;
}

std::vector<double> ClipEditor::times() const {
    std::vector<double> all;
    for (const auto& [joint, keys] : clip_.joints) {
        for (const auto& key : keys) all.push_back(key.time);
    }
    std::sort(all.begin(), all.end());
    all.erase(std::unique(all.begin(), all.end(), same), all.end());
    return all;
}

} // namespace accursed

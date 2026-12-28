// Made by AI
#include "accursed/project/joints.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "accursed/project/face_grids.hpp"
#include "accursed/world/geometry.hpp"

namespace accursed {

using namespace geometry;

namespace {

bool has(const std::string& name, const std::string& word) { return name.find(word) != std::string::npos; }

std::string with(const std::string& name, const std::string& from, const std::string& to) {
    const auto at = name.find(from);
    return at == std::string::npos ? name : name.substr(0, at) + to + name.substr(at + from.size());
}

Bounds boxOf(const ModelPart& part) { return boundsOf(Model{"", {part}}); }

Vec3 closestIn(const Bounds& box, const Vec3& to) {
    return {std::clamp(to.x, box.low.x, box.high.x), std::clamp(to.y, box.low.y, box.high.y), std::clamp(to.z, box.low.z, box.high.z)};
}

// The end of an arm, a leg, a wing or a tail that is attached: the top when it hangs down, and
// otherwise the end closest to the part it belongs to. A little inwards, so it turns like a shoulder.
Vec3 endOf(const Bounds& box, const Vec3& parent) {
    const Vec3 size = box.size();
    Vec3 at = box.middle();
    const int along = size.y >= std::max(size.x, size.z) ? 1 : size.x >= size.z ? 0 : 2;
    const double inwards = std::min({size.x, size.y, size.z}) / 2;
    const bool high = along == 1 || part(parent, along) > part(at, along);
    part(at, along) = high ? part(box.high, along) - inwards : part(box.low, along) + inwards;
    return at;
}

} // namespace

Vec3 jointOf(const ModelPart& part) { return part.joint ? plus(part.position, apply(rotation(part.turn), *part.joint)) : part.position; }
Vec3 asJoint(const ModelPart& part, const Vec3& place) { return undo(rotation(part.turn), minus(place, part.position)); }

int parentOf(const Model& model, std::size_t part) {
    const std::string& wanted = model.parts.at(part).attachedTo;
    if (wanted.empty()) return -1;
    for (std::size_t i = 0; i < model.parts.size(); ++i) {
        if (i != part && model.parts[i].name == wanted) return static_cast<int>(i);
    }
    return -1;
}

bool wouldLoop(const Model& model, std::size_t part, std::size_t parent) {
    int at = static_cast<int>(parent);
    for (std::size_t steps = 0; at >= 0 && steps <= model.parts.size(); ++steps) {
        if (static_cast<std::size_t>(at) == part) return true;
        at = parentOf(model, static_cast<std::size_t>(at));
    }
    return false;
}

Model withJoints(Model model) {
    auto& parts = model.parts;
    if (parts.empty()) return model;
    std::vector<std::string> names;
    std::vector<Bounds> boxes;
    for (const auto& part : parts) {
        names.push_back(lowercase(part.name));
        boxes.push_back(boxOf(part));
    }
    constexpr std::size_t none = std::numeric_limits<std::size_t>::max();
    const auto find = [&](const auto& fits) {
        for (std::size_t i = 0; i < names.size(); ++i) {
            if (fits(names[i])) return i;
        }
        return none;
    };
    const auto named = [&](const std::string& name) { return find([&](const std::string& each) { return each == name; }); };
    // What everything else belongs to: the body, or the largest part.
    std::size_t body = find([](const std::string& name) { return has(name, "torso"); });
    if (body == none) body = find([](const std::string& name) { return has(name, "body"); });
    if (body == none) {
        const auto room = [](const Bounds& box) { return box.size().x * box.size().y * box.size().z; };
        body = static_cast<std::size_t>(std::max_element(boxes.begin(), boxes.end(), [&](const auto& a, const auto& b) { return room(a) < room(b); }) - boxes.begin());
    }
    const auto isLimb = [](const std::string& name) { return has(name, "arm") || has(name, "leg") || has(name, "wing") || has(name, "tail"); };
    const auto isKnown = [&](std::size_t i) {
        const std::string& name = names[i];
        return i == body || isLimb(name) || has(name, "head") || has(name, "neck") || has(name, "hand") || has(name, "foot");
    };

    for (std::size_t i = 0; i < parts.size(); ++i) {
        ModelPart& part = parts[i];
        if (part.joint) continue; // chosen by hand
        const std::string& name = names[i];
        const Vec3 middle = boxes[i].middle();
        std::size_t parent = none;
        if (!part.attachedTo.empty()) {
            const int chosen = parentOf(model, i);
            parent = chosen < 0 ? none : static_cast<std::size_t>(chosen);
        } else if (i == body) {
            parent = none;
        } else if (isLimb(name) && has(name, "lower")) {
            parent = named(with(name, "lower", "upper"));
        } else if (has(name, "hand") || has(name, "foot")) {
            const std::string limb = has(name, "hand") ? "arm" : "leg", part_ = has(name, "hand") ? "hand" : "foot";
            parent = named(with(name, part_, "lower " + limb));
            if (parent == none) parent = named(with(name, part_, limb));
        } else if (!isKnown(i)) {
            // Such as a hat or an eye.
            double least = std::numeric_limits<double>::max();
            for (std::size_t k = 0; k < parts.size(); ++k) {
                if (k == i || !isKnown(k)) continue;
                const Vec3 apart = minus(middle, closestIn(boxes[k], middle));
                if (dot(apart, apart) < least) least = dot(apart, apart), parent = k;
            }
        }
        if (parent == none && i != body && part.attachedTo.empty()) parent = body;
        if (parent == i || (parent != none && wouldLoop(model, i, parent))) parent = none;

        Vec3 place{middle.x, boxes[i].low.y, middle.z};
        if (parent != none) {
            const Vec3 to = boxes[parent].middle();
            place = isLimb(name) && !has(name, "lower") ? endOf(boxes[i], to) : closestIn(boxes[i], to);
            part.attachedTo = parts[parent].name;
        }
        part.joint = asJoint(part, place);
    }
    return model;
}

Rig rigOf(const Model& given, Vec3 offset) {
    const Model model = withJoints(given);
    Rig rig;
    for (std::size_t i = 0; i < model.parts.size(); ++i) {
        const ModelPart& part = model.parts[i];
        int parent = parentOf(model, i);
        if (parent >= 0 && wouldLoop(model, i, static_cast<std::size_t>(parent))) parent = -1;
        rig.joints.push_back({part.name, parent, minus(jointOf(part), offset)});
        for (auto& look : looksOf(part, offset)) rig.pieces.push_back({static_cast<int>(i), std::move(look)});
        for (auto& light : lightsOf(Model{"", {part}}, offset)) rig.lights.push_back({static_cast<int>(i), light});
    }
    return rig;
}

} // namespace accursed
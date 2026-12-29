// Made by AI
#include "accursed/editor/chain_tools.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
#include <string>

#include "accursed/editor/grid_tools.hpp"
#include "accursed/editor/mesh_tools.hpp"
#include "accursed/project/joints.hpp"
#include "accursed/world/geometry.hpp"

namespace accursed {

using namespace geometry;

namespace {

constexpr double onPlane = 1e-7;

// What is left of a shape on one side of a plane across x, y or z, closed again where it was cut.
Mesh keepSide(const Mesh& mesh, int along, double at, bool above) {
    const auto side = [&](PointId id) {
        const double away = (geometry::part(mesh.points[id], along) - at) * (above ? 1 : -1);
        return std::abs(away) < onPlane ? 0.0 : away;
    };
    Mesh result;
    std::map<PointId, PointId> kept;
    std::map<Edge, PointId> cut;
    std::vector<bool> flat; // whether each new point is on the plane
    const auto keep = [&](PointId id) {
        const auto [found, isNew] = kept.try_emplace(id, static_cast<PointId>(result.points.size()));
        if (isNew) result.points.push_back(mesh.points[id]), flat.push_back(side(id) == 0);
        return found->second;
    };
    std::map<Edge, int> seen; // the edges on the plane, with their direction
    for (const auto& face : mesh.faces) {
        Mesh::Face now;
        bool inside = false;
        for (std::size_t i = 0; i < face.size(); ++i) {
            const PointId a = face[i], b = face[(i + 1) % face.size()];
            const double from = side(a), to = side(b);
            inside = inside || from > 0;
            if (from >= 0) now.push_back(keep(a));
            if (from * to < 0) {
                const auto [found, isNew] = cut.try_emplace(edgeOf(a, b), static_cast<PointId>(result.points.size()));
                if (isNew) {
                    Vec3 point = plus(mesh.points[a], times(minus(mesh.points[b], mesh.points[a]), from / (from - to)));
                    geometry::part(point, along) = at;
                    result.points.push_back(point);
                    flat.push_back(true);
                }
                now.push_back(found->second);
            }
        }
        if (!inside || now.size() < 3) continue;
        for (std::size_t i = 0; i < now.size(); ++i) {
            const PointId a = now[i], b = now[(i + 1) % now.size()];
            if (flat[a] && flat[b]) ++seen[{a, b}];
        }
        result.faces.push_back(std::move(now));
    }
    // Around each hole, the other way round.
    std::map<PointId, PointId> next;
    for (const auto& [edge, count] : seen) {
        if (!seen.contains({edge.second, edge.first})) next[edge.second] = edge.first;
    }
    while (!next.empty()) {
        Mesh::Face cap;
        for (auto step = next.begin(); step != next.end(); step = next.find(cap.back())) {
            if (cap.empty()) cap.push_back(step->first);
            cap.push_back(step->second);
            next.erase(step);
        }
        if (cap.size() < 4 || cap.front() != cap.back()) continue; // not a hole
        cap.pop_back();
        result.faces.push_back(std::move(cap));
    }
    // Points that no face uses would count for its size.
    Mesh clean;
    std::map<PointId, PointId> used;
    for (auto& face : result.faces) {
        for (auto& id : face) {
            const auto [found, isNew] = used.try_emplace(id, static_cast<PointId>(clean.points.size()));
            if (isNew) clean.points.push_back(result.points[id]);
            id = found->second;
        }
    }
    clean.faces = std::move(result.faces);
    return clean;
}

// From low to high along one of its own directions, which go from -0.5 to 0.5.
ModelPart slice(const ModelPart& part, int along, double low, double high) {
    if (part.mesh) {
        Mesh own{.points = part.mesh->points, .faces = part.mesh->faces};
        if (low > -0.5 + onPlane) own = keepSide(own, along, low, true);
        if (high < 0.5 - onPlane) own = keepSide(own, along, high, false);
        if (own.faces.empty()) throw std::runtime_error("This shape has a gap, so it cannot be split there. Try another number of joints.");
        ModelPart placed = part;
        placed.mesh = std::make_shared<const Mesh>(std::move(own));
        return withMesh(part, meshOf(placed), true);
    }
    ModelPart piece = part;
    Vec3 middle;
    geometry::part(middle, along) = (low + high) / 2 * geometry::part(part.size, along);
    piece.position = plus(part.position, apply(rotation(part.turn), middle));
    geometry::part(piece.size, along) *= high - low;
    carryPaint(part, piece);
    return piece;
}

} // namespace

Chain splitInChain(const Model& given, std::size_t number, int pieces) {
    if (pieces < 2) throw std::runtime_error("A chain needs at least 2 joints.");
    Model model = withJoints(given);
    // Its pieces are no mirror images of anything.
    const std::string own = model.parts.at(number).name;
    for (auto& part : model.parts) {
        if (part.name == own || part.mirrorOf == own) part.mirrorOf.clear();
    }
    const ModelPart whole = model.parts.at(number);
    const auto pieceName = [&](int i) { return i == 0 ? whole.name : whole.name + " joint " + std::to_string(i + 1); };
    for (int i = 1; i < pieces; ++i) {
        for (const auto& each : model.parts) {
            if (each.name == pieceName(i)) throw std::runtime_error("There is already a part named " + each.name + ". Give this part another name first.");
        }
    }
    int along = 1;
    for (const int d : {0, 2}) {
        if (part(whole.size, d) > part(whole.size, along) + 1e-9) along = d;
    }
    // The base is the end where its joint is, or else the one closest to what it is attached to.
    double base = part(*whole.joint, along);
    if (const int parent = parentOf(model, number); parent >= 0 && std::abs(base) < part(whole.size, along) / 100) {
        base = part(asJoint(whole, boundsOf(Model{"", {model.parts.at(static_cast<std::size_t>(parent))}}).middle()), along);
    }
    const bool up = base <= 0; // from low to high

    std::vector<ModelPart> made;
    for (int i = 0; i < pieces; ++i) {
        const double from = static_cast<double>(i) / pieces - 0.5, to = static_cast<double>(i + 1) / pieces - 0.5;
        ModelPart piece = slice(whole, along, up ? from : -to, up ? to : -from);
        piece.name = pieceName(i);
        Vec3 joint = jointOf(whole);
        if (i > 0) {
            Vec3 touching;
            part(touching, along) = (up ? from : -from) * part(whole.size, along);
            joint = plus(whole.position, apply(rotation(whole.turn), touching));
            piece.attachedTo = made.back().name;
            // Each piece bends by itself, apart from a tail, which flows.
            if (whole.bendsWith.empty() && whole.name.find("tail") != std::string::npos) piece.bendsWith = whole.name, piece.wave = true;
        }
        piece.joint = asJoint(piece, joint);
        made.push_back(std::move(piece));
    }
    // What was attached to the whole part belongs to the piece it is closest to.
    for (std::size_t i = 0; i < model.parts.size(); ++i) {
        ModelPart& other = model.parts[i];
        if (i == number || other.attachedTo != whole.name) continue;
        const double at = part(asJoint(whole, jointOf(other)), along) / part(whole.size, along) * (up ? 1 : -1) + 0.5;
        other.attachedTo = made[static_cast<std::size_t>(std::clamp(static_cast<int>(std::floor(at * pieces)), 0, pieces - 1))].name;
    }
    Chain chain{std::move(model), {}};
    auto& parts = chain.model.parts;
    parts[number] = made.front();
    parts.insert(parts.begin() + static_cast<std::ptrdiff_t>(number) + 1, made.begin() + 1, made.end());
    for (std::size_t i = 0; i < made.size(); ++i) chain.parts.push_back(number + i);
    return chain;
}

Chain joinInChain(const Model& given, const std::vector<std::size_t>& parts) {
    if (parts.size() < 2) throw std::runtime_error("Choose at least 2 parts, starting with the one at the base.");
    Chain chain{withJoints(given), parts};
    auto& all = chain.model.parts;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        for (std::size_t k = 0; k < all.size(); ++k) {
            if (k != parts[i] && all[k].name == all.at(parts[i]).name) throw std::runtime_error("Two parts are named " + all[k].name + ". Give one of them another name first.");
        }
        if (i > 0) all.at(parts[i]).attachedTo = all.at(parts[i - 1]).name;
    }
    ModelPart& first = all.at(parts.front());
    if (const int parent = parentOf(chain.model, parts.front()); parent >= 0 && wouldLoop(chain.model, parts.front(), static_cast<std::size_t>(parent))) first.attachedTo.clear();
    // Where each one is closest to the one before.
    for (std::size_t i = 1; i < parts.size(); ++i) {
        ModelPart& part = all[parts[i]];
        part.joint = nearestInside(part, all[parts[i - 1]].position);
    }
    return chain;
}

} // namespace accursed

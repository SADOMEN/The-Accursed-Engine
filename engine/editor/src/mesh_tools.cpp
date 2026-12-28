// Made by AI
#include "accursed/editor/mesh_tools.hpp"

#include "accursed/editor/grid_tools.hpp"
#include "accursed/editor/skin_tools.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>

namespace accursed {

namespace {

using namespace geometry;

constexpr double thinnest = 1.0 / 1024; // the size given to a direction in which a shape is flat

PointId addPoint(Mesh& mesh, const Vec3& point) {
    mesh.points.push_back(point);
    return static_cast<PointId>(mesh.points.size() - 1);
}

Vec3 between(const Vec3& a, const Vec3& b, double amount) { return plus(a, times(minus(b, a), amount)); }

Vec3 middleOf(const Mesh& mesh, const Mesh::Face& face) {
    Vec3 sum;
    for (const auto id : face) sum = plus(sum, mesh.points.at(id));
    return times(sum, 1.0 / static_cast<double>(face.size()));
}

// Only for shapes that bulge outwards everywhere.
std::shared_ptr<const Mesh> facingOut(Mesh mesh) {
    Vec3 inside;
    for (const auto& point : mesh.points) inside = plus(inside, times(point, 1.0 / static_cast<double>(mesh.points.size())));
    for (auto& face : mesh.faces) {
        if (dot(faceNormal(mesh, face), minus(middleOf(mesh, face), inside)) < 0) std::reverse(face.begin(), face.end());
    }
    return std::make_shared<const Mesh>(std::move(mesh));
}

// Rings of points from bottom to top, joined by faces. A ring with no width is one point.
std::shared_ptr<const Mesh> makeRound(const std::vector<std::pair<double, double>>& rings, PointId around) {
    Mesh mesh;
    std::vector<Mesh::Face> levels;
    for (const auto& [width, height] : rings) {
        Mesh::Face level;
        for (PointId i = 0; i < around; ++i) {
            if (width == 0 && i > 0) {
                level.push_back(level.front());
                continue;
            }
            const double angle = 2 * std::numbers::pi * i / around;
            level.push_back(addPoint(mesh, {std::cos(angle) * width / 2, height, std::sin(angle) * width / 2}));
        }
        levels.push_back(level);
    }
    for (std::size_t r = 0; r + 1 < levels.size(); ++r) {
        for (PointId i = 0; i < around; ++i) {
            const PointId next = (i + 1) % around;
            Mesh::Face face;
            for (const auto id : {levels[r][i], levels[r][next], levels[r + 1][next], levels[r + 1][i]}) {
                if (std::find(face.begin(), face.end(), id) == face.end()) face.push_back(id);
            }
            mesh.faces.push_back(face);
        }
    }
    if (rings.front().first > 0) mesh.faces.push_back(levels.front());
    if (rings.back().first > 0) mesh.faces.push_back(levels.back());
    return facingOut(std::move(mesh));
}

std::shared_ptr<const Mesh> makeBall() {
    std::vector<std::pair<double, double>> rings;
    constexpr int levels = 8;
    for (int i = 0; i <= levels; ++i) {
        const double angle = std::numbers::pi * i / levels;
        rings.emplace_back(i == 0 || i == levels ? 0 : std::sin(angle), -std::cos(angle) / 2);
    }
    return makeRound(rings, 12);
}

std::map<Edge, std::vector<FaceId>> facesBesideEdges(const Mesh& mesh) {
    std::map<Edge, std::vector<FaceId>> result;
    for (FaceId f = 0; f < mesh.faces.size(); ++f) {
        const auto& face = mesh.faces[f];
        for (std::size_t i = 0; i < face.size(); ++i) result[edgeOf(face[i], face[(i + 1) % face.size()])].push_back(f);
    }
    return result;
}

bool runsAlong(const Mesh::Face& face, PointId from, PointId to) {
    for (std::size_t i = 0; i < face.size(); ++i) {
        if (face[i] == from && face[(i + 1) % face.size()] == to) return true;
    }
    return false;
}

// Points added along an edge, listed from its first end to its second.
using Added = std::map<Edge, std::vector<PointId>>;

// The same face with the points that were added along its edges, so no gaps appear.
Mesh::Face withAdded(const Mesh::Face& face, const Added& added) {
    Mesh::Face result;
    for (std::size_t i = 0; i < face.size(); ++i) {
        const PointId a = face[i], b = face[(i + 1) % face.size()];
        result.push_back(a);
        const auto found = added.find(edgeOf(a, b));
        if (found == added.end()) continue;
        if (a < b) result.insert(result.end(), found->second.begin(), found->second.end());
        else result.insert(result.end(), found->second.rbegin(), found->second.rend());
    }
    return result;
}

// Drops points no face uses, and renumbers the rest.
void tidy(Changed& changed) {
    Mesh& mesh = changed.mesh;
    constexpr auto unused = std::numeric_limits<PointId>::max();
    std::vector<PointId> renamed(mesh.points.size(), unused);
    std::vector<Vec3> points;
    for (auto& face : mesh.faces) {
        for (auto& id : face) {
            if (renamed.at(id) == unused) {
                renamed[id] = static_cast<PointId>(points.size());
                points.push_back(mesh.points[id]);
            }
            id = renamed[id];
        }
    }
    mesh.points = std::move(points);
    std::set<Edge> edges;
    for (const auto& [a, b] : changed.edges) {
        if (renamed.at(a) != unused && renamed.at(b) != unused) edges.insert(edgeOf(renamed[a], renamed[b]));
    }
    changed.edges = std::move(edges);
}

} // namespace

const std::vector<ShapeKind>& shapeKinds() {
    static const std::vector<ShapeKind> kinds{
        {"Box", nullptr},
        {"Cylinder", makeRound({{1, -0.5}, {1, 0.5}}, 12)},
        {"Cone", makeRound({{1, -0.5}, {0, 0.5}}, 12)},
        {"Ball", makeBall()},
        {"Wedge", facingOut({{{-0.5, -0.5, -0.5}, {0.5, -0.5, -0.5}, {-0.5, -0.5, 0.5}, {0.5, -0.5, 0.5}, {-0.5, 0.5, 0.5}, {0.5, 0.5, 0.5}},
                             {{0, 1, 3, 2}, {2, 3, 5, 4}, {0, 1, 5, 4}, {0, 2, 4}, {1, 3, 5}}})}};
    return kinds;
}

Mesh meshOf(const ModelPart& part) {
    Mesh mesh = part.mesh ? *part.mesh : boxMesh();
    const Rotation turned = rotation(part.turn);
    for (auto& point : mesh.points) {
        point = plus(part.position, apply(turned, {point.x * part.size.x, point.y * part.size.y, point.z * part.size.z}));
    }
    return mesh;
}

ModelPart withMesh(ModelPart part, const Mesh& mesh, bool finished) {
    const ModelPart before = part;
    const Rotation turned = rotation(part.turn);
    Mesh own = mesh;
    Vec3 low, high;
    for (std::size_t i = 0; i < own.points.size(); ++i) {
        own.points[i] = undo(turned, minus(own.points[i], part.position));
        for (int d = 0; d < 3; ++d) {
            const double at = geometry::part(own.points[i], d);
            geometry::part(low, d) = i == 0 ? at : std::min(geometry::part(low, d), at);
            geometry::part(high, d) = i == 0 ? at : std::max(geometry::part(high, d), at);
        }
    }
    const Vec3 middle = between(low, high, 0.5);
    for (int d = 0; d < 3; ++d) {
        geometry::part(part.size, d) = std::max(geometry::part(high, d) - geometry::part(low, d), thinnest);
    }
    for (auto& point : own.points) {
        point = minus(point, middle);
        for (int d = 0; d < 3; ++d) geometry::part(point, d) /= geometry::part(part.size, d);
    }
    part.position = plus(part.position, apply(turned, middle));
    part.mesh = std::make_shared<const Mesh>(std::move(own));
    if ((before.skin || before.grids) && !(before.mesh && before.mesh->faces == mesh.faces)) {
        static ModelPart lastFrom, lastResult;
        static std::vector<Mesh::Face> lastFaces;
        if (finished || lastFrom.skin != before.skin || lastFrom.gridSkin != before.gridSkin || lastFrom.grids != before.grids || lastFaces != mesh.faces) {
            ModelPart target = part;
            if (!before.mesh && mesh.faces == boxMesh().faces) {
                // Only points moved, so what was painted on them moves with them.
                target = before;
                target.mesh = std::make_shared<const Mesh>(boxMesh());
            }
            // The sides of a cuboid turn into grids, which keeps them sharp.
            target.skin = before.mesh ? carriedOver(before, target) : nullptr;
            carryGrids(before, target);
            lastResult = target;
            lastFrom = before;
            lastFaces = mesh.faces;
        }
        part.skin = lastResult.skin;
        part.grids = lastResult.grids;
        part.gridSkin = lastResult.gridSkin;
    }
    return part;
}

std::set<Edge> edgesOf(const Mesh& mesh) {
    std::set<Edge> edges;
    for (const auto& face : mesh.faces) {
        for (std::size_t i = 0; i < face.size(); ++i) edges.insert(edgeOf(face[i], face[(i + 1) % face.size()]));
    }
    return edges;
}

Changed extrudeFaces(const Mesh& mesh, const std::set<FaceId>& faces) {
    Changed result{mesh, faces, {}};
    std::map<PointId, PointId> moved;
    std::set<std::pair<PointId, PointId>> around; // each side of a chosen face, in its own direction
    for (const auto f : faces) {
        const auto& face = mesh.faces.at(f);
        for (std::size_t i = 0; i < face.size(); ++i) {
            around.insert({face[i], face[(i + 1) % face.size()]});
            if (!moved.contains(face[i])) moved[face[i]] = addPoint(result.mesh, mesh.points.at(face[i]));
        }
    }
    // With all of a closed shape chosen there is nothing to pull out of, so it only moves.
    if (std::all_of(around.begin(), around.end(), [&](const auto& side) { return around.contains({side.second, side.first}); })) {
        return {mesh, faces, {}};
    }
    const auto beside = facesBesideEdges(mesh);
    bool loose = true; // nothing else is attached, as with a flat sheet
    for (const auto& [a, b] : around) {
        if (around.contains({b, a})) continue; // inside the chosen area
        if (beside.at(edgeOf(a, b)).size() > 1) loose = false;
        result.mesh.faces.push_back({a, b, moved[b], moved[a]});
    }
    for (const auto f : faces) {
        if (loose) result.mesh.faces.emplace_back(mesh.faces[f].rbegin(), mesh.faces[f].rend()); // close the back
        for (auto& id : result.mesh.faces[f]) id = moved[id];
    }
    tidy(result);
    return result;
}

Changed extrudeEdges(const Mesh& mesh, const std::set<Edge>& edges) {
    Changed result{mesh, {}, {}};
    std::map<PointId, PointId> moved;
    const auto beside = facesBesideEdges(mesh);
    for (auto [a, b] : edges) {
        for (const auto id : {a, b}) {
            if (!moved.contains(id)) moved[id] = addPoint(result.mesh, mesh.points.at(id));
        }
        // Neighbours run along a shared edge in opposite directions.
        if (runsAlong(mesh.faces.at(beside.at({a, b}).front()), a, b)) std::swap(a, b);
        result.mesh.faces.push_back({a, b, moved[b], moved[a]});
        result.edges.insert(edgeOf(moved[a], moved[b]));
    }
    tidy(result);
    return result;
}

Changed insetFaces(const Mesh& mesh, const std::set<FaceId>& faces, double amount) {
    Changed result{mesh, faces, {}};
    for (const auto f : faces) {
        const Mesh::Face face = mesh.faces.at(f);
        const Vec3 normal = faceNormal(mesh, face), middle = middleOf(mesh, face);
        const std::size_t count = face.size();
        // The way in from each side.
        std::vector<Vec3> inward;
        double room = std::numeric_limits<double>::max();
        for (std::size_t i = 0; i < count; ++i) {
            const Vec3 along = minus(mesh.points.at(face[(i + 1) % count]), mesh.points.at(face[i]));
            const double length = std::sqrt(dot(along, along));
            inward.push_back(length > 0 ? times(cross(normal, along), 1 / length) : Vec3{});
            if (length > 0) room = std::min(room, dot(minus(middle, mesh.points.at(face[i])), inward.back()));
        }
        const double used = std::clamp(amount, 0.0, std::max(room, 0.0) * 0.99);
        Mesh::Face inner;
        for (std::size_t i = 0; i < count; ++i) {
            const Vec3 &before = inward[(i + count - 1) % count], &after = inward[i];
            const Vec3 both = times(plus(before, after), used / std::max(1 + dot(before, after), 0.1));
            inner.push_back(addPoint(result.mesh, plus(mesh.points.at(face[i]), both)));
        }
        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t next = (i + 1) % count;
            result.mesh.faces.push_back({face[i], face[next], inner[next], inner[i]});
        }
        result.mesh.faces[f] = inner;
    }
    tidy(result);
    return result;
}

Changed loopCut(const Mesh& mesh, Edge edge, int cuts) {
    const auto beside = facesBesideEdges(mesh);
    if (!beside.contains(edge) || cuts < 1) return {mesh, {}, {}};

    // Walk from edge to opposite edge, both ways around. Every edge is kept
    // in the direction that matches the first one.
    using Directed = std::pair<PointId, PointId>;
    struct Strip {
        Directed one, two;
    };
    std::map<Edge, Directed> ring{{edge, edge}};
    std::map<FaceId, Strip> strips;
    for (const auto first : beside.at(edge)) {
        FaceId f = first;
        Directed at = edge;
        while (!strips.contains(f) && mesh.faces.at(f).size() == 4) {
            const auto& face = mesh.faces[f];
            std::size_t k = 0;
            while (edgeOf(face[k], face[(k + 1) % 4]) != edgeOf(at.first, at.second)) ++k;
            const bool same = face[k] == at.first;
            const PointId afterEnd = face[(k + 2) % 4], beforeStart = face[(k + 3) % 4];
            const Directed across = same ? Directed{beforeStart, afterEnd} : Directed{afterEnd, beforeStart};
            const Edge next = edgeOf(across.first, across.second);
            strips[f] = {at, across};
            if (!ring.emplace(next, across).second) break; // all the way around
            const auto& sides = beside.at(next);
            if (sides.size() != 2) break;
            f = sides[0] == f ? sides[1] : sides[0];
            at = across;
        }
    }

    Changed result{mesh, {}, {}};
    std::map<Edge, std::vector<PointId>> inOrder; // from the start of the directed edge to its end
    Added added;
    for (const auto& [key, way] : ring) {
        auto& points = inOrder[key];
        for (int i = 1; i <= cuts; ++i) {
            points.push_back(addPoint(result.mesh, between(mesh.points.at(way.first), mesh.points.at(way.second),
                                                           static_cast<double>(i) / (cuts + 1))));
        }
        added[key] = points;
        if (way.first > way.second) std::reverse(added[key].begin(), added[key].end());
    }
    std::vector<Mesh::Face> faces;
    for (FaceId f = 0; f < mesh.faces.size(); ++f) {
        const auto strip = strips.find(f);
        if (strip == strips.end()) {
            faces.push_back(withAdded(mesh.faces[f], added));
            continue;
        }
        const auto line = [&](const Directed& way) {
            Mesh::Face points{way.first};
            const auto& middle = inOrder.at(edgeOf(way.first, way.second));
            // The last edge of a twisted loop may run the other way.
            if (ring.at(edgeOf(way.first, way.second)) == way) points.insert(points.end(), middle.begin(), middle.end());
            else points.insert(points.end(), middle.rbegin(), middle.rend());
            points.push_back(way.second);
            return points;
        };
        const auto one = line(strip->second.one), two = line(strip->second.two);
        const bool forward = runsAlong(mesh.faces[f], strip->second.one.first, strip->second.one.second);
        for (std::size_t i = 0; i + 1 < one.size(); ++i) {
            Mesh::Face face{one[i], one[i + 1], two[i + 1], two[i]};
            if (!forward) std::reverse(face.begin(), face.end());
            faces.push_back(face);
            if (i > 0) result.edges.insert(edgeOf(one[i], two[i]));
        }
    }
    result.mesh.faces = std::move(faces);
    tidy(result);
    return result;
}

Changed subdivide(const Mesh& mesh, const std::set<FaceId>& chosen) {
    Changed result{mesh, {}, {}};
    Added added;
    for (const auto f : chosen) {
        const auto& face = mesh.faces.at(f);
        for (std::size_t i = 0; i < face.size(); ++i) {
            const PointId a = face[i], b = face[(i + 1) % face.size()];
            auto& points = added[edgeOf(a, b)];
            if (points.empty()) points.push_back(addPoint(result.mesh, between(mesh.points.at(a), mesh.points.at(b), 0.5)));
        }
    }
    std::vector<Mesh::Face> faces;
    for (FaceId f = 0; f < mesh.faces.size(); ++f) {
        const auto& face = mesh.faces[f];
        if (!chosen.contains(f)) {
            faces.push_back(withAdded(face, added));
            continue;
        }
        const PointId middle = addPoint(result.mesh, middleOf(mesh, face));
        for (std::size_t i = 0; i < face.size(); ++i) {
            const PointId before = face[(i + face.size() - 1) % face.size()], after = face[(i + 1) % face.size()];
            result.faces.insert(static_cast<FaceId>(faces.size()));
            faces.push_back({added.at(edgeOf(before, face[i])).front(), face[i], added.at(edgeOf(face[i], after)).front(), middle});
        }
    }
    result.mesh.faces = std::move(faces);
    tidy(result);
    return result;
}

Changed removeFaces(const Mesh& mesh, const std::set<FaceId>& chosen) {
    Changed result{mesh, {}, {}};
    result.mesh.faces.clear();
    for (FaceId f = 0; f < mesh.faces.size(); ++f) {
        if (!chosen.contains(f)) result.mesh.faces.push_back(mesh.faces[f]);
    }
    tidy(result);
    return result;
}

} // namespace accursed

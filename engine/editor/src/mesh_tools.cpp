// Made by AI
#include "accursed/editor/mesh_tools.hpp"

#include "accursed/editor/grid_tools.hpp"
#include "accursed/editor/skin_tools.hpp"

#include <algorithm>
#include <array>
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
    if (part.joint) part.joint = minus(*part.joint, middle); // it stays where it was
    part.mesh = std::make_shared<const Mesh>(std::move(own));
    if ((before.skin || before.grids) && !(before.mesh && before.mesh->faces == mesh.faces)) {
        static ModelPart lastFrom, lastResult;
        static std::vector<Mesh::Face> lastFaces;
        if (finished || lastFrom.skin != before.skin || lastFrom.gridSkin != before.gridSkin || lastFrom.grids != before.grids || lastFrom.layers.size() != before.layers.size() || lastFaces != mesh.faces) {
            ModelPart target = part;
            if (!before.mesh && mesh.faces == boxMesh().faces) {
                // Only points moved, so what was painted on them moves with them.
                target = before;
                target.mesh = std::make_shared<const Mesh>(boxMesh());
            }
            carryPaint(before, target);
            lastResult = target;
            lastFrom = before;
            lastFaces = mesh.faces;
        }
        part.skin = lastResult.skin;
        part.grids = lastResult.grids;
        part.gridSkin = lastResult.gridSkin;
        part.layers = lastResult.layers;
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

// ---- Cutting off edges ----

Changed bevelEdges(const Mesh& mesh, const std::set<Edge>& chosen, double amount, int steps) {
    steps = std::max(steps, 1);
    // Which face runs from one point to another. Where more than two faces meet at an edge there is no way around it.
    using Way = std::pair<PointId, PointId>;
    std::map<Way, FaceId> runs;
    std::set<Edge> crowded;
    for (FaceId f = 0; f < mesh.faces.size(); ++f) {
        const auto& face = mesh.faces[f];
        for (std::size_t i = 0; i < face.size(); ++i) {
            const Way way{face[i], face[(i + 1) % face.size()]};
            if (!runs.emplace(way, f).second) crowded.insert(edgeOf(way.first, way.second));
        }
    }
    std::set<PointId> tangled;
    for (const auto& [a, b] : crowded) tangled.insert({a, b});
    std::set<Edge> edges;
    for (const auto& [a, b] : chosen) {
        if (runs.contains({a, b}) && runs.contains({b, a}) && !tangled.contains(a) && !tangled.contains(b)) edges.insert({a, b});
    }
    if (edges.empty()) return {mesh, {}, {}};

    // A new point is an old one that moves some way for each meter that is cut off.
    struct Moving {
        PointId from;
        Vec3 by;
    };
    std::vector<Moving> moving;
    const auto add = [&](PointId from, const Vec3& by) {
        moving.push_back({from, by});
        return static_cast<PointId>(mesh.points.size() + moving.size() - 1);
    };
    const auto way = [&](PointId from, PointId to) {
        const Vec3 along = minus(mesh.points.at(to), mesh.points.at(from));
        const double length = std::sqrt(dot(along, along));
        return length > 0 ? times(along, 1 / length) : Vec3{};
    };
    std::vector<Vec3> normals;
    for (const auto& face : mesh.faces) normals.push_back(faceNormal(mesh, face));

    // Where the edges that stay are cut off, close to a point.
    std::map<Way, Vec3> slides;
    const auto corner = [&](const Mesh::Face& face, std::size_t i) {
        const std::size_t count = face.size();
        return std::array<PointId, 3>{face[(i + count - 1) % count], face[i], face[(i + 1) % count]};
    };
    for (const auto& face : mesh.faces) {
        for (std::size_t i = 0; i < face.size(); ++i) {
            const auto [before, at, after] = corner(face, i);
            const bool one = edges.contains(edgeOf(before, at)), two = edges.contains(edgeOf(at, after));
            if (one == two) continue;
            const PointId stays = one ? after : before;
            const Vec3 along = way(at, stays), turned = cross(along, way(at, one ? before : after));
            const Vec3 by = times(along, 1 / std::max(std::sqrt(dot(turned, turned)), 0.2));
            Vec3& slide = slides[{at, stays}];
            if (dot(by, by) > dot(slide, slide)) slide = by;
        }
    }
    std::map<Way, PointId> slid;
    for (const auto& [where, by] : slides) slid[where] = add(where.first, by);

    // What each corner of each face turns into, in the order of the face.
    std::map<std::pair<FaceId, PointId>, std::vector<PointId>> corners;
    for (FaceId f = 0; f < mesh.faces.size(); ++f) {
        const auto& face = mesh.faces[f];
        for (std::size_t i = 0; i < face.size(); ++i) {
            const auto [before, at, after] = corner(face, i);
            auto& points = corners[{f, at}];
            if (edges.contains(edgeOf(before, at)) && edges.contains(edgeOf(at, after))) {
                const Vec3 one = cross(normals[f], way(before, at)), two = cross(normals[f], way(at, after));
                points = {add(at, times(plus(one, two), 1 / std::max(1 + dot(one, two), 0.1)))};
                continue;
            }
            const auto first = slid.find({at, before}), last = slid.find({at, after});
            if (first != slid.end()) points.push_back(first->second);
            if ((first == slid.end() || last == slid.end()) && !edges.contains(edgeOf(before, at)) && !edges.contains(edgeOf(at, after))) points.push_back(at);
            if (last != slid.end()) points.push_back(last->second);
        }
    }

    // Not so far that sides would turn around.
    double used = std::max(amount, 0.0);
    const auto byOf = [&](PointId id) { return id < mesh.points.size() ? Vec3{} : moving[id - mesh.points.size()].by; };
    for (FaceId f = 0; f < mesh.faces.size(); ++f) {
        const auto& face = mesh.faces[f];
        for (std::size_t i = 0; i < face.size(); ++i) {
            const PointId a = face[i], b = face[(i + 1) % face.size()];
            const Vec3 between_ = minus(mesh.points.at(b), mesh.points.at(a));
            const double length = std::sqrt(dot(between_, between_));
            const double closer = dot(minus(byOf(corners.at({f, a}).back()), byOf(corners.at({f, b}).front())), way(a, b));
            if (closer > 1e-9) used = std::min(used, length / closer * 0.98);
        }
    }
    Changed result{mesh, {}, {}};
    for (const auto& [from, by] : moving) addPoint(result.mesh, plus(mesh.points.at(from), times(by, used)));

    // The points of a round edge, from one side to the other, around one end of it.
    std::map<Way, std::vector<PointId>> arcs;
    const auto arc = [&](PointId from, PointId to, const Vec3& tip) {
        if (const auto known = arcs.find({from, to}); known != arcs.end()) return known->second;
        std::vector<PointId> points;
        for (int s = 1; s < steps; ++s) {
            const double angle = std::numbers::pi / 2 * s / steps;
            const Vec3 one = minus(result.mesh.points.at(from), tip), two = minus(result.mesh.points.at(to), tip);
            points.push_back(addPoint(result.mesh, plus(tip, plus(times(one, 1 - std::sin(angle)), times(two, 1 - std::cos(angle))))));
        }
        arcs[{from, to}] = points;
        arcs[{to, from}] = {points.rbegin(), points.rend()};
        return points;
    };

    std::vector<Mesh::Face> holes; // what closes the corners between the old faces
    std::map<std::pair<FaceId, PointId>, std::vector<PointId>> rounded; // where a round edge ends in the side of a face

    // Go around each point, from face to face. It leaves a hole where three or more new points came.
    std::map<std::pair<PointId, Edge>, std::vector<PointId>> ends; // of each round edge, from its first face
    std::set<PointId> touched;
    for (const auto& [a, b] : edges) touched.insert({a, b});
    std::map<PointId, std::vector<FaceId>> around;
    for (FaceId f = 0; f < mesh.faces.size(); ++f) {
        for (const auto id : mesh.faces[f]) {
            if (touched.contains(id)) around[id].push_back(f);
        }
    }
    const auto besideIn = [&](FaceId f, PointId at) {
        const auto& face = mesh.faces[f];
        return corner(face, static_cast<std::size_t>(std::find(face.begin(), face.end(), at) - face.begin()));
    };
    for (const auto& [at, all] : around) {
        std::set<FaceId> left(all.begin(), all.end());
        while (!left.empty()) {
            // Begin where the surface ends, if it does.
            FaceId start = *left.begin();
            for (std::size_t i = 0; i < all.size(); ++i) {
                const auto back = runs.find({besideIn(start, at)[2], at});
                if (back == runs.end() || back->second == *left.begin()) break;
                start = back->second;
            }
            std::vector<FaceId> fan;
            for (FaceId f = start; left.erase(f) > 0;) {
                fan.push_back(f);
                const auto next = runs.find({at, besideIn(f, at)[0]});
                if (next == runs.end()) break;
                f = next->second;
            }
            std::vector<PointId> ring; // the corners of the hole, without the points of round edges
            for (const auto f : fan) {
                const auto& points = corners.at({f, at});
                for (auto p = points.rbegin(); p != points.rend(); ++p) {
                    if (ring.empty() || ring.back() != *p) ring.push_back(*p);
                }
            }
            if (ring.size() > 1 && ring.front() == ring.back()) ring.pop_back();
            Mesh::Face hole;
            for (const auto f : fan) {
                const auto& points = corners.at({f, at});
                for (auto p = points.rbegin(); p != points.rend(); ++p) {
                    if (hole.empty() || hole.back() != *p) hole.push_back(*p);
                }
                const PointId before = besideIn(f, at)[0];
                const Edge edge = edgeOf(before, at);
                if (!edges.contains(edge)) continue;
                const PointId from = points.front(), to = corners.at({runs.at({at, before}), at}).back();
                Vec3 tip = mesh.points.at(at);
                if (ring.size() > 2) {
                    // Bent around the edge itself, level with its two sides.
                    const Vec3 along = way(at, before);
                    const Vec3 both = times(plus(minus(result.mesh.points.at(from), tip), minus(result.mesh.points.at(to), tip)), 0.5);
                    tip = plus(tip, times(along, dot(both, along)));
                }
                const auto points_ = arc(from, to, tip);
                ends[{at, edge}] = points_;
                hole.insert(hole.end(), points_.begin(), points_.end());
            }
            if (hole.size() > 1 && hole.front() == hole.back()) hole.pop_back();
            if (ring.size() < 3) {
                for (const auto f : fan) {
                    const auto& points = corners.at({f, at});
                    if (points.size() == 2) rounded[{f, at}] = arc(points.front(), points.back(), mesh.points.at(at));
                }
                continue;
            }
            if (steps == 1) {
                holes.push_back(hole);
                continue;
            }
            // A round corner bulges a little, so it gets a point in the middle.
            const Vec3 tip = mesh.points.at(at);
            Vec3 sum;
            for (const auto p : hole) sum = plus(sum, times(minus(result.mesh.points.at(p), tip), 1.0 / static_cast<double>(hole.size())));
            const PointId middle = addPoint(result.mesh, plus(tip, times(sum, 0.72)));
            if (steps > 2) {
                // Rounder still, with a ring halfway.
                Mesh::Face inner;
                for (const auto p : hole) {
                    const Vec3 halfway = between(result.mesh.points.at(p), result.mesh.points.at(middle), 0.5);
                    inner.push_back(addPoint(result.mesh, between(halfway, tip, 0.11)));
                }
                for (std::size_t i = 0; i < hole.size(); ++i) {
                    const std::size_t next = (i + 1) % hole.size();
                    holes.push_back({hole[i], hole[next], inner[next], inner[i]});
                }
                hole = std::move(inner);
            }
            for (std::size_t i = 0; i < hole.size(); ++i) holes.push_back({hole[i], hole[(i + 1) % hole.size()], middle});
        }
    }

    std::vector<Mesh::Face> faces;
    for (FaceId f = 0; f < mesh.faces.size(); ++f) {
        Mesh::Face face;
        for (const auto id : mesh.faces[f]) {
            const auto& points = corners.at({f, id});
            face.push_back(points.front());
            if (const auto found = rounded.find({f, id}); found != rounded.end()) face.insert(face.end(), found->second.begin(), found->second.end());
            face.insert(face.end(), points.begin() + 1, points.end());
        }
        faces.push_back(std::move(face));
    }

    faces.insert(faces.end(), holes.begin(), holes.end());

    // The new sides, where the edges were.
    for (const auto& edge : edges) {
        const auto [a, b] = edge;
        const FaceId f = runs.at({a, b}), g = runs.at({b, a});
        // At a the way around goes from g to f, and at b from f to g.
        const auto line = [&](PointId first, const std::vector<PointId>& middle, PointId last) {
            std::vector<PointId> points{first};
            points.insert(points.end(), middle.begin(), middle.end());
            points.push_back(last);
            return points;
        };
        auto one = line(corners.at({g, a}).front(), ends.at({a, edge}), corners.at({f, a}).back());
        const auto two = line(corners.at({f, b}).front(), ends.at({b, edge}), corners.at({g, b}).back());
        std::reverse(one.begin(), one.end()); // now both go from f to g
        for (std::size_t i = 0; i + 1 < one.size(); ++i) {
            result.faces.insert(static_cast<FaceId>(faces.size()));
            faces.push_back({two[i], one[i], one[i + 1], two[i + 1]});
        }
    }
    result.mesh.faces = std::move(faces);
    tidy(result);
    return result;
}

// ---- The knife ----

Changed cutFaces(const Mesh& mesh, const std::set<FaceId>& chosen, const Vec3& point, const Vec3& normal) {
    std::vector<int> side; // of each point: in front, behind, or 0 on the cut
    for (const auto& p : mesh.points) {
        const double away = dot(minus(p, point), normal);
        side.push_back(std::abs(away) < 1e-7 ? 0 : away > 0 ? 1 : -1);
    }
    Changed result{mesh, {}, {}};
    Added added;
    std::map<FaceId, std::vector<PointId>> crossings;
    for (const auto f : chosen) {
        const auto& face = mesh.faces.at(f);
        auto& points = crossings[f];
        for (std::size_t i = 0; i < face.size(); ++i) {
            const PointId before = face[(i + face.size() - 1) % face.size()], a = face[i], b = face[(i + 1) % face.size()];
            if (side.at(a) == 0 && side.at(before) * side.at(b) < 0) points.push_back(a);
            if (side.at(a) * side.at(b) >= 0) continue;
            auto& on = added[edgeOf(a, b)];
            if (on.empty()) {
                const auto [first, last] = edgeOf(a, b);
                const double one = dot(minus(mesh.points[first], point), normal), two = dot(minus(mesh.points[last], point), normal);
                on.push_back(addPoint(result.mesh, between(mesh.points[first], mesh.points[last], one / (one - two))));
            }
            points.push_back(on.front());
        }
        // A corner that is bent inwards can make several cuts through one face.
        const Vec3 along = cross(faceNormal(mesh, face), normal);
        std::sort(points.begin(), points.end(), [&](PointId a, PointId b) { return dot(result.mesh.points[a], along) < dot(result.mesh.points[b], along); });
        if (points.size() % 2 != 0) points.clear();
    }
    std::vector<Mesh::Face> faces;
    for (FaceId f = 0; f < mesh.faces.size(); ++f) {
        std::vector<Mesh::Face> pieces{withAdded(mesh.faces[f], added)};
        if (const auto cuts = crossings.find(f); cuts != crossings.end()) {
            for (std::size_t c = 0; c + 1 < cuts->second.size(); c += 2) {
                const PointId a = cuts->second[c], b = cuts->second[c + 1];
                for (std::size_t p = 0; p < pieces.size(); ++p) {
                    Mesh::Face& piece = pieces[p];
                    const auto first = std::find(piece.begin(), piece.end(), a);
                    if (first == piece.end() || std::find(piece.begin(), piece.end(), b) == piece.end()) continue;
                    std::rotate(piece.begin(), first, piece.end());
                    const auto last = std::find(piece.begin(), piece.end(), b);
                    if (last - piece.begin() < 2 || piece.end() - last < 2) break; // already an edge
                    Mesh::Face other(last, piece.end());
                    other.push_back(a);
                    piece.erase(last + 1, piece.end());
                    pieces.push_back(std::move(other));
                    result.edges.insert(edgeOf(a, b));
                    break;
                }
            }
        }
        faces.insert(faces.end(), pieces.begin(), pieces.end());
    }
    result.mesh.faces = std::move(faces);
    tidy(result);
    return result;
}

// ---- Two sides alike ----

Mesh symmetric(const Mesh& given, const Vec3& point, const Vec3& normal, bool keepFront) {
    std::set<FaceId> all;
    for (FaceId f = 0; f < given.faces.size(); ++f) all.insert(f);
    Changed result = cutFaces(given, all, point, normal);
    Mesh& mesh = result.mesh;
    std::vector<double> away; // from the surface, more than 0 on the side that is kept
    for (auto& p : mesh.points) {
        double distance = dot(minus(p, point), normal);
        if (std::abs(distance) < 1e-6) p = minus(p, times(normal, distance)), distance = 0;
        away.push_back(keepFront ? distance : -distance);
    }
    std::vector<Mesh::Face> kept;
    for (const auto& face : mesh.faces) {
        double sum = 0;
        for (const auto id : face) sum += away.at(id);
        if (sum > 1e-9) kept.push_back(face);
    }
    if (kept.empty()) return given; // all of it is on the other side
    std::vector<PointId> across(mesh.points.size());
    for (PointId p = 0; p < across.size(); ++p) {
        const Vec3 at = mesh.points[p];
        across[p] = away[p] == 0 ? p : addPoint(mesh, minus(at, times(normal, 2 * dot(minus(at, point), normal))));
    }
    mesh.faces = kept;
    for (const auto& face : kept) {
        Mesh::Face other;
        for (auto id = face.rbegin(); id != face.rend(); ++id) other.push_back(across[*id]);
        mesh.faces.push_back(std::move(other));
    }
    result.edges.clear();
    tidy(result);
    return mesh;
}

// ---- Merging points ----

namespace {

// Gives points another number, and drops what has no area left because of it.
Changed renumbered(Mesh mesh, const std::vector<PointId>& names) {
    std::vector<Mesh::Face> faces;
    for (const auto& old : mesh.faces) {
        std::vector<Mesh::Face> waiting(1);
        for (const auto id : old) waiting.front().push_back(names.at(id));
        while (!waiting.empty()) {
            Mesh::Face face = std::move(waiting.back());
            waiting.pop_back();
            // A face that touches itself falls apart into two.
            bool whole = true;
            for (std::size_t i = 0; whole && i < face.size(); ++i) {
                for (std::size_t k = i + 1; whole && k < face.size(); ++k) {
                    if (face[i] != face[k]) continue;
                    Mesh::Face rest(face.begin(), face.begin() + static_cast<std::ptrdiff_t>(i));
                    rest.insert(rest.end(), face.begin() + static_cast<std::ptrdiff_t>(k), face.end());
                    waiting.emplace_back(face.begin() + static_cast<std::ptrdiff_t>(i), face.begin() + static_cast<std::ptrdiff_t>(k));
                    waiting.push_back(std::move(rest));
                    whole = false;
                }
            }
            if (whole && face.size() > 2) faces.push_back(std::move(face));
        }
    }
    // Two faces against each other, back to back, are nothing.
    const auto inOrder = [](Mesh::Face face) {
        std::rotate(face.begin(), std::min_element(face.begin(), face.end()), face.end());
        return face;
    };
    std::multimap<Mesh::Face, std::size_t> seen;
    std::set<std::size_t> gone;
    for (std::size_t f = 0; f < faces.size(); ++f) {
        const auto back = seen.find(inOrder({faces[f].rbegin(), faces[f].rend()}));
        if (back == seen.end()) {
            seen.emplace(inOrder(faces[f]), f);
            continue;
        }
        gone.insert({f, back->second});
        seen.erase(back);
    }
    Changed result{std::move(mesh), {}, {}};
    result.mesh.faces.clear();
    for (std::size_t f = 0; f < faces.size(); ++f) {
        if (!gone.contains(f)) result.mesh.faces.push_back(std::move(faces[f]));
    }
    tidy(result);
    return result;
}

} // namespace

Changed mergePoints(const Mesh& mesh, const std::set<PointId>& points) {
    if (points.size() < 2) return {mesh, {}, {}};
    Mesh changed = mesh;
    Vec3 middle;
    for (const auto p : points) middle = plus(middle, times(mesh.points.at(p), 1.0 / static_cast<double>(points.size())));
    changed.points.at(*points.begin()) = middle;
    std::vector<PointId> names(mesh.points.size());
    for (PointId p = 0; p < names.size(); ++p) names[p] = points.contains(p) ? *points.begin() : p;
    return renumbered(std::move(changed), names);
}

Changed mergeClose(const Mesh& mesh, const std::set<PointId>& points, double reach) {
    std::vector<PointId> names(mesh.points.size());
    std::vector<PointId> kept;
    for (PointId p = 0; p < names.size(); ++p) {
        names[p] = p;
        if (!points.contains(p)) continue;
        const auto near_ = std::find_if(kept.begin(), kept.end(), [&](PointId other) {
            const Vec3 apart = minus(mesh.points[other], mesh.points[p]);
            return dot(apart, apart) <= reach * reach;
        });
        if (near_ == kept.end()) kept.push_back(p);
        else names[p] = *near_;
    }
    return renumbered(mesh, names);
}

} // namespace accursed

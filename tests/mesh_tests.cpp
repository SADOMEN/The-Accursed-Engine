// Made by AI
#include <stdexcept>
#include <string>

#include "accursed/editor/model_editor.hpp"
#include "accursed/world/geometry.hpp"
#include "check.hpp"
#include "mesh_checks.hpp"

using namespace accursed;

namespace {

FaceId facing(const Mesh& mesh, Vec3 way) {
    for (FaceId f = 0; f < mesh.faces.size(); ++f) {
        if (geometry::dot(faceNormal(mesh, mesh.faces[f]), way) > 0.999) return f;
    }
    throw std::runtime_error("no face that way");
}
} // namespace

int main() {
    test("every shape is closed, the right way out, and fits its box", [] {
        for (const auto& kind : shapeKinds()) {
            const Mesh& mesh = kind.mesh ? *kind.mesh : boxMesh();
            CHECK(closed(mesh) && volume(mesh) > 0.2);
            const Bounds bounds = boundsOf({"", {{.name = "a", .mesh = kind.mesh}}});
            CHECK(close(bounds.low, {-0.5, -0.5, -0.5}) && close(bounds.high, {0.5, 0.5, 0.5}));
        }
    });

    test("shape tools leave no holes", [] {
        for (const auto& kind : shapeKinds()) {
            const Mesh mesh = meshOf({.name = "a", .position = {1, 2, 3}, .size = {1, 2, 3}, .turn = {10, 20, 30}, .mesh = kind.mesh});
            CHECK(closed(mesh));
            for (FaceId f = 0; f < mesh.faces.size(); ++f) {
                Changed pulled = extrudeFaces(mesh, {f});
                CHECK(closed(pulled.mesh) && close(volume(pulled.mesh), volume(mesh)));
                const Vec3 out = faceNormal(pulled.mesh, pulled.mesh.faces.at(f));
                for (const auto p : pulled.mesh.faces.at(f)) pulled.mesh.points.at(p) = geometry::plus(pulled.mesh.points[p], out);
                CHECK(volume(pulled.mesh) > volume(mesh) + 0.01);
                const Changed smaller = insetFaces(mesh, {f}, 0.01);
                CHECK(closed(smaller.mesh) && close(volume(smaller.mesh), volume(mesh)));
                const Changed pieces = subdivide(mesh, {f});
                CHECK(closed(pieces.mesh) && close(volume(pieces.mesh), volume(mesh)));
                CHECK(pieces.faces.size() == mesh.faces[f].size());
            }
            for (const auto& edge : edgesOf(mesh)) {
                for (const int cuts : {1, 3}) {
                    const Changed cut = loopCut(mesh, edge, cuts);
                    CHECK(closed(cut.mesh) && close(volume(cut.mesh), volume(mesh)));
                }
            }
        }
        const Changed cut = loopCut(boxMesh(), *edgesOf(boxMesh()).begin(), 2);
        CHECK(cut.mesh.faces.size() == 14 && cut.mesh.points.size() == 16 && cut.edges.size() == 8);
        // Two faces side by side come out as one piece.
        const Mesh& box = boxMesh();
        const Changed both = extrudeFaces(box, {facing(box, {0, 1, 0}), facing(box, {1, 0, 0})});
        CHECK(closed(both.mesh) && both.mesh.faces.size() == 12);
        // A flat sheet becomes a closed box, and a whole closed shape stays as it is.
        const Mesh sheet{{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}}, {{0, 1, 2, 3}}};
        Changed thick = extrudeFaces(sheet, {0});
        for (const auto p : thick.mesh.faces.at(0)) thick.mesh.points.at(p).z += 1;
        CHECK(closed(thick.mesh) && close(volume(thick.mesh), 1));
        CHECK(extrudeFaces(box, {0, 1, 2, 3, 4, 5}).mesh.faces == box.faces);
        CHECK(insetFaces(box, {0}, 100).mesh.points.size() == 12 && closed(insetFaces(box, {0}, 100).mesh));
        CHECK(!closed(removeFaces(box, {0}).mesh) && removeFaces(box, {0}).mesh.faces.size() == 5);
    });

    test("a changed shape survives saving, mirroring and worlds where z is height", [] {
        ModelPart part{.name = "left horn", .position = {-1, 2, 0}, .size = {1, 2, 0.5}, .turn = {0, 0, 30}};
        const Mesh pulled = [&] {
            Mesh mesh = extrudeFaces(meshOf(part), {0}).mesh;
            for (const auto p : mesh.faces[0]) mesh.points[p].x += 0.7;
            return mesh;
        }();
        part = withMesh(part, pulled);
        const Mesh again = meshOf(part);
        for (std::size_t i = 0; i < pulled.points.size(); ++i) CHECK(close(again.points.at(i), pulled.points[i]));

        const Model saved = parseModel(writeModel({"", {part}}), "a");
        CHECK(saved.parts.at(0).mesh && saved.parts[0].mesh->faces == part.mesh->faces);
        const Mesh opened = meshOf(saved.parts[0]);
        for (std::size_t i = 0; i < pulled.points.size(); ++i) CHECK(close(opened.points.at(i), pulled.points[i]));

        ModelEditor editor;
        editor.start({"", {part}});
        editor.select(0);
        editor.mirror();
        CHECK(editor.selectedPart()->name == "right horn");
        const Mesh other = meshOf(*editor.selectedPart());
        CHECK(closed(other) && close(volume(other), volume(pulled)));
        for (std::size_t i = 0; i < pulled.points.size(); ++i) CHECK(close(other.points[i], {-pulled.points[i].x, pulled.points[i].y, pulled.points[i].z}));

        const LookPart up = swapUp(LookPart{part.position, part.turn, part.size, part.color, part.mesh});
        const Mesh swapped = meshOf({.name = "a", .position = up.position, .size = up.size, .turn = up.turn, .mesh = up.mesh});
        CHECK(closed(swapped) && close(volume(swapped), volume(pulled)));
        for (std::size_t i = 0; i < pulled.points.size(); ++i) CHECK(close(swapped.points[i], geometry::swapUp(pulled.points[i])));

        const std::string start = "[part a]\npoints = 0, 0, 0; 1, 0, 0; 0, 1, 0\n";
        CHECK_FAILS((void)parseModel(start, "a.txt"), "a.txt, line 2: A shape needs both");
        CHECK_FAILS((void)parseModel(start + "faces = 0, 1, 3\n", "a.txt"), "line 3: A face uses point 3");
        CHECK_FAILS((void)parseModel(start + "faces = 0, 1\n", "a.txt"), "three or more points");
        CHECK_FAILS((void)parseModel(start + "faces = 0, 1,, 2\n", "a.txt"), "should be numbers");
        CHECK_FAILS((void)parseModel(start + "faces = \n", "a.txt"), "a.txt");
    });

    return failures == 0 ? 0 : 1;
}

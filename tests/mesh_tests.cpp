// Made by AI
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string>

#include "accursed/editor/model_editor.hpp"
#include "accursed/project/face_grids.hpp"
#include "accursed/project/importers.hpp"
#include "accursed/project/joints.hpp"
#include "accursed/rendering/image_file.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/editor/sculpt_tools.hpp"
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

    test("edges are cut off without holes", [] {
        for (const auto& kind : shapeKinds()) {
            const Mesh mesh = meshOf({.name = "a", .position = {1, 2, 3}, .size = {1, 2, 3}, .turn = {10, 20, 30}, .mesh = kind.mesh});
            const auto all = edgesOf(mesh);
            const auto check = [&](const std::set<Edge>& edges, double amount, int steps) {
                const Changed cut = bevelEdges(mesh, edges, amount, steps);
                CHECK(closed(cut.mesh));
                CHECK(volume(cut.mesh) < volume(mesh) - 1e-9 && volume(cut.mesh) > 0);
                CHECK(cut.faces.size() == edges.size() * static_cast<std::size_t>(steps));
            };
            for (const int steps : {1, 2, 5}) {
                check(all, 0.02, steps);
                check(all, 100, steps);
                for (const auto& edge : all) check({edge}, 0.02, steps);
                for (FaceId f = 0; f < mesh.faces.size(); ++f) {
                    std::set<Edge> around;
                    const auto& face = mesh.faces[f];
                    for (std::size_t i = 0; i < face.size(); ++i) around.insert(edgeOf(face[i], face[(i + 1) % face.size()]));
                    check(around, 0.02, steps);
                    around.erase(around.begin());
                    check(around, 0.02, steps);
                }
            }
        }
        // One edge of a box of 1 meter loses a triangle, or what is outside a quarter of a circle.
        const Edge edge = *edgesOf(boxMesh()).begin();
        CHECK(close(volume(bevelEdges(boxMesh(), {edge}, 0.2).mesh), 1 - 0.02));
        CHECK(std::abs(volume(bevelEdges(boxMesh(), {edge}, 0.2, 32).mesh) - (1 - 0.04 * (1 - 3.14159265 / 4))) < 1e-4);
        // All of them: like a box with round edges.
        const double round = volume(bevelEdges(boxMesh(), edgesOf(boxMesh()), 0.2, 8).mesh);
        const double exact = 0.6 * 0.6 * 0.6 + 6 * 0.36 * 0.2 + 12 * 0.6 * 3.14159265 * 0.04 / 4 + 4.0 / 3 * 3.14159265 * 0.008;
        CHECK(std::abs(round - exact) < 0.004);
        // Next to a hole, and a flat sheet, which has nothing to cut off.
        const Mesh open = removeFaces(boxMesh(), {0}).mesh;
        for (const auto& each : edgesOf(open)) {
            std::map<std::pair<PointId, PointId>, int> uses;
            for (const auto& face : bevelEdges(open, {each}, 0.1, 3).mesh.faces) {
                for (std::size_t i = 0; i < face.size(); ++i) ++uses[{face[i], face[(i + 1) % face.size()]}];
            }
            CHECK(std::all_of(uses.begin(), uses.end(), [](const auto& use) { return use.second == 1; }));
        }
        const Mesh sheet{{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}}, {{0, 1, 2, 3}}};
        CHECK(bevelEdges(sheet, edgesOf(sheet), 0.1).mesh.faces == sheet.faces);
    });

    test("the knife cuts faces in two", [] {
        for (const auto& kind : shapeKinds()) {
            const Mesh mesh = meshOf({.name = "a", .position = {1, 2, 3}, .size = {1, 2, 3}, .turn = {10, 20, 30}, .mesh = kind.mesh});
            std::set<FaceId> all;
            for (FaceId f = 0; f < mesh.faces.size(); ++f) all.insert(f);
            for (const Vec3 way : {Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0.3, -0.5, 0.8}}) {
                const Changed cut = cutFaces(mesh, all, {1.05, 2.1, 3.03}, way);
                CHECK(closed(cut.mesh) && close(volume(cut.mesh), volume(mesh)));
                CHECK(cut.mesh.faces.size() == mesh.faces.size() + cut.edges.size() && cut.edges.size() >= 3);
                const Changed one = cutFaces(mesh, {0}, {1.05, 2.1, 3.03}, way);
                CHECK(closed(one.mesh) && close(volume(one.mesh), volume(mesh)));
            }
        }
        // From corner to corner, and along an edge that is there already.
        const Mesh& box = boxMesh();
        const Changed slanted = cutFaces(box, {facing(box, {0, 1, 0})}, {0.5, 0.5, 0.5}, {1, 0, -1});
        CHECK(slanted.mesh.faces.size() == 7 && slanted.mesh.points.size() == 8 && closed(slanted.mesh));
        CHECK(cutFaces(box, {0, 1, 2, 3, 4, 5}, {0.5, 0, 0}, {1, 0, 0}).mesh.faces.size() == 6);
        // A face shaped like the letter U gets two cuts.
        const Mesh letter{{{0, 0, 0}, {3, 0, 0}, {3, 3, 0}, {2, 3, 0}, {2, 1, 0}, {1, 1, 0}, {1, 3, 0}, {0, 3, 0}}, {{0, 1, 2, 3, 4, 5, 6, 7}}};
        const Changed across = cutFaces(letter, {0}, {0, 2, 0}, {0, 1, 0});
        CHECK(across.mesh.faces.size() == 3 && across.edges.size() == 2);
    });

    test("two sides of a shape are made alike", [] {
        for (const auto& kind : shapeKinds()) {
            const ModelPart part{.name = "a", .position = {1, 2, 3}, .size = {1, 2, 3}, .turn = {10, 20, 30}, .mesh = kind.mesh};
            const Mesh mesh = meshOf(part);
            const Vec3 way = geometry::rotation(part.turn).x;
            Mesh pulled = mesh;
            for (auto& p : pulled.points) {
                if (geometry::dot(geometry::minus(p, part.position), way) > 0.1) p = geometry::plus(p, way);
            }
            for (const bool front : {true, false}) {
                const Mesh same = symmetric(mesh, part.position, way, front), changed = symmetric(pulled, part.position, way, front);
                CHECK(closed(same) && close(volume(same), volume(mesh)));
                CHECK(closed(changed) && (front ? volume(changed) > volume(pulled) + 0.1 : close(volume(changed), volume(mesh))));
                const Mesh again = symmetric(changed, part.position, way, !front);
                CHECK(again.faces.size() == changed.faces.size() && close(volume(again), volume(changed)));
            }
        }
    });

    test("parts stay mirror images, whichever one is changed", [] {
        ModelEditor editor;
        editor.start({"", {{.name = "body"}, {.name = "left arm", .position = {-1, 0, 0}, .size = {0.2, 1, 0.2}, .attachedTo = "body"}}});
        editor.select(1);
        editor.linkMirror(true);
        const auto part = [&](const std::string& name) {
            for (const auto& each : editor.model().parts) if (each.name == name) return each;
            throw std::runtime_error("no part " + name);
        };
        CHECK(editor.model().parts.size() == 3 && part("right arm").mirrorOf == "left arm" && part("right arm").attachedTo == "body");
        CHECK(close(part("right arm").position, {1, 0, 0}) && editor.mirrorLinked(1) && editor.mirrorLinked(2) && !editor.mirrorLinked(0));
        ModelPart arm = part("left arm");
        arm.turn = {0, 0, 30};
        arm.color = {1, 0, 0};
        editor.change(arm);
        CHECK(close(part("right arm").turn.z, -30) && part("right arm").color.red == 1 && part("right arm").color.green == 0);
        // Dragging the other one, step by step.
        editor.select(2);
        editor.beginDrag();
        for (const double x : {1.5, 2.0, 2.5}) {
            ModelPart moving = part("right arm");
            moving.position.x = x;
            editor.drag(moving);
            CHECK(close(part("left arm").position.x, -x) && close(part("right arm").position.x, x));
        }
        editor.endDrag();
        CHECK(close(part("left arm").position.x, -2.5) && close(part("right arm").position.x, 2.5));
        // Shape and paint follow as well.
        ModelPart shaped = part("right arm");
        shaped = withMesh(shaped, extrudeFaces(meshOf(shaped), {0}).mesh);
        auto skin = std::make_shared<Image>(Image{4, 4, std::vector<std::uint8_t>(64, 200)});
        shaped.grids = std::make_shared<const FaceGrids>(FaceGrids{{{0, 0, 4, 4}}, [&] { std::vector<FaceGrids::Use> uses(shaped.mesh->faces.size()); uses[0] = {0, std::vector<PicturePoint>(shaped.mesh->faces[0].size(), {0.5f, 0.5f})}; return uses; }()});
        shaped.gridSkin = skin;
        editor.change(shaped);
        CHECK(part("left arm").mesh && part("left arm").mesh->faces.size() == shaped.mesh->faces.size() && part("left arm").gridSkin);
        CHECK(close(volume(meshOf(part("left arm"))), volume(meshOf(shaped))));
        Model plain = editor.model();
        for (auto& each : plain.parts) each.grids.reset(), each.gridSkin.reset();
        const Model opened = parseModel(writeModel(plain), "a");
        CHECK(opened.parts.at(2).mirrorOf == "left arm" && opened.parts.at(1).mirrorOf.empty());
        ModelPart renamed = part("left arm");
        editor.select(1);
        renamed.name = "left wing";
        editor.change(renamed);
        CHECK(part("right arm").mirrorOf == "left wing");
        editor.linkMirror(false);
        CHECK(!editor.mirrorLinked(1) && !editor.mirrorLinked(2));
        editor.undo();
        editor.remove(); // without the first one, the other is on its own
        CHECK(editor.model().parts.size() == 2 && part("right arm").mirrorOf.empty());
    });

    test("brushes move the points under them", [] {
        Mesh mesh = boxMesh();
        for (int i = 0; i < 4; ++i) {
            std::set<FaceId> all;
            for (FaceId f = 0; f < mesh.faces.size(); ++f) all.insert(f);
            mesh = subdivide(mesh, all).mesh;
        }
        CHECK(mesh.faces.size() == 1536 && sculptNames().size() == 5);
        const Dab top{{0.2, 0.5, 0}, {0, 1, 0}, 0.2, {0.1, 0.3, 0}};
        const Mesh out = dabbed(mesh, SculptTool::pull, {top}), in = dabbed(mesh, SculptTool::push, {top}), grabbed = dabbed(mesh, SculptTool::grab, {top});
        CHECK(closed(out) && volume(out) > 1.0008 && volume(in) < 0.9992 && close(volume(out) - 1, 1 - volume(in)));
        for (std::size_t p = 0; p < mesh.points.size(); ++p) {
            const Vec3 away = geometry::minus(mesh.points[p], top.at);
            if (geometry::dot(away, away) > 0.04) CHECK(out.points[p] == mesh.points[p] && grabbed.points[p] == mesh.points[p]);
        }
        CHECK(std::any_of(grabbed.points.begin(), grabbed.points.end(), [](const Vec3& p) { return p.y > 0.75; }));
        // Smoothing and flattening take away what was pulled out.
        const auto height = [](const Mesh& each) { double most = 0; for (const auto& p : each.points) most = std::max(most, p.y); return most; };
        const Dab bump{{0.3, 0.8, 0}, {0, 1, 0}, 0.3, {}};
        Mesh smooth = grabbed, flat = grabbed;
        for (int i = 0; i < 10; ++i) smooth = dabbed(smooth, SculptTool::smooth, {bump}), flat = dabbed(flat, SculptTool::flatten, {bump});
        CHECK(height(smooth) < height(grabbed) - 0.05 && height(flat) < height(grabbed) - 0.05);
        // Two touches at once stay alike.
        Dab other = top;
        other.at.x = -0.2;
        const Mesh both = dabbed(mesh, SculptTool::pull, {top, other});
        CHECK(std::all_of(both.points.begin(), both.points.end(), [&](const Vec3& p) { return std::any_of(both.points.begin(), both.points.end(), [&](const Vec3& q) { return close(q, {-p.x, p.y, p.z}); }); }));
    });

    test("OBJ files from other programs are read", [] {
        namespace fs = std::filesystem;
        const fs::path folder = fs::temp_directory_path() / "accursed obj test";
        fs::create_directories(folder);
        const auto put = [&](const char* name, const std::string& text) { std::ofstream(folder / name, std::ios::binary) << text; };
        std::string cube = "mtllib box.mtl\no Cube[1]\nv -1 0 -1\nv 1 0 -1\nv 1 0 1\nv -1 0 1\nv -1 4 -1\nv 1 4 -1\nv 1 4 1\nv -1 4 1\nvt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\nusemtl red paint\ns 1\n";
        const std::string sides = "f 1/1 2/2 3/3 4/4\r\nf 5/1 8/2 7/3 6/4\nf 4/1 3/2 7/3 8/4\nf -7/1 -8/2 -4/3 -3/4\nf 3/1 2/2 6/3 7/4\nf 1/1 4/2 8/3 5/4\n";
        put("box.obj", cube + sides + "o Cube[1]\nusemtl plain\nf 1//1 2//1 3//1\n");
        put("box.mtl", "newmtl red paint\nKd 1 0 0\nmap_Kd skin.png\nnewmtl plain\nKd 0 0.5 0\n");
        Image skin{512, 300, std::vector<std::uint8_t>(512 * 300 * 4, 255)};
        for (std::size_t i = 0; i < 512 * 4; ++i) skin.pixels[i] = static_cast<std::uint8_t>(i % 4 == 3 ? 255 : 9); // a dark line at the top
        writeImage(skin, folder / "skin.png");
        const Model model = readObj(folder / "box.obj", "box.obj");
        CHECK(model.parts.size() == 2 && model.parts[0].name == "Cube 1" && model.parts[1].name == "Cube 1 2");
        const ModelPart& box = model.parts[0];
        CHECK(close(box.size, {2, 4, 2}) && close(box.position, {0, 2, 0}) && box.smooth && box.color.red == 1 && box.color.green == 0);
        CHECK(closed(meshOf(box)) && close(volume(meshOf(box)), 16)); // more than 0, so the right way out
        CHECK(close(faceNormal(*box.mesh, box.mesh->faces[2]), {0, 0, -1})); // the front
        CHECK(box.grids && box.grids->grids.at(0).width == 256 && box.grids->grids[0].height == 150 && box.gridSkin);
        CHECK(!model.parts[1].grids && close(model.parts[1].color.green, 0.5));
        // It can be saved like any other model.
        saveModel(model, folder / "saved.txt");
        CHECK(loadModel(folder / "saved.txt", "saved.txt").parts.size() == 2);
        const auto wrong = [&](const std::string& text, const std::string& message) {
            put("wrong.obj", text);
            try {
                (void)readObj(folder / "wrong.obj", "wrong.obj");
            } catch (const ProjectError& problem) {
                return std::string(problem.what()).find(message) != std::string::npos;
            }
            return false;
        };
        CHECK(wrong("v 0 0 0\nv 1 0 0\nf 1 2 9\n", "There is no point 9") && wrong("v 0 zero 0\n", "line 1") && wrong("", "no shapes"));
        CHECK(modelImporters().contains(".obj"));
        fs::remove_all(folder);
    });

    test("points are merged without holes", [] {
        for (const auto& kind : shapeKinds()) {
            const Mesh mesh = kind.mesh ? *kind.mesh : boxMesh();
            for (const auto& [a, b] : edgesOf(mesh)) {
                const Changed merged = mergePoints(mesh, {a, b});
                CHECK(closed(merged.mesh) && merged.mesh.points.size() == mesh.points.size() - 1);
            }
        }
        // The top of a box becomes one point: a pyramid.
        const Mesh& box = boxMesh();
        const auto& top = box.faces.at(facing(box, {0, 1, 0}));
        const Changed pyramid = mergePoints(box, {top.begin(), top.end()});
        CHECK(pyramid.mesh.points.size() == 5 && pyramid.mesh.faces.size() == 5 && close(volume(pyramid.mesh), 1.0 / 3));
        // Two boxes side by side, with a wall on each side of where they touch, become one.
        Mesh two = box;
        for (const auto& p : box.points) two.points.push_back({p.x + 1.0005, p.y, p.z});
        for (auto face : box.faces) {
            for (auto& id : face) id += 8;
            two.faces.push_back(face);
        }
        std::set<PointId> all;
        for (PointId p = 0; p < 16; ++p) all.insert(p);
        const Changed one = mergeClose(two, all, 0.001);
        CHECK(one.mesh.points.size() == 12 && one.mesh.faces.size() == 10 && closed(one.mesh));
        CHECK(mergePoints(box, all.size() > 8 ? std::set<PointId>{0, 1, 2, 3, 4, 5, 6, 7} : all).mesh.faces.empty());
    });

    test("parts are joined and taken apart again", [] {
        ModelEditor editor;
        ModelPart arm{.name = "arm", .position = {1, 1, 0}, .size = {0.5, 1, 0.5}, .turn = {0, 0, 20}, .color = {1, 0, 0}};
        const ModelPart hand{.name = "hand", .position = {1, 0, 0}, .size = {0.4, 0.4, 0.4}, .color = {0, 1, 0}, .attachedTo = "arm"};
        const ModelPart ring{.name = "ring", .position = {2, 0, 0}, .size = {0.1, 0.1, 0.1}, .attachedTo = "hand"};
        arm.joint = Vec3{0, 0.5, 0};
        const Vec3 joint = jointOf(arm);
        editor.start({"", {arm, hand, ring}});
        editor.select(ModelEditor::Selection{1, 0});
        editor.join();
        CHECK(editor.model().parts.size() == 2 && editor.selectedPart()->name == "arm" && editor.model().parts.at(1).attachedTo == "arm");
        const ModelPart whole = *editor.selectedPart();
        CHECK(closed(meshOf(whole)) && close(volume(meshOf(whole)), 0.25 + 0.064) && close(jointOf(whole), joint));
        // The hand stays green, as grids on a red part.
        CHECK(whole.grids && whole.gridSkin && whole.grids->grids.size() == 6 && whole.grids->faces.at(0).grid >= 0 && whole.grids->faces.at(6).grid < 0);
        const PixelArea area = whole.grids->grids.at(0);
        const std::size_t pixel = (static_cast<std::size_t>(area.y) * static_cast<std::size_t>(whole.gridSkin->width) + static_cast<std::size_t>(area.x)) * 4;
        CHECK(whole.gridSkin->pixels.at(pixel) == 0 && whole.gridSkin->pixels.at(pixel + 1) == 255 && whole.gridSkin->pixels.at(pixel + 3) == 255);
        editor.separate({0, 1, 2, 3, 4, 5});
        CHECK(editor.model().parts.size() == 3 && editor.selectedPart()->name == "arm 2" && close(volume(meshOf(*editor.selectedPart())), 0.064));
        CHECK(editor.selectedPart()->grids && !editor.model().parts.at(0).grids && close(jointOf(editor.model().parts.at(0)), joint));
        editor.undo();
        editor.undo();
        CHECK(editor.model().parts.size() == 3 && editor.model().parts.at(1).name == "hand");
        editor.separate({0, 1, 2, 3, 4, 5}); // all of it is nothing to take apart
        CHECK(editor.model().parts.size() == 3);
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

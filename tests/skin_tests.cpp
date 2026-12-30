// Made by AI
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>

#include "accursed/editor/grid_tools.hpp"
#include "accursed/editor/viewport.hpp"
#include "accursed/project/paint_layers.hpp"
#include "accursed/rendering/image_file.hpp"
#include "accursed/world/geometry.hpp"
#include "check.hpp"

using namespace accursed;
namespace fs = std::filesystem;

namespace {

using Rgba = std::array<int, 4>;
constexpr Color red{1, 0, 0}, blue{0, 0, 1};

Rgba at(const Image& image, int x, int y) {
    const auto* p = &image.pixels.at((static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(x)) * 4);
    return {p[0], p[1], p[2], p[3]};
}
void put(Image& image, int x, int y, Rgba color) {
    for (std::size_t i = 0; i < 4; ++i) {
        image.pixels.at((static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(x)) * 4 + i) = static_cast<std::uint8_t>(color.at(i));
    }
}
int painted(const Image& image) {
    int count = 0;
    for (std::size_t i = 3; i < image.pixels.size(); i += 4) count += image.pixels[i] > 0;
    return count;
}
bool close(const Vec3& a, const Vec3& b, double far_ = 1e-5) { return std::abs(a.x - b.x) + std::abs(a.y - b.y) + std::abs(a.z - b.z) < far_; }

ModelPart cube() { return {.name = "cube", .position = {0, 0.5, 0}, .color = {0.5f, 0.5f, 0.5f}}; }
ModelPart shape(const std::string& name) {
    for (const auto& kind : shapeKinds()) {
        if (kind.name == name) return {.name = name, .position = {0, 0.5, 0}, .color = {0.5f, 0.5f, 0.5f}, .mesh = kind.mesh};
    }
    throw std::runtime_error(name);
}
// Every side in its own color, with a mark in the top left corner.
ModelPart marked(int detail = 16) {
    ModelPart part = cube();
    Image skin = clearSkin(part, detail);
    for (int s = 0; s < 6; ++s) {
        for (int y = 0; y < detail; ++y) {
            for (int x = 0; x < detail; ++x) put(skin, s % 3 * detail + x, s / 3 * detail + y, x < detail / 4 && y < detail / 4 ? Rgba{255, 255, 255, 255} : Rgba{40 * s + 20, 100, 200 - 30 * s, 255});
        }
    }
    part.skin = std::make_shared<const Image>(skin);
    return part;
}

// The color seen at a point of the surface, on the face that looks along normal.
Color colorSeen(const ModelPart& part, Vec3 point, Vec3 normal) {
    const Mesh mesh = meshOf(part);
    for (FaceId f = 0; f < mesh.faces.size(); ++f) {
        const std::vector<PicturePoint> any(mesh.faces[f].size());
        if (geometry::dot(faceNormal(mesh, mesh.faces[f]), normal) < 0.999 || nearestOnFace(mesh, mesh.faces[f], any, point).distance2 > 1e-10) continue;
        if (isCuboid(part)) return colorAt(part, pixelAt(part, f, point, detailOf(part)));
        return gridOn(part, f) ? colorAt(part, gridPixelAt(part, f, point), true) : colorAt(part, nearestPixel(part, point, normal));
    }
    throw std::runtime_error("no face there");
}
bool alike(const Color& a, const Color& b) { return std::abs(a.red - b.red) + std::abs(a.green - b.green) + std::abs(a.blue - b.blue) < 0.02f; }

struct Editing {
    Kernel kernel;
    ModelEditor editor;
    std::unique_ptr<Viewport> view;
    explicit Editing(Model model) {
        kernel.add(makePlatform({.width = 400, .height = 400, .visible = false}));
        kernel.add(std::make_unique<WorldModule>(EnvironmentChoice{.environment = "3D"}));
        kernel.add(makeRendering());
        kernel.start();
        editor.start(std::move(model));
        view = std::make_unique<Viewport>(kernel, editor);
        view->turnTo(0, 0);
        view->frame();
    }
    ~Editing() { view.reset(); }
    void drag(Vec3 from, Vec3 to) {
        kernel.messages().publish(MouseButtonChanged{MouseButton::left, true, static_cast<int>(from.x), static_cast<int>(from.y)});
        kernel.messages().publish(MouseMoved{static_cast<int>(to.x), static_cast<int>(to.y)});
        kernel.messages().publish(MouseButtonChanged{MouseButton::left, false, static_cast<int>(to.x), static_cast<int>(to.y)});
    }
    void click(Vec3 at) { drag(at, at); }
    const ModelPart& first() { return editor.model().parts.front(); }
    Rgba seen(Vec3 position) {
        const Vec3 on = view->onScreen(position);
        return at(kernel.get<Rendering>().capture(), static_cast<int>(on.x), static_cast<int>(on.y));
    }
};

} // namespace

int main(int count, char** arguments) {
    if (count != 3) return 2;
    const fs::path root = arguments[1], work = fs::path(arguments[2]) / "skin files";

    test("skins start with the right number of pixels", [] {
        ModelPart slab = cube();
        slab.size.y = 0.5;
        CHECK(detailOf(cube()) == 16 && detailOf(slab) == 32 && detailOf(cube(), true) == 8);
        CHECK(detailOf(shape("Ball")) == 256 && clearSkin(shape("Ball"), 256).width == 256);
        const Image skin = clearSkin(cube(), 16);
        CHECK(skin.width == 48 && skin.height == 32);
        CHECK(detailOf(marked(8)) == 8 && withDetail(marked(8), 32).width == 96);
        CHECK(at(withDetail(marked(8), 32), 5, 5) == (Rgba{255, 255, 255, 255}) && at(withDetail(marked(8), 32), 9, 9) == (Rgba{20, 100, 200, 255}));
    });

    test("pixels, sides and places on the model agree", [] {
        ModelPart part = cube();
        part.size = {2, 1, 0.5};
        part.turn = {20, 40, 10};
        const Mesh mesh = meshOf(part);
        const auto spots = spotsOf(part, 8);
        std::set<Pixel> seen;
        for (std::size_t f = 0; f < 6; ++f) {
            const int side = static_cast<int>(sideOfFace(f));
            for (int y = 0; y < 8; ++y) {
                for (int x = 0; x < 8; ++x) {
                    const Vec3 own = onSide(sideOfFace(f), (x + 0.5) / 8, (y + 0.5) / 8);
                    const Vec3 point = geometry::plus(part.position, geometry::apply(geometry::rotation(part.turn), {own.x * 2, own.y, own.z * 0.5}));
                    const Pixel pixel = pixelAt(part, f, point, 8);
                    CHECK((pixel == Pixel{side % 3 * 8 + x, side / 3 * 8 + y}));
                    const auto& spot = spots.at(static_cast<std::size_t>(pixel.y * 24 + pixel.x));
                    CHECK(spot.used && close(spot.point, point, 0.01) && close(spot.normal, faceNormal(mesh, mesh.faces[f])));
                    seen.insert(pixel);
                }
            }
        }
        CHECK(seen.size() == 6 * 64);
        // The front faces -z, and left is the side of the left arm.
        CHECK(onSide(Side::front, 0.5, 0.5).z == -0.5 && onSide(Side::left, 0.5, 0.5).x == -0.5 && onSide(Side::top, 0.5, 0.5).y == 0.5);
    });

    test("each side is drawn upright, and seen from the right direction", [] {
        Editing e({"", {marked()}});
        struct View { double across, down; Side side; };
        for (const auto& [across, down, side] : {View{0, 0, Side::front}, {180, 0, Side::back}, {0, 89, Side::top}, {0, -89, Side::bottom}, {90, 0, Side::left}, {-90, 0, Side::right}}) {
            e.view->turnTo(across, down);
            const Image image = e.kernel.get<Rendering>().capture();
            const Vec3 corner = e.view->onScreen(geometry::plus(onSide(side, 0.1, 0.1), {0, 0.5, 0})), middle = e.view->onScreen(geometry::plus(onSide(side, 0.5, 0.5), {0, 0.5, 0}));
            CHECK(corner.x < middle.x && corner.y < middle.y);
            const Rgba mark = at(image, static_cast<int>(corner.x), static_cast<int>(corner.y)), rest = at(image, static_cast<int>(middle.x), static_cast<int>(middle.y));
            CHECK(mark[0] == mark[2] && mark[0] > 90);
            CHECK(std::abs(rest[0] * (200 - 30 * static_cast<int>(side)) - rest[2] * (40 * static_cast<int>(side) + 20)) < 400);
        }
    });

    test("models keep their skins in files", [&] {
        fs::remove_all(work);
        Model model{"", {marked(), cube(), shape("Ball")}};
        model.parts[1].name = "plain";
        Image ball = clearSkin(model.parts[2], 256);
        put(ball, 100, 200, {1, 2, 3, 77});
        model.parts[2].skin = std::make_shared<const Image>(ball);
        const fs::path path = work / fs::path(u8"m\u00fcll") / "thing.txt";
        saveModel(model, path);
        CHECK(fs::exists(path.parent_path() / "thing.png"));
        const Model back = loadModel(path, "thing.txt");
        CHECK(back.parts[0].skin && back.parts[0].skin->pixels == model.parts[0].skin->pixels && back.parts[0].skin->square == 16);
        CHECK(!back.parts[1].skin);
        CHECK(back.parts[2].skin && back.parts[2].skin->pixels == ball.pixels && back.parts[2].skin->smooth);
        CHECK_FAILS(static_cast<void>(parseModel("[part a]\nskin = 0, 0, 16", "a.txt")), "ending in .png");
        CHECK_FAILS(static_cast<void>(parseModel("[part a]\ntransparency = 101", "a.txt")), "from 0 to 100");
        CHECK(parseModel(writeModel(parseModel("[part a]\ntransparency = 35", "a.txt")), "a.txt").parts[0].transparency == 35);
        const Image small{8, 8, std::vector<std::uint8_t>(256)};
        CHECK_FAILS(static_cast<void>(parseModel("[part a]\nskin = 0, 0, 16", "a.txt", &small)), "does not fit in the picture, which is 8 x 8");
        CHECK_FAILS(static_cast<void>(parseModel("[part a]\nskin = 0, 0.5, 16", "a.txt", &small)), "three whole numbers");
        std::ofstream(path.parent_path() / "thing.png") << "not a picture";
        CHECK_FAILS(static_cast<void>(loadModel(path, "thing.txt")), "thing.png");
        fs::remove_all(work);
    });

    test("the inventory picture is the front side", [&] {
        const Image icon = inventoryPicture({"", {marked()}});
        CHECK(icon.width == 16);
        const ModelPart part = marked();
        for (int y = 0; y < 16; ++y) for (int x = 0; x < 16; ++x) CHECK(at(icon, x, y) == at(*part.skin, x, y));
        CHECK(inventoryPicture({"", {marked(8)}}).width == 8);
        // Something tall is centered, with nothing beside it. The part color shows where nothing is painted.
        ModelPart tall = cube();
        tall.size = {0.25, 1, 0.25};
        const Image thin = inventoryPicture({"", {tall}});
        CHECK(at(thin, 0, 8)[3] == 0 && at(thin, 8, 8) == (Rgba{128, 128, 128, 255}));
        const Image player = inventoryPicture(loadModel(root / "games/block-worlds/models/player/AI_explorer.txt", "AI_explorer"));
        CHECK(player.width == 128 && painted(player) > 128 * 128 / 4 && painted(player) < 128 * 128 / 2);
    });

    test("the brush paints pixels of a cuboid", [] {
        Editing e({"", {cube()}});
        e.view->paintSkins(true);
        e.view->paint = red;
        // The pixel in the third column and fifth row of the front.
        const Vec3 spot{(2.5 / 16) - 0.5, 1 - 4.5 / 16, -0.5};
        e.click(e.view->onScreen(spot));
        CHECK(e.first().skin && painted(*e.first().skin) == 1 && at(*e.first().skin, 2, 4) == (Rgba{255, 0, 0, 255}));
        const Rgba shown = e.seen(spot);
        CHECK(shown[0] > 100 && shown[1] == 0);
        e.view->brush.size = 3;
        const Vec3 end{0.5 - 2.5 / 16, 1 - 4.5 / 16, -0.5};
        e.drag(e.view->onScreen(spot), e.view->onScreen(end));
        CHECK(painted(*e.first().skin) == 14 * 3 - 0); // from column 2 to 15, three high
        e.editor.undo();
        CHECK(painted(*e.first().skin) == 1);
        e.editor.undo();
        CHECK(!e.first().skin);
        e.view->refresh();
        // Both sides at once, half as strong.
        e.view->bothSides = true;
        e.view->brush = {1, 0.5, false};
        e.click(e.view->onScreen(spot));
        CHECK(painted(*e.first().skin) == 2 && at(*e.first().skin, 13, 4)[3] == 128);
        e.view->bothSides = false;
        e.view->brush.strength = 1;
        CHECK(e.view->key("e", false, false, false));
        e.click(e.view->onScreen(spot));
        CHECK(painted(*e.first().skin) == 1);
        CHECK(e.view->key("g", false, false, false));
        e.view->paint = blue;
        e.click(e.view->onScreen(spot));
        CHECK(at(*e.first().skin, 0, 0) == (Rgba{0, 0, 255, 255}) && at(*e.first().skin, 16, 0)[3] == 0 && at(*e.first().skin, 0, 16)[3] == 0);
        CHECK(e.view->key("i", false, false, false));
        e.view->paint = red;
        e.click(e.view->onScreen(spot));
        CHECK(e.view->paint.blue == 1 && e.view->paint.red == 0 && e.view->skinTool == SkinTool::brush);
        // On the flat picture.
        e.view->paint = red;
        e.view->paintFlat({20, 2});
        e.view->paintFlat({24, 6});
        e.view->endStroke();
        for (int i = 0; i <= 4; ++i) CHECK(at(*e.first().skin, 20 + i, 2 + i) == (Rgba{255, 0, 0, 255}));
        // Keys for shapes do nothing here, and dragging the background still turns the view.
        CHECK(!e.view->key("x", false, false, false) && !e.view->key("tab", false, false, false) && e.editor.model().parts.size() == 1);
        const double before = e.view->orbit().across;
        const auto skin = e.first().skin;
        e.drag({5, 5}, {60, 5});
        CHECK(e.view->orbit().across != before && e.first().skin == skin);
        e.view->tiles = true;
        e.view->clearSelectedSkin();
        CHECK(!e.first().skin && e.view->detail(e.first()) == 8);
    });

    test("the brush paints on the surface of other shapes", [] {
        Editing e({"", {shape("Ball")}});
        e.view->paintSkins(true);
        e.view->paint = red;
        e.view->brush = {8, 1, false};
        const Vec3 front{0, 0.5, -0.5};
        const Vec3 middle = e.view->onScreen(front);
        e.click(middle);
        const ModelPart& ball = e.first();
        CHECK(ball.skin && ball.skin->smooth);
        // Everything painted is within the brush, on several faces, and nothing in reach was missed.
        const auto spots = spotsOf(ball, 256);
        const Vec3 center = spots.empty() ? Vec3{} : [&] {
            Vec3 sum;
            int n = 0;
            for (std::size_t i = 0; i < spots.size(); ++i) {
                if (ball.skin->pixels[i * 4 + 3] == 255) sum = geometry::plus(sum, spots[i].point), ++n;
            }
            return geometry::times(sum, 1.0 / std::max(n, 1));
        }();
        CHECK(close(center, front, 0.06));
        std::set<std::size_t> faces;
        for (std::size_t i = 0; i < spots.size(); ++i) {
            const Vec3 away = geometry::minus(spots[i].point, front);
            const double distance = std::sqrt(geometry::dot(away, away));
            const bool colored = ball.skin->pixels[i * 4 + 3] > 0;
            if (colored) CHECK(distance < 0.16);
            if (spots[i].used && distance < 0.08) CHECK(colored);
            if (colored) faces.insert(i / 256 / 26 * 10 + i % 256 / 26);
        }
        CHECK(faces.size() >= 2);
        const Rgba shown = e.seen(front);
        CHECK(shown[0] > 100 && shown[1] < 20);
        // Soft and weak strokes blend, and do not add up within one stroke.
        e.view->paint = blue;
        e.view->brush = {8, 0.5, true};
        e.drag(middle, {middle.x + 1, middle.y});
        e.editor.select(0);
        const Rgba mixed = e.seen(front);
        CHECK(mixed[0] > 40 && mixed[2] > 40);
    });

    test("skins stay in place when the shape changes", [] {
        // Extruding the top of a cube keeps the pixels on every side, as sharp as before.
        const ModelPart part = marked();
        const Mesh mesh = meshOf(part);
        std::set<FaceId> top;
        for (FaceId f = 0; f < 6; ++f) if (sideOfFace(f) == Side::top) top.insert(f);
        Changed pulled = extrudeFaces(mesh, top);
        const ModelPart flat = withMesh(part, pulled.mesh, true);
        CHECK(!flat.skin && flat.grids && flat.grids->grids.size() == 6 && !flat.gridSkin->smooth);
        std::set<PointId> moving;
        for (const auto f : pulled.faces) moving.insert(pulled.mesh.faces.at(f).begin(), pulled.mesh.faces.at(f).end());
        for (const auto p : moving) pulled.mesh.points.at(p).y += 1;
        const ModelPart taller = withMesh(flat, pulled.mesh);
        CHECK(taller.gridSkin == flat.gridSkin && taller.grids == flat.grids);
        for (int i = 0; i < 16; ++i) {
            for (int j = 0; j < 16; ++j) {
                const double x = (i + 0.5) / 16 - 0.5, y = (j + 0.5) / 16;
                CHECK(alike(colorSeen(part, {x, y, -0.5}, {0, 0, -1}), colorSeen(taller, {x, y, -0.5}, {0, 0, -1})));
                CHECK(alike(colorSeen(part, {0.5, y, x}, {1, 0, 0}), colorSeen(taller, {0.5, y, x}, {1, 0, 0})));
                CHECK(alike(colorSeen(part, {x, 1, y - 0.5}, {0, 1, 0}), colorSeen(taller, {x, 2, y - 0.5}, {0, 1, 0})));
                // Cutting every side into four changes nothing that can be seen.
                static const ModelPart cut = withMesh(part, subdivide(mesh, {0, 1, 2, 3, 4, 5}).mesh, true);
                CHECK(cut.grids->grids.size() == 6 && cut.mesh->faces.size() == 24);
                CHECK(alike(colorSeen(part, {x, y, -0.5}, {0, 0, -1}), colorSeen(cut, {x, y, -0.5}, {0, 0, -1})));
            }
        }
        // The new walls have no grid until one is put there.
        CHECK(alike(colorSeen(taller, {0.1, 1.5, -0.5}, {0, 0, -1}), part.color));
        // A mirror image has its mark on the other side, and left and right swapped.
        ModelEditor editor;
        ModelPart arm = marked();
        arm.name = "left arm";
        arm.position.x = -1;
        editor.start({"", {arm}});
        editor.select(0);
        editor.mirror();
        const Image& mirrored = *editor.model().parts.at(1).skin;
        CHECK(at(mirrored, 15, 0) == (Rgba{255, 255, 255, 255}) && at(mirrored, 0, 0) == at(*arm.skin, 15, 0));
        CHECK(at(mirrored, 16 + 8, 16 + 8) == at(*arm.skin, 32 + 8, 16 + 8));
    });

    test("a grid can be put on any face of a shape", [&] {
        const ModelPart ball = shape("Ball");
        const Mesh mesh = meshOf(ball);
        const ModelPart one = withGrid(ball, {30}, {16, 16});
        CHECK(one.grids->grids.size() == 1 && one.gridSkin->width == 16 && gridOn(one, 30) && !gridOn(one, 31) && painted(*one.gridSkin) == 0);
        const ModelPart all = withGrids(one, [&] { std::set<FaceId> every; for (FaceId f = 0; f < mesh.faces.size(); ++f) every.insert(f); return every; }(), {8, 8});
        CHECK(all.grids->grids.size() == mesh.faces.size());
        for (const auto& square : all.grids->grids) CHECK(square.width == 8 && square.height == 8 && square.x % 8 == 0 && square.y % 8 == 0 && square.x + 8 <= all.gridSkin->width && square.y + 8 <= all.gridSkin->height);
        CHECK(withGrid(cube(), {0}, {16, 16}).grids == nullptr);

        // On a box that is a shape, a grid sits exactly like the side of a cuboid.
        ModelPart box = cube();
        box.mesh = std::make_shared<const Mesh>(boxMesh());
        box = withGrids(box, {0, 1, 2, 3, 4, 5}, {16, 16});
        for (std::size_t f = 0; f < 6; ++f) {
            for (const auto& [x, y] : {std::pair{2.5 / 16, 4.5 / 16}, {13.5 / 16, 0.5 / 16}}) {
                const Vec3 point = geometry::plus(onSide(sideOfFace(f), x, y), {0, 0.5, 0});
                const PixelArea square = *areaOf(box, f, 0);
                const Pixel pixel = gridPixelAt(box, f, point);
                CHECK(pixel.x - square.x == static_cast<int>(x * 16) && pixel.y - square.y == static_cast<int>(y * 16));
            }
        }
        // What was painted with the round brush is on the new grid too.
        ModelPart smooth = shape("Wedge");
        smooth.skin = filled(smooth, clearSkin(smooth, 256), red);
        const ModelPart sharp = withGrid(smooth, {2}, {32, 32});
        CHECK(painted(*sharp.gridSkin) == 32 * 32 && at(*sharp.gridSkin, 5, 5) == (Rgba{255, 0, 0, 255}));
        CHECK(withGridSize(sharp, 0, {64, 64}).gridSkin->width == 64 && at(*withGridSize(sharp, 0, {64, 64}).gridSkin, 60, 60) == (Rgba{255, 0, 0, 255}));
        CHECK(!withoutGrid(sharp, 0).grids && !withoutGrid(sharp, 0).gridSkin && withoutGrid(sharp, 0).skin == smooth.skin);
        // Faces next to each other that lie flat share one.
        const Changed cut = subdivide(meshOf(box), {0});
        CHECK(flatAreas(cut.mesh, cut.faces).size() == 1 && flatAreas(meshOf(box), {0, 1, 2}).size() == 3);
        // The sizes do not have to match.
        const ModelPart mixed = withGrid(withGrid(withGrid(ball, {3}, {8, 8}), {4}, {64, 64}), {5}, {16, 16});
        CHECK(mixed.gridSkin->square == 8 && mixed.grids->grids[0].width == 8 && mixed.grids->grids[1].width == 64);
        for (const auto& square : mixed.grids->grids) CHECK(square.x % square.width == 0 && square.y % square.width == 0);
    });

    test("grids are kept in files, looks and mirror images", [&] {
        ModelPart part = withGrid(withGrid(shape("Wedge"), {2}, {16, 16}), {0}, {8, 8});
        Image pixels = *part.gridSkin;
        const PixelArea slope = part.grids->grids[0];
        put(pixels, slope.x + 3, slope.y + 5, {10, 20, 30, 255});
        part.gridSkin = std::make_shared<const Image>(pixels);
        part.skin = filled(part, clearSkin(part, 256), blue);
        const Model model{"", {marked(), part}};
        fs::remove_all(work);
        saveModel(model, work / "wedge.txt");
        const Model back = loadModel(work / "wedge.txt", "wedge.txt");
        CHECK(back.parts[1].gridSkin->pixels == pixels.pixels && back.parts[1].grids->grids.size() == 2 && back.parts[1].skin->pixels == part.skin->pixels);
        CHECK(gridOn(back.parts[1], 2) && !gridOn(back.parts[1], 1) && writeModel(back) == writeModel(model));
        fs::remove_all(work);

        const auto looks = looksOf(part);
        CHECK(looks.size() == 2 && looks[0].mesh->faces.size() == 3 && looks[1].mesh->faces.size() == 2 && looks[1].skin == part.gridSkin);
        CHECK(looksOf(part)[1].mesh == looks[1].mesh); // not made again
        CHECK(looksOf(withGrids(part, {0, 1, 2, 3, 4}, {16, 16})).size() == 1);

        ModelEditor editor;
        part.position.x = -1;
        editor.start({"", {part}});
        editor.select(0);
        editor.mirror();
        const ModelPart& other = editor.model().parts.at(1);
        CHECK(other.grids && other.grids->grids.size() == 2);
        const Mesh mesh = meshOf(part);
        const Vec3 normal = faceNormal(mesh, mesh.faces[2]);
        const Vec3 up = geometry::unit({0, 1, 1}), start{-1.5, 1, 0.5};
        const Vec3 spot = geometry::plus(start, geometry::plus({3.5 / 16, 0, 0}, geometry::times(up, -5.5 / 16 * std::sqrt(2.0))));
        CHECK(alike(colorSeen(part, spot, normal), {10 / 255.0f, 20 / 255.0f, 30 / 255.0f}));
        CHECK(alike(colorSeen(other, {-spot.x, spot.y, spot.z}, {-normal.x, normal.y, normal.z}), {10 / 255.0f, 20 / 255.0f, 30 / 255.0f}));

        const std::string shapeText = "[part a]\npoints = 0, 0, 0; 1, 0, 0; 0, 1, 0\nfaces = 0, 1, 2\n";
        const Image small{16, 16, std::vector<std::uint8_t>(1024)};
        const auto broken = [&](const std::string& more, const Image* picture) { return static_cast<void>(parseModel(shapeText + more, "a.txt", picture)); };
        CHECK_FAILS(broken("grids = 0, 0, 16", &small), "both grids and grid faces");
        CHECK_FAILS(broken("grids = 0, 0, 16\ngrid faces = 0, 0, 0, 0, 1, 0, 0, 1", nullptr), "ending in .png");
        CHECK_FAILS(broken("grids = 8, 0, 16\ngrid faces = 0, 0, 0, 0, 1, 0, 0, 1", &small), "does not fit");
        CHECK_FAILS(broken("grids = 0, 0, 16\ngrid faces = 1, 0, 0, 0, 1, 0, 0, 1", &small), "number of a face");
        CHECK_FAILS(broken("grids = 0, 0, 16\ngrid faces = 0, 1, 0, 0, 1, 0, 0, 1", &small), "does not exist");
        CHECK_FAILS(broken("grids = 0, 0, 16\ngrid faces = 0, 0, 0, 0, 1, 0", &small), "two numbers for each of its 3 corners");
        CHECK_FAILS(broken("grids = 0, 0, 16\ngrid faces = 0, 0, 0, 0, 2, 0, 0, 1", &small), "from 0 to 1");
        broken("grids = 0, 0, 16\ngrid faces = 0, 0, 0, 0, 1, 0, 0, 1", &small);
    });

    test("the editor puts grids on faces and paints their pixels", [] {
        Editing e({"", {shape("Cylinder")}});
        // In the shape layer, on the selected faces.
        e.editor.select(0);
        e.view->editShape(true);
        CHECK(!e.view->insertGrids());
        const Vec3 front = e.view->onScreen({0.1, 0.5, -0.48});
        e.click(front);
        CHECK(e.view->elementsSelected() == 1 && e.view->insertGrids());
        CHECK(e.view->paintingSkins() && !e.view->editingShape() && e.first().grids->grids.size() == 1 && e.view->activeGrid() == 0 && e.view->shownSize() == (GridSize{16, 16}));
        // The brush colors one whole pixel, which is sharp in the picture.
        e.view->showGuides(false); // the lines would cover the spot
        e.view->paint = red;
        e.click(front);
        CHECK(!e.first().skin && painted(*e.first().gridSkin) == 1);
        CHECK(e.seen({0.1, 0.5, -0.48})[0] > 90 && e.seen({0.1, 0.5, -0.48})[1] < 10);
        CHECK(e.view->key("g", false, false, false));
        e.click(front);
        CHECK(painted(*e.first().gridSkin) == 1); // only the pixel, which is a patch of its own
        // The grid tool, on the face beside it and then on every face.
        CHECK(e.view->key("t", false, false, false));
        const Vec3 beside = e.view->onScreen({-0.3, 0.5, -0.4});
        e.click(beside);
        CHECK(e.first().grids->grids.size() == 2 && painted(*e.first().gridSkin) == 1);
        e.click(beside);
        CHECK(e.first().grids->grids.size() == 2);
        e.view->setSize({32, 32});
        CHECK(e.view->shownSize() == (GridSize{32, 32}) && e.first().grids->grids.at(static_cast<std::size_t>(*e.view->activeGrid())).width == 32);
        e.kernel.messages().publish(MouseButtonChanged{MouseButton::left, true, static_cast<int>(beside.x), static_cast<int>(beside.y), true});
        CHECK(e.first().grids->grids.size() == e.first().mesh->faces.size());
        CHECK(e.seen({0.1, 0.5, -0.48})[0] > 90); // the paint is still there
        e.editor.undo();
        e.view->refresh();
        CHECK(e.first().grids->grids.size() == 2);
        // Flat, with the round brush next to it, and taken off again.
        CHECK(e.view->key("b", false, false, false));
        e.click(beside);
        const PixelArea square = e.first().grids->grids.at(static_cast<std::size_t>(*e.view->activeGrid()));
        const int before = painted(*e.first().gridSkin);
        e.view->paintFlat({square.x, square.y});
        e.view->paintFlat({square.x + 4, square.y});
        e.view->paintFlat({square.x + square.width + 1, square.y}); // outside
        e.view->endStroke();
        CHECK(painted(*e.first().gridSkin) == before + 5);
        e.view->clearSelectedSkin();
        CHECK(painted(*e.first().gridSkin) == 0 && e.first().grids->grids.size() == 2);
        e.view->removeGrid();
        CHECK(e.first().grids->grids.size() == 1 && !e.view->activeGrid());
        // One stroke can go from a face with a grid to one without.
        e.drag(front, beside);
        CHECK(e.first().skin && painted(*e.first().skin) > 0 && painted(*e.first().gridSkin) > 0);
        e.editor.undo();
        CHECK(!e.first().skin && painted(*e.first().gridSkin) == 0);
    });

    test("grids can have any width and height", [&] {
        // Four strips on the slope of a wedge, each its own color.
        ModelPart part = withGrid(shape("Wedge"), {2}, {5, 20});
        const PixelArea area = part.grids->grids[0];
        CHECK(area.width == 5 && area.height == 20 && part.gridSkin->width == 32 && part.gridSkin->square == 32);
        Image pixels = *part.gridSkin;
        put(pixels, area.x + 4, area.y + 19, {10, 20, 30, 255});
        part.gridSkin = withEdges(std::make_shared<const Image>(pixels), *part.grids);
        CHECK(at(*part.gridSkin, 31, 31) == (Rgba{10, 20, 30, 255}) && at(*part.gridSkin, 31, 5)[3] == 0);
        const auto full = withGrid(part, {0}, {16, 16}).gridSkin;
        CHECK(withEdges(full, FaceGrids{{{0, 0, 16, 16}}, {}}) == full); // nothing to repeat, so nothing is copied
        const Mesh mesh = meshOf(part);
        const Vec3 low = mesh.points[mesh.faces[2][3]], other = mesh.points[mesh.faces[2][2]];
        CHECK(gridPixelAt(part, 2, low).y - area.y == 19 && gridPixelAt(part, 2, other).x != gridPixelAt(part, 2, low).x);

        fs::remove_all(work);
        const Model model{"", {part, withGrid(part, {0}, {256, 1})}};
        saveModel(model, work / "strips.txt");
        const Model back = loadModel(work / "strips.txt", "strips.txt");
        CHECK(writeModel(back) == writeModel(model) && writeModel(back).find(", 5, 20") != std::string::npos);
        CHECK(back.parts[0].gridSkin->pixels == part.gridSkin->pixels && back.parts[1].grids->grids[1].width == 256 && back.parts[1].grids->grids[1].height == 1);
        fs::remove_all(work);
        const Image small{16, 16, std::vector<std::uint8_t>(1024)};
        const auto broken = [&](const std::string& grids) {
            static_cast<void>(parseModel("[part a]\npoints = 0, 0, 0; 1, 0, 0; 0, 1, 0\nfaces = 0, 1, 2\ngrids = " + grids + "\ngrid faces = 0, 0, 0, 0, 1, 0, 0, 1", "a.txt", &small));
        };
        broken("8, 0, 8, 16");
        CHECK_FAILS(broken("8, 0, 9, 16"), "does not fit");
        CHECK_FAILS(broken("0, 0, 8, 0"), "at most 256 pixels");
        CHECK_FAILS(broken("0, 0, 8, 8, 8"), "at most 256 pixels");
    });

    test("typing a size changes a grid, or every side of a box", [&] {
        Editing e({"", {marked()}});
        e.view->paintSkins(true); // chooses the part as well
        const ModelPart before = e.first();
        CHECK(e.view->anySize() && e.view->shownSize() == (GridSize{16, 16}));
        e.view->setSize({32, 32}); // boxes keep their named sides for the usual sizes
        CHECK(isCuboid(e.first()) && e.view->shownSize() == (GridSize{32, 32}));
        e.editor.undo();
        e.view->setSize({0, 16});
        e.view->setSize({16, 257});
        CHECK(isCuboid(e.first()) && e.view->shownSize() == (GridSize{16, 16}));

        e.view->setSize({16, 48});
        CHECK(!isCuboid(e.first()) && !e.first().skin && e.first().grids->grids.size() == 6 && e.view->shownSize() == (GridSize{16, 48}));
        for (int i = 0; i < 16; ++i) {
            for (int j = 0; j < 16; ++j) {
                const double x = (i + 0.5) / 16 - 0.5, y = (j + 0.5) / 16;
                CHECK(alike(colorSeen(before, {x, y, -0.5}, {0, 0, -1}), colorSeen(e.first(), {x, y, -0.5}, {0, 0, -1})));
                CHECK(alike(colorSeen(before, {-0.5, y, x}, {-1, 0, 0}), colorSeen(e.first(), {-0.5, y, x}, {-1, 0, 0})));
            }
        }
        // The front is the one that is shown, and then only that one changes.
        CHECK(gridOn(e.first(), [&] { for (std::size_t f = 0; f < 6; ++f) if (sideOfFace(f) == Side::front) return f; return std::size_t{9}; }())->grid == *e.view->activeGrid());
        e.view->setSize({4, 12});
        CHECK(e.view->shownSize() == (GridSize{4, 12}));
        CHECK(std::count_if(e.first().grids->grids.begin(), e.first().grids->grids.end(), [](const auto& grid) { return grid.width == 16 && grid.height == 48; }) == 5);
        // One pixel of the brush is a quarter of the front wide.
        e.view->clearSelectedSkin();
        e.view->showGuides(false);
        e.view->paint = red;
        e.click(e.view->onScreen({0.3, 0.54, -0.5}));
        CHECK(alike(colorSeen(e.first(), {0.26, 0.5 + 0.01, -0.5}, {0, 0, -1}), red) && alike(colorSeen(e.first(), {0.49, 0.5 + 0.08, -0.5}, {0, 0, -1}), red));
        CHECK(alike(colorSeen(e.first(), {0.24, 0.5 + 0.01, -0.5}, {0, 0, -1}), before.color));
        // An inventory picture has whole pixels, here 24 of them.
        e.view->setSize({24, 24});
        CHECK(inventoryPicture(e.editor.model()).width == 24);

        Editing smooth({"", {shape("Ball")}});
        smooth.view->paintSkins(true);
        CHECK(!smooth.view->anySize());
        smooth.view->setSize({100, 50}); // not a grid
        CHECK(!smooth.first().skin && !smooth.first().grids);
        smooth.view->chooseSkinTool(SkinTool::grid);
        smooth.view->setSize({6, 3});
        CHECK(smooth.view->anySize() && smooth.view->shownSize() == (GridSize{6, 3}) && !smooth.first().grids);
    });

    test("an empty scene takes every key and click", [] {
        Editing e({});
        const std::vector<std::string> keys{"g", "r", "s", "e", "i", "a", "b", "x", "delete", "d", "t", "tab", "1", "2", "3", "num1", "num5", "period", "numperiod", "home", "escape", "enter"};
        for (const bool skins : {false, true}) {
            e.view->paintSkins(skins);
            for (const auto& key : keys) {
                for (const bool shift : {false, true}) static_cast<void>(e.view->key(key, shift, false, false));
                e.view->cancel();
                e.drag({200, 150, 1}, {240, 170, 1});
            }
            e.view->clearSelectedSkin();
            e.view->setSize({8, 8});
            e.view->removeGrid();
            CHECK(!e.view->insertGrids() && !e.view->anySize());
        }
        e.view->paintSkins(false);
        e.view->editShape(true);
        for (const Action action : {Action::extrude, Action::inset, Action::loopCut}) e.view->begin(action, true);
        e.view->subdivideSelected();
        e.view->removeSelected();
        e.view->showBeside({"", {cube()}});
        e.view->showAlone();
        CHECK(e.editor.model().parts.empty() && !e.editor.changed());
        e.editor.add();
        e.view->refresh();
        e.view->frame();
        CHECK(e.editor.model().parts.size() == 1 && e.editor.selected() == 0);
        e.editor.undo();
        e.view->refresh();
        CHECK(e.editor.model().parts.empty() && !e.editor.changed());
    });

    test("a right click opens a menu, and a right drag turns the view", [] {
        ModelPart other = cube();
        other.position.x = 2;
        Editing e({"", {cube(), other}});
        int menus = 0;
        e.view->onMenu = [&](int, int) { ++menus; };
        const auto right = [&](Vec3 from, Vec3 to) {
            const auto x = [](Vec3 v) { return static_cast<int>(v.x); };
            const auto y = [](Vec3 v) { return static_cast<int>(v.y); };
            e.kernel.messages().publish(MouseButtonChanged{MouseButton::right, true, x(from), y(from)});
            e.kernel.messages().publish(MouseMoved{x(to), y(to)});
            e.kernel.messages().publish(MouseButtonChanged{MouseButton::right, false, x(to), y(to)});
        };
        const Vec3 one = e.view->onScreen({0, 0.5, -0.5}), two = e.view->onScreen({2, 0.5, -0.5}), nothing{3, 3, 0};
        // It selects what is under it, keeps a selection that is under it, and keeps everything on empty space.
        right(two, two);
        CHECK(menus == 1 && e.editor.selected() == 1 && e.view->orbit().across == 0);
        e.view->selectAll();
        right(one, one);
        CHECK(menus == 2 && e.editor.selection().size() == 2);
        right(nothing, nothing);
        CHECK(menus == 3 && e.editor.selection().size() == 2);
        // Turning the view does not open it, and neither does cancelling a move.
        right(one, {one.x + 40, one.y, 0});
        CHECK(menus == 3 && e.view->orbit().across != 0);
        e.view->turnTo(0, 0);
        CHECK(e.view->key("g", false, false, false));
        right(one, one);
        CHECK(menus == 3 && !e.view->busy() && !e.editor.changed());
        // On a shape it selects the face.
        e.editor.select(0);
        e.view->editShape(true);
        e.view->selectNone();
        right(one, one);
        CHECK(menus == 4 && e.view->elementsSelected() == 1);
        e.view->editShape(false);
        // On a skin, the menu can fill and pick right there. The brush stays chosen.
        e.view->paintSkins(true);
        right(two, two);
        CHECK(menus == 5 && e.editor.selected() == 1 && !e.editor.changed());
        e.view->paint = red;
        e.view->useSkinTool(SkinTool::fill, static_cast<int>(two.x), static_cast<int>(two.y));
        CHECK(e.view->skinTool == SkinTool::brush && e.editor.changed());
        CHECK(alike(colorSeen(e.editor.model().parts[1], {2, 0.5, -0.5}, {0, 0, -1}), red));
        e.view->paint = blue;
        e.view->useSkinTool(SkinTool::pick, static_cast<int>(two.x), static_cast<int>(two.y));
        CHECK(alike(e.view->paint, red) && e.view->skinTool == SkinTool::brush);
        e.view->useSkinTool(SkinTool::fill, 3, 3); // nothing there
        CHECK(!e.view->painting());
    });

    test("glowing paint is painted, erased, filled, picked and undone", [] {
        Editing e({"", {cube()}});
        e.view->paintSkins(true);
        const Vec3 middle = e.view->onScreen({0.03, 0.53, -0.5});
        e.view->paint = red;
        e.view->glow = Glow::up;
        e.click(middle);
        const Pixel spot = pixelAt(e.first(), 0, {0.03, 0.53, -0.5}, 16);
        const auto glowing = [&] {
            int count = 0;
            if (e.first().skin) for (const Glow glow : e.first().skin->glow) count += glow != Glow::none;
            return count;
        };
        CHECK(glowing() == 1);
        auto lights = lightsOf(e.editor.model(), {});
        CHECK(lights.size() == 1 && lights[0].towards == std::optional(Vec3{0, 1, 0}) && alike(lights[0].color, red));
        CHECK(std::abs(lights[0].position.x) < 0.04 && std::abs(lights[0].position.y - 0.5) < 0.04 && lights[0].position.z < -0.5);
        static_cast<void>(spot);
        // The same color without glow takes only the glow away. That can be undone.
        e.view->glow = Glow::none;
        e.click(middle);
        CHECK(glowing() == 0 && painted(*e.first().skin) == 1);
        e.editor.undo();
        CHECK(glowing() == 1);
        e.view->chooseSkinTool(SkinTool::pick);
        e.click(middle);
        CHECK(e.view->glow == Glow::up);
        e.view->chooseSkinTool(SkinTool::erase);
        e.click(middle);
        CHECK(glowing() == 0 && painted(*e.first().skin) == 0);
        e.view->glow = Glow::out;
        e.view->chooseSkinTool(SkinTool::fill);
        e.click(middle);
        CHECK(glowing() == 256);
        lights = lightsOf(e.editor.model(), {});
        CHECK(lights.size() == 1 && close(*lights[0].towards, {0, 0, -1}) && close(lights[0].position, {0, 0.5, -0.52}));
        // How strong it is and how far it goes belong to the part.
        e.view->setGlowLight(2.5, 12);
        lights = lightsOf(e.editor.model(), {});
        CHECK(lights[0].strength == 2.5 && lights[0].reach == 12);
        e.editor.undo();
        CHECK(e.first().glowReach == 8);
        // In the dark only what glows is seen.
        e.view->paintSkins(false);
        const Rgba day = e.seen({-0.3, 0.3, -0.5});
        e.view->showDark(true);
        CHECK(day[0] == 255 && e.seen({-0.3, 0.3, -0.5})[0] == 255);
        CHECK(e.view->darkShown());
        e.view->setGlowLight(1, 8);
        e.view->clearSelectedSkin();
        CHECK(glowing() == 0 && e.seen({-0.3, 0.3, -0.5})[0] < 100);
    });

    test("layers of paint lie on each other and stay apart", [&] {
        Editing e({"", {cube()}});
        e.view->paintSkins(true);
        const Vec3 middle = e.view->onScreen({0.03, 0.53, -0.5});
        const auto seen = [&] { return colorAt(e.first(), pixelAt(e.first(), 0, {0.03, 0.53, -0.5}, 16)); };
        e.view->paint = red;
        e.view->chooseSkinTool(SkinTool::fill);
        e.click(middle);
        CHECK(e.first().layers.empty() && layerCount(e.first()) == 1);
        e.view->newLayer();
        CHECK(e.view->layer() == 1 && layerCount(e.first()) == 2 && alike(seen(), red));
        e.view->paint = blue;
        e.view->chooseSkinTool(SkinTool::brush);
        e.click(middle);
        CHECK(alike(seen(), blue) && painted(*e.first().layers[1].skin) == 1 && painted(*e.first().layers[0].skin) == 256);
        // Thinner, hidden, and back again.
        e.view->setThisLayer("mark", true, 0.5);
        CHECK(alike(seen(), {0.5f, 0, 0.5f}) && e.first().layers[1].name == "mark");
        e.view->setThisLayer("mark", false, 1);
        CHECK(alike(seen(), red));
        e.click(middle); // nothing to see there, so nothing is painted
        CHECK(!e.view->busy() && !e.view->painting() && painted(*e.first().layers[1].skin) == 1 && e.view->status().find("hidden") != std::string::npos);
        e.editor.undo();
        CHECK(e.first().layers[1].shown);
        e.view->setThisLayer("mark", true, 1);
        // The eraser shows what is under it.
        e.view->chooseSkinTool(SkinTool::erase);
        e.click(middle);
        CHECK(alike(seen(), red));
        e.editor.undo();
        CHECK(alike(seen(), blue));
        e.view->moveThisLayer(-1);
        CHECK(e.view->layer() == 0 && e.first().layers[0].name == "mark" && alike(seen(), red));
        e.view->moveThisLayer(1);
        CHECK(alike(seen(), blue));

        // In files, along with changes from another program.
        fs::remove_all(work);
        ModelPart ball = shape("Ball");
        ball.name = "ball";
        ball = withGrid(ball, {0}, {8, 5});
        addLayer(ball, 0, "spots");
        PaintLayer spots = layerOf(ball, 1);
        Image dots = *spots.gridSkin;
        put(dots, 2, 3, {9, 8, 7, 100});
        dots.setGlow(static_cast<std::size_t>(3 * dots.width + 2), Glow::out);
        dots.setSurface(static_cast<std::size_t>(3 * dots.width + 2), {10, 20, -30});
        spots.gridSkin = std::make_shared<const Image>(dots);
        spots.strength = 0.25;
        setLayer(ball, 1, spots);
        Model model{"", {e.first(), ball}};
        const fs::path path = work / "layers.txt";
        saveModel(model, path);
        Model back = loadModel(path, "layers.txt");
        CHECK(writeModel(back) == writeModel(model) && back.parts[0].layers.size() == 2 && back.parts[1].layers.size() == 2);
        CHECK(back.parts[0].skin->pixels == model.parts[0].skin->pixels && back.parts[0].layers[1].skin->pixels == model.parts[0].layers[1].skin->pixels);
        const Image& kept = *back.parts[1].layers[1].gridSkin;
        const auto spot = static_cast<std::size_t>(3 * kept.width + 2);
        CHECK(kept.pixels == dots.pixels && kept.glowAt(spot) == Glow::out && kept.surfaceAt(spot) == (Surface{10, 20, -30}));
        Image outside = readImage(pictureOf(path));
        put(outside, 0, 0, {1, 2, 3, 255});
        writeImage(outside, pictureOf(path));
        back = loadModel(path, "layers.txt");
        CHECK(back.parts[0].layers.size() == 3 && back.parts[0].layers[2].name == "Changed outside" && painted(*back.parts[0].layers[2].skin) == 1 && at(*back.parts[0].skin, 0, 0) == (Rgba{1, 2, 3, 255}));
        fs::remove_all(work);

        // Other sizes, shapes and sides keep every layer.
        const auto looks = [&](const ModelPart& part) { return alike(colorSeen(part, {0.03, 0.53, -0.5}, {0, 0, -1}), blue) && alike(colorSeen(part, {0.3, 0.9, -0.5}, {0, 0, -1}), red); };
        e.view->setSize({32, 32});
        CHECK(looks(e.first()) && e.first().layers[1].skin->width == 96);
        e.view->setSize({16, 24});
        CHECK(!isCuboid(e.first()) && looks(e.first()) && layerCount(e.first()) == 2 && painted(*e.first().layers[1].gridSkin) > 0);
        const ModelPart cut = withMesh(e.first(), subdivide(meshOf(e.first()), {0}).mesh);
        CHECK(looks(cut) && cut.layers.size() == 2 && cut.layers[0].gridSkin->pixels != cut.layers[1].gridSkin->pixels);
        e.editor.select(0);
        e.editor.mirror();
        CHECK(e.editor.model().parts[1].layers.size() == 2 && alike(colorSeen(e.editor.model().parts[1], {-0.03, 0.53, -0.5}, {0, 0, -1}), blue));

        // Into one again.
        e.editor.select(0);
        e.view->chooseLayer(1);
        e.view->copyThisLayer();
        CHECK(layerCount(e.first()) == 3 && e.view->layer() == 2);
        e.view->removeThisLayer();
        e.view->mergeThisLayer();
        CHECK(layerCount(e.first()) == 1 && looks(e.first()));
        e.view->clearSelectedSkin();
        CHECK(painted(*e.first().gridSkin) == 0);
    });

    test("paint has a material, a height and a pattern", [&] {
        Editing e({"", {cube()}});
        e.view->paintSkins(true);
        const Vec3 middle = e.view->onScreen({0.03, 0.53, -0.5});
        const Pixel spot = pixelAt(e.first(), 0, {0.03, 0.53, -0.5}, 16);
        e.view->paint = {0.8f, 0.6f, 0.2f};
        e.view->chooseSkinTool(SkinTool::fill);
        e.click(middle);
        e.view->paintSkins(false);
        const Rgba plain = e.seen({0.2, 0.7, -0.5});
        e.view->paintSkins(true);
        e.view->surface = {230, 255, 110};
        e.click(middle);
        CHECK(surfaceAt(e.first(), spot) == (Surface{230, 255, 110}));
        e.view->paintSkins(false);
        CHECK(e.seen({0.2, 0.7, -0.5}) != plain);
        e.view->paintSkins(true);
        const Model back = parseModel(writeModel(e.editor.model()), "a.txt", std::make_unique<const Image>(skinsOf(e.editor.model())).get());
        CHECK(back.parts[0].skin->surface == e.first().skin->surface);
        e.view->surface = {};
        e.view->chooseSkinTool(SkinTool::pick);
        e.click(middle);
        CHECK(e.view->surface == (Surface{230, 255, 110}));
        e.view->surface = {};
        e.click(middle);
        CHECK(surfaceAt(e.first(), spot) == Surface{} && surfaceAt(e.first(), {spot.x + 2, spot.y}) == (Surface{230, 255, 110}));

        // Every pattern has more than one shade, and is the same each time.
        for (int i = 1; i < patternCount; ++i) {
            std::set<std::array<float, 3>> shades;
            for (int y = -8; y < 8; ++y) {
                for (int x = -8; x < 8; ++x) {
                    const Color one = patterned(static_cast<Pattern>(i), {0.8f, 0.6f, 0.2f}, x, y), again = patterned(static_cast<Pattern>(i), {0.8f, 0.6f, 0.2f}, x, y);
                    CHECK(one.red == again.red);
                    shades.insert({one.red, one.green, one.blue});
                }
            }
            CHECK(shades.size() > 1);
        }
        e.view->pattern = Pattern::checks;
        e.view->chooseSkinTool(SkinTool::fill);
        e.view->clearSelectedSkin();
        e.click(middle);
        CHECK(at(*e.first().skin, 0, 0) != at(*e.first().skin, 4, 0) && at(*e.first().skin, 0, 0) == at(*e.first().skin, 4, 4) && painted(*e.first().skin) == 256);
    });

    test("a stamp is put on a face with a grid", [] {
        Editing e({"", {cube(), shape("Ball")}});
        ModelPart ball = e.editor.model().parts[1];
        ball.position.x = 5;
        e.editor.select(1);
        e.editor.change(ball);
        e.view->paintSkins(true);
        e.view->chooseSkinTool(SkinTool::stamp);
        const Vec3 middle = e.view->onScreen({0.03, 0.53, -0.5});
        e.click(middle);
        CHECK(!e.first().skin && e.view->status().find("Choose a stamp") != std::string::npos);
        Image stamp{3, 2, std::vector<std::uint8_t>(24)};
        put(stamp, 0, 0, {255, 0, 0, 255});
        put(stamp, 2, 1, {0, 0, 255, 255});
        e.view->stamp = stamp;
        e.click(middle);
        const Pixel spot = pixelAt(e.first(), 0, {0.03, 0.53, -0.5}, 16);
        CHECK(painted(*e.first().skin) == 2 && at(*e.first().skin, spot.x - 1, spot.y - 1) == (Rgba{255, 0, 0, 255}) && at(*e.first().skin, spot.x + 1, spot.y) == (Rgba{0, 0, 255, 255}));
        // At the edge the rest is left out.
        Image picture = clearSkin(cube(), 16);
        stampOn(picture, {0, 0, 16, 16}, {15, 0}, stamp);
        CHECK(painted(picture) == 0);
        stampOn(picture, {0, 0, 16, 16}, {15, 1}, stamp);
        CHECK(painted(picture) == 1);
    });

    test("each glowing color gives its own light", [] {
        ModelPart part = cube();
        Image skin = clearSkin(part, 16);
        const auto paint = [&](int x, int y, Rgba color) {
            put(skin, x, y, color);
            skin.setGlow(static_cast<std::size_t>(y * 48 + x), Glow::around);
        };
        const auto lights = [&] {
            part.skin = std::make_shared<const Image>(skin);
            return lightsOf({"", {part}}, {});
        };
        paint(2, 8, {255, 0, 0, 255});
        paint(3, 8, {140, 10, 0, 255}); // a shaded pixel of the same lamp
        paint(13, 8, {0, 0, 255, 255});
        auto found = lights();
        CHECK(found.size() == 2);
        CHECK(found[0].color.red > 0.7f && found[0].color.blue == 0 && found[0].position.x < -0.2);
        CHECK(alike(found[1].color, blue) && found[1].position.x > 0.2);
        // A cell in the middle of others keeps its color too.
        for (int x = 0; x < 16; ++x) paint(x, 3, {255, 200, 0, 255});
        paint(7, 3, {0, 255, 0, 255});
        found = lights();
        CHECK(found.size() == 4);
        CHECK(std::any_of(found.begin(), found.end(), [](const Light& light) { return alike(light.color, {0, 1, 0}); }));
        // There is a limit, and nothing is lost to it.
        for (int i = 0; i < 27; ++i) paint(i % 16, 10 + i / 16, {i % 3 * 127, i / 3 % 3 * 127, i / 9 * 127, 255});
        CHECK(lights().size() == 8);
    });

    test("faces that match can be painted together", [] {
        // An arm and a leg of the same size, and a head.
        ModelPart arm = cube(), leg = cube(), head = cube();
        arm.size = {0.25, 0.75, 0.25}, leg.size = {0.25, 0.76, 0.25};
        arm.position.x = -1, leg.position.x = 1;
        const Model model{"", {arm, leg, head}};
        const FaceId front = [] { FaceId f = 0; while (sideOfFace(f) != Side::front) ++f; return f; }();
        CHECK(facesLike(model, 0, front, Together::no).size() == 1);
        CHECK(facesLike(model, 0, front, Together::part).size() == 4 && facesLike(model, 0, front, Together::model).size() == 8);
        CHECK(facesLike(model, 2, front, Together::model).size() == 6);
        CHECK(facesLike({"", {shape("Ball")}}, 0, 3, Together::model).empty());
        // Grids on a shape: the three walls of a wedge that are not squares only match their own kind.
        const ModelPart wedge = withSideGrids(cube(), {8, 24});
        CHECK(facesLike({"", {wedge}}, 0, 0, Together::part).size() == 6 && facesLike({"", {wedge, cube()}}, 0, 0, Together::model).size() == 6);

        Editing e({"", {cube()}});
        e.view->paintSkins(true);
        e.view->paint = red;
        e.view->together = Together::part;
        e.view->paintFlat({2, 3});
        e.view->paintFlat({5, 3});
        e.view->endStroke();
        for (int s = 0; s < 6; ++s) {
            for (int x = 2; x <= 5; ++x) CHECK(at(*e.first().skin, s % 3 * 16 + x, s / 3 * 16 + 3) == (Rgba{255, 0, 0, 255}));
        }
        CHECK(painted(*e.first().skin) == 24);
        e.view->skinTool = SkinTool::fill;
        e.view->paint = blue;
        e.view->paintFlat({0, 0});
        CHECK(painted(*e.first().skin) == 6 * 256 && at(*e.first().skin, 40, 20) == (Rgba{0, 0, 255, 255}));
        e.editor.undo(); // all of it in one step
        CHECK(painted(*e.first().skin) == 24);
        // On the model as well, with grids.
        Editing g({"", {withSideGrids(cube(), {4, 6})}});
        g.view->paintSkins(true);
        g.view->paint = red;
        g.view->together = Together::model;
        g.click(g.view->onScreen({0.05, 0.55, -0.5}));
        const auto& part = g.first();
        for (const auto& grid : part.grids->grids) {
            CHECK(painted(cutOut(*part.gridSkin, grid)) == 1);
            CHECK(cutOut(*part.gridSkin, grid).pixels == cutOut(*part.gridSkin, part.grids->grids[0]).pixels);
        }
    });

    test("the paint of a face can be copied to others", [] {
        ModelPart small = marked(8), ball = shape("Wedge");
        small.position.x = 2, ball.position.x = 4;
        small.skin.reset();
        ModelPart from = marked();
        Image skin = *from.skin;
        skin.setGlow(5, Glow::up);
        from.skin = std::make_shared<const Image>(skin);
        Editing e({"", {from, small, ball}});
        e.view->paintSkins(true);
        const auto side = [&](std::size_t part, int s, int wide) { return cutOut(*e.editor.model().parts.at(part).skin, {s % 3 * wide, s / 3 * wide, wide, wide}); };
        CHECK(!e.view->canPaste() && !e.view->copyFace() && !e.view->pasteFace());
        const Image front = side(0, 0, 16);
        e.view->pointAtFlat({3, 3});
        CHECK(e.view->key("c", false, true, false) && e.view->canPaste());
        CHECK(e.view->status().find("Copied cube front, 16 x 16") == 0);
        e.view->pointAtFlat({40, 20}); // right
        CHECK(e.view->key("v", false, true, false));
        CHECK(side(0, 5, 16).pixels == front.pixels && side(0, 5, 16).glowAt(5) == Glow::up && side(0, 4, 16).pixels != front.pixels);
        e.editor.undo();
        CHECK(side(0, 5, 16).pixels != front.pixels);
        // To another part, by pointing at the model. A shape gets a grid for it.
        const auto point = [&](Vec3 at) { const Vec3 on = e.view->onScreen(at); e.view->pointAt(static_cast<int>(on.x), static_cast<int>(on.y)); };
        point({2.05, 0.55, -0.5});
        CHECK(e.view->pasteFace() && side(1, 0, 16).pixels == front.pixels);
        e.view->turnTo(180, 0);
        e.view->frame();
        point({4.05, 0.3, 0.5});
        CHECK(e.view->pasteFace());
        const ModelPart& shaped = e.editor.model().parts[2];
        CHECK(shaped.grids && shaped.grids->grids.size() == 1 && cutOut(*shaped.gridSkin, shaped.grids->grids[0]).pixels == front.pixels);
        // Onto all sides at once.
        e.editor.select(0);
        e.view->pointAtFlat({3, 3});
        CHECK(e.view->copyFaceToMatching());
        for (int s = 0; s < 6; ++s) CHECK(side(0, s, 16).pixels == front.pixels);
        CHECK(painted(*e.editor.model().parts[1].skin) == 256); // only that part
        // Fewer pixels: each takes the one in its middle.
        Image half = clearSkin(cube(), 8);
        putOver(half, {8, 0, 8, 8}, front);
        CHECK(at(half, 8, 0) == (Rgba{255, 255, 255, 255}) && at(half, 9, 1) == (Rgba{255, 255, 255, 255}) && at(half, 10, 2) == (Rgba{20, 100, 200, 255}) && at(half, 0, 0)[3] == 0);
    });

    test("lines and boxes can be painted, and faces turned and flipped", [] {
        Editing e({"", {cube()}});
        e.view->paintSkins(true);
        const auto drawn = [&](PaintShape shape, Pixel from, Pixel over, Pixel to) {
            e.view->paintShape = shape;
            e.view->paintFlat(from);
            e.view->paintFlat(over); // which leaves nothing behind
            e.view->paintFlat(to);
            e.view->endStroke();
            const std::size_t count = painted(*e.first().skin);
            e.editor.undo();
            CHECK(!e.first().skin);
            return count;
        };
        CHECK(drawn(PaintShape::line, {1, 1}, {9, 15}, {8, 1}) == 8);
        CHECK(drawn(PaintShape::box, {1, 1}, {15, 15}, {5, 4}) == 14);
        CHECK(drawn(PaintShape::filledBox, {5, 4}, {0, 0}, {1, 1}) == 20);
        CHECK(drawn(PaintShape::line, {1, 1}, {1, 2}, {40, 1}) == 15); // stays on its face
        // On the model, and on both sides of it.
        e.view->paintShape = PaintShape::filledBox;
        e.view->bothSides = true;
        const Vec3 a = e.view->onScreen({-0.47, 0.97, -0.5}), b = e.view->onScreen({-0.35, 0.91, -0.5});
        e.kernel.messages().publish(MouseButtonChanged{MouseButton::left, true, static_cast<int>(a.x), static_cast<int>(a.y)});
        e.kernel.messages().publish(MouseButtonChanged{MouseButton::left, false, static_cast<int>(b.x), static_cast<int>(b.y)});
        CHECK(painted(*e.first().skin) == 12);
        e.view->bothSides = false;
        // A quarter turn four times is the same again.
        e.view->paintFlat({2, 5});
        e.view->paintFlat({6, 5});
        e.view->endStroke();
        const auto front = [&] { return cutOut(*e.first().skin, {0, 0, 16, 16}).pixels; };
        const auto before = front();
        e.view->pointAtFlat({3, 3});
        CHECK(e.view->key("r", false, false, false) && front() != before);
        CHECK(front() == quarterTurned({16, 16, before}).pixels);
        for (int i = 0; i < 3; ++i) CHECK(e.view->turnFace());
        CHECK(front() == before);
        CHECK(e.view->flipFace(false) && front() != before && e.view->flipFace(false) && front() == before);
        CHECK(e.view->flipFace(true) && front() != before);
        const Image two{2, 1, {1, 1, 1, 1, 2, 2, 2, 2}};
        CHECK(quarterTurned(two).height == 2 && quarterTurned(two).pixels == two.pixels && flipped(two, false).pixels[0] == 2);
    });

    test("painting both sides turns left and right around", [] {
        Editing e({"", {cube()}});
        e.view->paintSkins(true);
        e.view->bothSides = true;
        e.view->glow = Glow::left;
        e.click(e.view->onScreen({-0.3, 0.5, -0.5}));
        const auto lights = lightsOf(e.editor.model(), {});
        CHECK(lights.size() == 2);
        for (const auto& light : lights) CHECK(light.towards->x * light.position.x > 0); // both away from the middle
    });

    test("glow stays with the pixels in files, grids and other sizes", [&] {
        ModelPart part = marked();
        Image skin = *part.skin;
        for (int i = 1; i <= 8; ++i) skin.setGlow(static_cast<std::size_t>(48 * 3 + i), static_cast<Glow>(i));
        part.skin = std::make_shared<const Image>(skin);
        part.glowStrength = 3, part.glowReach = 5.5;
        ModelPart gridded = withGrid(shape("Wedge"), {0}, {4, 6}), plain = marked(8);
        gridded.position.x = 2, plain.position.x = 4;
        Image pixels = *gridded.gridSkin;
        put(pixels, 1, 2, {255, 0, 0, 255});
        pixels.setGlow(static_cast<std::size_t>(2 * pixels.width + 1), Glow::out);
        gridded.gridSkin = std::make_shared<const Image>(pixels);
        saveModel({"", {part, gridded, plain}}, work / "glow.txt");
        const Model back = loadModel(work / "glow.txt", "glow.txt");
        CHECK(back.parts[0].skin->glow == skin.glow && back.parts[0].skin->pixels == skin.pixels);
        CHECK(back.parts[0].glowStrength == 3 && back.parts[0].glowReach == 5.5 && back.parts[1].glowReach == 8);
        CHECK(back.parts[1].gridSkin->glow == pixels.glow && back.parts[2].skin->glow.empty() && back.parts[2].skin->pixels == plain.skin->pixels);
        const auto lights = lightsOf(back, {});
        CHECK(lights.size() == 9); // eight kinds, and the grid
        CHECK(lights.back().position.x > 1 && lights.back().towards && lights.back().color.red > 0.99f);
        // Each pixel becomes four, or keeps its glow when its side turns into a grid.
        const Image larger = withDetail(part, 32);
        CHECK(larger.glowAt(static_cast<std::size_t>(96 * 6 + 2)) == Glow::around && larger.glowAt(static_cast<std::size_t>(96 * 7 + 17)) == Glow::back);
        int moved = 0;
        const ModelPart sized = withSideGrids(part, {16, 24});
        for (const Glow glow : sized.gridSkin ? sized.gridSkin->glow : sized.skin->glow) moved += glow != Glow::none;
        CHECK(moved >= 8);
    });

    test("blocks with glowing paint give light, unless they are covered", [] {
        const auto kind = [](Glow glow, std::set<int> sides) {
            ModelPart part = marked();
            Image skin = *part.skin;
            for (const int s : sides) for (int y = 0; y < 16; ++y) for (int x = 0; x < 16; ++x) {
                put(skin, s % 3 * 16 + x, s / 3 * 16 + y, {255, 200, 0, 255});
                skin.setGlow(static_cast<std::size_t>((s / 3 * 16 + y) * 48 + s % 3 * 16 + x), glow);
            }
            part.skin = std::make_shared<const Image>(skin);
            const Model model{"", {part}};
            return BlockKind{.name = "lamp", .parts = lookOf(model, {}).parts, .glow = lightsOf(model, {})};
        };
        auto kinds = std::make_shared<BlockKinds>();
        const BlockId around = kinds->add(kind(Glow::around, {0, 1, 4, 5})), top = kinds->add(kind(Glow::out, {2})), stone = kinds->add(plainBlock("stone", red));
        CHECK(kinds->anyLight() && !kinds->picture()->glow.empty());
        LandscapeSettings level;
        level.shape = "level";
        BlockGrid grid(kinds, makeLandscape(level), false);
        grid.set({2, 3, 4}, around);
        auto lights = grid.chunkLights({0, 0, 0});
        CHECK(lights.size() == 1 && !lights[0].towards && lights[0].clear > 0.5 && !lights[0].insideOwner);
        grid.set({2, 3, 4}, top);
        const Vec3 middle = lights[0].position;
        lights = grid.chunkLights({0, 0, 0});
        CHECK(lights.size() == 1 && lights[0].towards == std::optional(Vec3{0, 1, 0}) && close(geometry::minus(lights[0].position, middle), {0, 0.52, 0}));
        grid.set({2, 4, 4}, stone);
        CHECK(grid.chunkLights({0, 0, 0}).empty());
    });

    test("a 2D world shows the front of things", [] {
        Kernel kernel;
        kernel.add(makePlatform({.width = 300, .height = 300, .visible = false}));
        kernel.add(std::make_unique<WorldModule>(EnvironmentChoice{.environment = "2D"}));
        kernel.add(makeRendering());
        kernel.start();
        Scene& scene = kernel.get<World>().createScene("a");
        auto& rendering = kernel.get<Rendering>();
        rendering.show("a");
        const auto id = scene.add({});
        for (const bool bright : {false, true}) {
            Look look = lookOf({"", {marked()}}, {0, 0.5, 0});
            look.glow = bright;
            rendering.setLook("a", id, look);
            const Rgba middle = at(rendering.capture(), 150, 150);
            CHECK(middle[2] > middle[0] * 5 && middle[2] > middle[1] * 1.5); // blue is the front. The other sides have more red
        }
    });

    test("worlds of blocks share one picture for all skins", [] {
        BlockKinds kinds;
        const auto block = [](const std::string& name, int detail) { return BlockKind{name, lookOf({"", {marked(detail)}}, {}).parts}; };
        CHECK(!kinds.picture());
        kinds.add(block("a", 16));
        kinds.add(plainBlock("plain", red));
        kinds.add(block("b", 8));
        kinds.add(block("c", 64));
        for (int i = 0; i < 40; ++i) kinds.add(block("more " + std::to_string(i), i % 2 ? 32 : 16));
        const Image& all = *kinds.picture();
        CHECK(all.square == 8 && all.width % 8 == 0 && all.height % 8 == 0);
        for (BlockId id = 1; id <= kinds.count(); ++id) {
            for (const auto& face : kinds.faces(id)) {
                CHECK(face.skin.empty() == (id == 2));
                if (face.skin.empty()) continue;
                // Just inside the corner that is at the top left of the front.
                float left = 1e9f, top = 1e9f;
                for (const auto& p : face.skin) left = std::min(left, p.x), top = std::min(top, p.y);
                CHECK(at(all, static_cast<int>(left + 0.5f), static_cast<int>(top + 0.5f)) == (Rgba{255, 255, 255, 255}));
            }
            CHECK(kinds.covers(id, 0) && kinds.covers(id, 3));
        }
    });

    return failures == 0 ? 0 : 1;
}

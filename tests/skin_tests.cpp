#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>

#include "accursed/editor/viewport.hpp"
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

struct Editing {
    Kernel kernel;
    ModelEditor editor;
    std::unique_ptr<Viewport> view;
    explicit Editing(Model model) {
        kernel.add(makeWindowsPlatform({.width = 400, .height = 400, .visible = false}));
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
        const Image player = inventoryPicture(loadModel(root / "games/block-worlds/models/player/explorer.txt", "explorer"));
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
        // Extruding the top of a cube keeps the paint on every side.
        const ModelPart part = marked();
        const Mesh mesh = meshOf(part);
        std::set<FaceId> top;
        for (FaceId f = 0; f < 6; ++f) if (sideOfFace(f) == Side::top) top.insert(f);
        const auto colorAtPoint = [](const ModelPart& p, Vec3 point, Vec3 normal) { return colorAt(p, nearestPixel(p, point, normal)); };
        Changed pulled = extrudeFaces(mesh, top);
        const ModelPart flat = withMesh(part, pulled.mesh, true);
        CHECK(flat.skin && flat.skin->smooth && flat.skin->width >= 256);
        std::set<PointId> moving;
        for (const auto f : pulled.faces) moving.insert(pulled.mesh.faces.at(f).begin(), pulled.mesh.faces.at(f).end());
        for (const auto p : moving) pulled.mesh.points.at(p).y += 1;
        const ModelPart taller = withMesh(flat, pulled.mesh);
        CHECK(taller.skin == flat.skin);
        for (const double x : {-0.4, 0.0, 0.3}) {
            for (const double y : {0.1, 0.5, 0.9}) {
                const Color was = colorAtPoint(part, {x, y, -0.5}, {0, 0, -1}), now = colorAtPoint(taller, {x, y, -0.5}, {0, 0, -1});
                CHECK(std::abs(was.red - now.red) < 0.01 && std::abs(was.blue - now.blue) < 0.01);
            }
            const Color was = colorAtPoint(part, {x, 1, 0.1}, {0, 1, 0}), now = colorAtPoint(taller, {x, 2, 0.1}, {0, 1, 0});
            CHECK(std::abs(was.red - now.red) < 0.01 && std::abs(was.blue - now.blue) < 0.01);
        }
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

// Made by AI
#include "accursed/project/model.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <sstream>
#include <tuple>
#include <utility>

#include "accursed/project/face_grids.hpp"
#include "accursed/project/joints.hpp"
#include "accursed/project/paint_layers.hpp"
#include "accursed/rendering/image_file.hpp"
#include "accursed/world/geometry.hpp"

namespace accursed {

namespace {

using namespace geometry;

// Short, and without endings such as 0.300000000004.
std::string number(double value) {
    char text[64];
    std::snprintf(text, sizeof(text), "%.5f", value);
    std::string result = text;
    result.erase(result.find_last_not_of('0') + 1);
    if (result.back() == '.') result.pop_back();
    return result == "-0" ? "0" : result;
}

std::string numbers(double x, double y, double z) { return number(x) + ", " + number(y) + ", " + number(z); }

constexpr std::array<const char*, 3> holds{"stiff", "springy", "loose"}; // in the order of Hold
constexpr int mostPixels = 8192; // of a picture, each way
constexpr std::size_t mostPoints = 50000;

// "0, 1, 2; 3, 4, 5" becomes two groups of numbers.
std::vector<std::vector<double>> groups(const Setting& setting) {
    std::vector<std::vector<double>> result(1);
    const char* at = setting.value.data();
    const char* end = at + setting.value.size();
    const auto skipSpaces = [&] { while (at != end && (*at == ' ' || *at == '\t')) ++at; };
    for (;;) {
        skipSpaces();
        double value = 0;
        const auto read = std::from_chars(at, end, value);
        at = read.ptr;
        skipSpaces();
        const bool more = at != end;
        if (read.ec != std::errc{} || std::abs(value) > 1e6 || !std::isfinite(value) || (more && *at != ',' && *at != ';')) {
            throw ProjectError(setting.file, setting.line, "'" + setting.key + "' should be numbers such as 0, 1, 2; 3, 4, 5");
        }
        result.back().push_back(value);
        if (!more) return result;
        if (*at++ == ';') result.emplace_back();
    }
}
std::shared_ptr<const Mesh> readMesh(Fields& fields) {
    const auto* points = fields.find("points");
    const auto* faces = fields.find("faces");
    if (!points && !faces) return nullptr;
    const Setting& either = points ? *points : *faces;
    if (!points || !faces) throw ProjectError(either.file, either.line, "A shape needs both points and faces");
    Mesh mesh;
    for (const auto& group : groups(*points)) {
        if (group.size() != 3) throw ProjectError(points->file, points->line, "Each point needs three numbers");
        mesh.points.push_back({group[0], group[1], group[2]});
    }
    if (mesh.points.size() > mostPoints) throw ProjectError(points->file, points->line, "That is more than 50000 points");
    for (const auto& group : groups(*faces)) {
        Mesh::Face face;
        for (const double id : group) {
            if (id < 0 || id != std::floor(id) || id >= static_cast<double>(mesh.points.size())) {
                throw ProjectError(faces->file, faces->line, "A face uses point " + number(id) + ", which does not exist. The first point is 0");
            }
            face.push_back(static_cast<std::uint32_t>(id));
        }
        if (face.size() < 3) throw ProjectError(faces->file, faces->line, "Each face needs three or more points");
        mesh.faces.push_back(std::move(face));
    }
    return std::make_shared<const Mesh>(std::move(mesh));
}

void writeMesh(std::ostream& text, const Mesh& mesh) {
    text << "points = ";
    for (std::size_t i = 0; i < mesh.points.size(); ++i) {
        text << (i ? "; " : "") << numbers(mesh.points[i].x, mesh.points[i].y, mesh.points[i].z);
    }
    text << "\nfaces = ";
    for (std::size_t i = 0; i < mesh.faces.size(); ++i) {
        text << (i ? "; " : "");
        for (std::size_t j = 0; j < mesh.faces[i].size(); ++j) text << (j ? ", " : "") << mesh.faces[i][j];
    }
    text << "\n";
}

// "skin glow = 32" tells how many pixels below the colors their glow is, and "skin material = 64" the same for materials.
std::optional<int> readBelow(Fields& fields, const std::string& key) {
    const auto* setting = fields.find(key);
    if (!setting) return std::nullopt;
    const double value = fields.number(key, 0);
    if (value != std::floor(value) || value < 1 || value > mostPixels) throw ProjectError(setting->file, setting->line, "'" + key + "' should be a whole number from 1 to 8192");
    return static_cast<int>(value);
}

// Where the paint of a layer is, compared with the skin or the grids.
struct Shift {
    int x = 0, y = 0;
};

// Such as "layer 2 skin = 0, 128".
std::optional<Shift> readShift(Fields& fields, const std::string& key) {
    const auto* setting = fields.find(key);
    if (!setting) return std::nullopt;
    const Vec3 by = fields.vector(key, {});
    for (const double value : {by.x, by.y}) {
        if (value != std::floor(value) || std::abs(value) > mostPixels) throw ProjectError(setting->file, setting->line, "'" + key + "' needs two whole numbers, such as 0, 128");
    }
    return Shift{static_cast<int>(by.x), static_cast<int>(by.y)};
}

// Reads the glow and the materials of a picture whose colors are at left, top. what is how their settings start, such as "skin".
void readBesides(Fields& fields, const std::string& what, Image& picture, const Image& skins, int left, int top) {
    for (const bool glow : {true, false}) {
        const std::string key = what + (glow ? " glow" : " material");
        const auto below = readBelow(fields, key);
        if (!below) continue;
        if (top + *below + picture.height > skins.height) {
            const auto* setting = fields.find(key);
            throw ProjectError(setting->file, setting->line, "'" + key + "' does not fit in the picture");
        }
        if (glow) readGlow(picture, skins, left, top + *below);
        else readMaterial(picture, skins, left, top + *below);
    }
}

// "skin = 0, 32, 16" is where the skin starts in the picture, and its pixels for each side.
std::shared_ptr<const Image> readSkin(Fields& fields, const ModelPart& part, const Image* skins, Shift by = {}, const std::string& what = "skin") {
    const auto* setting = fields.find("skin");
    if (!setting) return nullptr;
    const Vec3 where = fields.vector("skin", {});
    const auto wrong = [&](const std::string& what) { return ProjectError(setting->file, setting->line, what); };
    for (const double value : {where.x, where.y, where.z}) {
        if (value != std::floor(value) || value < 0 || value > mostPixels) throw wrong("A skin needs three whole numbers, such as 0, 0, 16");
    }
    const int left = static_cast<int>(where.x) + by.x, top = static_cast<int>(where.y) + by.y, detail = static_cast<int>(where.z);
    if (detail < 1 || detail > 2048) throw wrong("A skin can have 1 to 2048 pixels");
    if (!skins) throw wrong("The skin needs a picture with the same name as the model, ending in .png");
    Image skin = clearSkin(part, detail);
    if (std::min(left, top) < 0 || left + skin.width > skins->width || top + skin.height > skins->height) {
        throw wrong("This skin does not fit in the picture, which is " + std::to_string(skins->width) + " x " + std::to_string(skins->height) + " pixels");
    }
    const std::size_t row = static_cast<std::size_t>(skin.width) * 4;
    for (int y = 0; y < skin.height; ++y) {
        std::copy_n(&skins->pixels[(static_cast<std::size_t>(top + y) * static_cast<std::size_t>(skins->width) + static_cast<std::size_t>(left)) * 4], row,
                    &skin.pixels[static_cast<std::size_t>(y) * row]);
    }
    readBesides(fields, what, skin, *skins, left, top);
    return std::make_shared<const Image>(std::move(skin));
}

// "grids = 0, 256, 16; 32, 256, 8, 24" is where each grid starts in the picture, and its pixels: one
// number for a square, or the width and the height.
// "grid faces = 4, 0, 0, 0, 1, 0, 1, 1, 0, 1" puts grid 0 on face 4. The rest is where each corner of
// the face is in the grid, from 0 to 1.
void readGrids(Fields& fields, ModelPart& part, const Image* skins, Shift by = {}, const std::string& what = "grid") {
    const auto* places = fields.find("grids");
    const auto* faces = fields.find("grid faces");
    if (!places && !faces) return;
    const Setting& either = places ? *places : *faces;
    if (!places || !faces) throw ProjectError(either.file, either.line, "Grids need both grids and grid faces");
    if (!part.mesh) throw ProjectError(either.file, either.line, "Only a part with points and faces can have grids");
    if (!skins) throw ProjectError(either.file, either.line, "Grids need a picture with the same name as the model, ending in .png");
    LooseGrids loose;
    loose.faces.resize(part.mesh->faces.size());
    for (const auto& group : groups(*places)) {
        const auto whole = [](double value) { return value >= 0 && value <= mostPixels && value == std::floor(value); };
        if (group.size() < 3 || group.size() > 4 || !std::all_of(group.begin(), group.end(), whole) || std::min(group[2], group.back()) < 1 || std::max(group[2], group.back()) > GridSize::most) {
            throw ProjectError(places->file, places->line, "Each grid needs whole numbers, such as 0, 0, 16 or 0, 0, 8, 24, and at most 256 pixels each way");
        }
        const int left = static_cast<int>(group[0]) + by.x, top = static_cast<int>(group[1]) + by.y, wide = static_cast<int>(group[2]), tall = static_cast<int>(group.back());
        if (std::min(left, top) < 0 || left + wide > skins->width || top + tall > skins->height) {
            throw ProjectError(places->file, places->line, "A grid does not fit in the picture, which is " + std::to_string(skins->width) + " x " + std::to_string(skins->height) + " pixels");
        }
        Image picture{wide, tall};
        for (int y = 0; y < tall; ++y) {
            const auto* from = &skins->pixels[(static_cast<std::size_t>(top + y) * static_cast<std::size_t>(skins->width) + static_cast<std::size_t>(left)) * 4];
            picture.pixels.insert(picture.pixels.end(), from, from + static_cast<std::ptrdiff_t>(wide) * 4);
        }
        readBesides(fields, what, picture, *skins, left, top);
        loose.pictures.push_back(std::move(picture));
    }
    for (const auto& group : groups(*faces)) {
        const auto wrong = [&](const std::string& what) { return ProjectError(faces->file, faces->line, what); };
        const auto index = [&](std::size_t at, std::size_t count) { return at < group.size() && group[at] >= 0 && group[at] == std::floor(group[at]) && group[at] < static_cast<double>(count); };
        if (!index(0, loose.faces.size())) throw wrong("Grid faces starts each group with the number of a face. The first face is 0");
        if (!index(1, loose.pictures.size())) throw wrong("Grid faces uses a grid that does not exist. The first grid is 0");
        const std::size_t face = static_cast<std::size_t>(group[0]), corners = part.mesh->faces[face].size();
        if (group.size() != 2 + corners * 2) throw wrong("Face " + number(group[0]) + " needs two numbers for each of its " + std::to_string(corners) + " corners");
        FaceGrids::Use use{static_cast<int>(group[1]), {}};
        for (std::size_t i = 2; i < group.size(); i += 2) {
            if (std::min(group[i], group[i + 1]) < 0 || std::max(group[i], group[i + 1]) > 1) throw wrong("The corners of grid faces are from 0 to 1");
            use.corners.push_back({static_cast<float>(group[i]), static_cast<float>(group[i + 1])});
        }
        loose.faces[face] = std::move(use);
    }
    setGrids(part, std::move(loose));
}

// "layer 1 = Base" and what goes with it, for each layer from the bottom.
void readLayers(Fields& fields, ModelPart& part, const Image* skins) {
    std::vector<PaintLayer> layers;
    for (std::size_t i = 1; i <= mostPaintLayers; ++i) {
        const std::string key = "layer " + std::to_string(i);
        const auto* setting = fields.find(key);
        if (!setting) break;
        PaintLayer layer{.name = fields.text(key, "")};
        layer.shown = fields.yes(key + " shown", true);
        layer.strength = fields.number(key + " strength", 1);
        if (!(layer.strength >= 0 && layer.strength <= 1)) throw ProjectError(setting->file, setting->line, "The strength of a layer goes from 0 to 1");
        if (const auto by = readShift(fields, key + " skin")) {
            if (!part.skin) throw ProjectError(setting->file, setting->line, "A layer can only have a skin when the part has one");
            layer.skin = readSkin(fields, part, skins, *by, key + " skin");
        }
        if (const auto by = readShift(fields, key + " grids")) {
            if (!part.gridSkin) throw ProjectError(setting->file, setting->line, "A layer can only have grids when the part has them");
            ModelPart own = part;
            readGrids(fields, own, skins, *by, key + " grids");
            layer.gridSkin = own.gridSkin;
        }
        layers.push_back(std::move(layer));
    }
    if (layers.empty()) return;
    const auto skin = part.skin, gridSkin = part.gridSkin;
    part.layers = std::move(layers);
    flatten(part);
    if (!part.skin) part.skin = skin; // no layer has any paint
    if (!part.gridSkin) part.gridSkin = gridSkin;
    keepPaint(part, skin, gridSkin);
}

// Where everything goes in the picture of a model: first the skins that are seen, one below the
// other, and then those of the layers, next to each other. Under each are its glow and its materials, if it has any.
struct Sheet {
    struct Place {
        std::shared_ptr<const Image> picture;
        int left = 0, top = 0;
        int glow = 0, material = 0; // how far below it, or 0
        [[nodiscard]] int height() const { return picture ? picture->height * (1 + (glow > 0) + (material > 0)) : 0; }
    };
    struct Part {
        Place skin, grids;
        std::vector<std::array<Place, 2>> layers; // the same two
    };
    std::vector<Part> parts;
    int width = 0, height = 0;

    explicit Sheet(const Model& model) {
        for (const auto& part : model.parts) {
            Part& places = parts.emplace_back();
            if (part.skin) places.skin = below(part.skin);
            if (part.mesh && part.grids && part.gridSkin) places.grids = below(part.gridSkin);
        }
        int left = 0, tallest = 0;
        const auto beside = [&](const std::shared_ptr<const Image>& picture) {
            Place place = placeOf(picture);
            if (left > 0 && left + picture->width > mostPixels) left = 0, height += std::exchange(tallest, 0);
            place.left = left;
            place.top = height;
            left += picture->width;
            width = std::max(width, left);
            tallest = std::max(tallest, place.height());
            return place;
        };
        for (std::size_t i = 0; i < parts.size(); ++i) {
            for (const auto& layer : model.parts[i].layers) {
                auto& places = parts[i].layers.emplace_back();
                if (layer.skin && parts[i].skin.picture) places[0] = beside(layer.skin);
                if (layer.gridSkin && parts[i].grids.picture) places[1] = beside(layer.gridSkin);
            }
        }
        height += tallest;
    }

private:
    [[nodiscard]] static Place placeOf(const std::shared_ptr<const Image>& picture) {
        Place place{picture};
        if (glows(picture)) place.glow = picture->height;
        if (hasMaterial(picture)) place.material = picture->height + place.glow;
        return place;
    }
    Place below(const std::shared_ptr<const Image>& picture) {
        Place place = placeOf(picture);
        place.top = height;
        height += place.height();
        width = std::max(width, picture->width);
        return place;
    }
};

// Such as "skin glow = 32".
void writeBesides(std::ostream& text, const std::string& what, const Sheet::Place& place) {
    if (place.glow > 0) text << what << " glow = " << place.glow << "\n";
    if (place.material > 0) text << what << " material = " << place.material << "\n";
}

void writeLayers(std::ostream& text, const std::vector<PaintLayer>& layers, const Sheet::Part& places) {
    for (std::size_t i = 0; i < layers.size(); ++i) {
        const std::string key = "layer " + std::to_string(i + 1);
        text << key << " = " << layers[i].name << "\n";
        if (!layers[i].shown) text << key << " shown = no\n";
        if (layers[i].strength != 1) text << key << " strength = " << number(layers[i].strength) << "\n";
        const auto write = [&](const std::string& what, const Sheet::Place& own, const Sheet::Place& seen) {
            if (!own.picture) return;
            text << key << what << " = " << own.left - seen.left << ", " << own.top - seen.top << "\n";
            writeBesides(text, key + what, own);
        };
        write(" skin", places.layers[i][0], places.skin);
        write(" grids", places.layers[i][1], places.grids);
    }
}

void writeGrids(std::ostream& text, const FaceGrids& grids, int top) {
    text << "grids = ";
    for (std::size_t i = 0; i < grids.grids.size(); ++i) {
        const PixelArea& area = grids.grids[i];
        text << (i ? "; " : "") << area.x << ", " << top + area.y << ", " << area.width;
        if (area.height != area.width) text << ", " << area.height;
    }
    text << "\ngrid faces = ";
    bool first = true;
    for (std::size_t f = 0; f < grids.faces.size(); ++f) {
        if (grids.faces[f].grid < 0) continue;
        text << (first ? "" : "; ") << f << ", " << grids.faces[f].grid;
        for (const auto& corner : grids.faces[f].corners) {
            text << ", " << number(std::clamp(corner.x, 0.0f, 1.0f)) << ", " << number(std::clamp(corner.y, 0.0f, 1.0f));
        }
        first = false;
    }
    text << "\n";
}

std::string code(const Color& color) {
    const auto part = [](float value) {
        return static_cast<unsigned>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255));
    };
    char text[8];
    std::snprintf(text, sizeof(text), "#%02X%02X%02X", part(color.red), part(color.green), part(color.blue));
    return text;
}

} // namespace

std::string toText(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return {text.begin(), text.end()};
}

std::filesystem::path toPath(const std::string& text) { return std::u8string(text.begin(), text.end()); }

Model scaled(Model model, double amount) {
    for (auto& piece : model.parts) {
        piece.position = times(piece.position, amount);
        piece.size = times(piece.size, amount);
        if (piece.joint) piece.joint = times(*piece.joint, amount);
    }
    return model;
}

bool hasPhysics(const Model& model) {
    return std::any_of(model.parts.begin(), model.parts.end(), [](const ModelPart& part) { return !part.substance.still(); });
}

Bounds boundsOf(const Model& model) {
    Bounds bounds;
    bool first = true;
    for (const auto& piece : model.parts) {
        const Rotation turned = rotation(piece.turn);
        if (piece.mesh) {
            for (const auto& own : piece.mesh->points) {
                const Vec3 at = plus(piece.position, apply(turned, {own.x * piece.size.x, own.y * piece.size.y, own.z * piece.size.z}));
                for (int d = 0; d < 3; ++d) {
                    part(bounds.low, d) = first ? part(at, d) : std::min(part(bounds.low, d), part(at, d));
                    part(bounds.high, d) = first ? part(at, d) : std::max(part(bounds.high, d), part(at, d));
                }
                first = false;
            }
            continue;
        }
        for (int direction = 0; direction < 3; ++direction) {
            const double reach = (std::abs(part(turned.x, direction)) * piece.size.x +
                                  std::abs(part(turned.y, direction)) * piece.size.y +
                                  std::abs(part(turned.z, direction)) * piece.size.z) / 2;
            const double low = part(piece.position, direction) - reach, high = part(piece.position, direction) + reach;
            double& lowest = part(bounds.low, direction);
            double& highest = part(bounds.high, direction);
            lowest = first ? low : std::min(lowest, low);
            highest = first ? high : std::max(highest, high);
        }
        first = false;
    }
    return bounds;
}

// Physics paint in a file is whole numbers, and "40x12" is 12 times 40 in a row.
static void readPaint(Fields& fields, Substance& substance) {
    const auto *softness = fields.find("painted softness"), *wobble = fields.find("painted wobble");
    if (!softness && !wobble) return;
    auto paint = std::make_shared<SoftPaint>();
    paint->softness.fill(static_cast<float>(substance.softness));
    paint->jiggle.fill(static_cast<float>(substance.wobble));
    for (const auto& [setting, key, values] : {std::tuple{softness, "painted softness", &paint->softness}, {wobble, "painted wobble", &paint->jiggle}}) {
        if (!setting) continue;
        const auto wrong = [&](const std::string& why) { throw ProjectError(setting->file, setting->line, std::string("'") + key + "' " + why); };
        std::istringstream all(fields.text(key, ""));
        std::size_t filled = 0;
        for (std::string one; std::getline(all, one, ',');) {
            int value = -1, times_ = 1;
            char x = 0, more = 0;
            std::istringstream in(one);
            in >> value;
            const bool good = !in.fail();
            if (in >> x) in >> times_;
            if (!good || value < 0 || value > 100 || (x != 0 && (x != 'x' || in.fail())) || times_ < 1 || in >> more) wrong("has numbers from 0 to 100, such as 0x300, 40, 55x12");
            if (static_cast<std::size_t>(times_) > SoftPaint::count - filled) wrong("has more than " + std::to_string(SoftPaint::count) + " values");
            std::fill_n(values->begin() + static_cast<std::ptrdiff_t>(filled), times_, static_cast<float>(value));
            filled += static_cast<std::size_t>(times_);
        }
        if (filled != SoftPaint::count) wrong("needs " + std::to_string(SoftPaint::count) + " values, and has " + std::to_string(filled));
    }
    substance.paint = std::move(paint);
}

static std::string written(const std::array<float, SoftPaint::count>& values) {
    std::string text;
    for (std::size_t i = 0; i < values.size();) {
        const long value = std::lround(values[i]);
        std::size_t j = i;
        while (j < values.size() && std::lround(values[j]) == value) ++j;
        text += (text.empty() ? "" : ", ") + std::to_string(value) + (j - i > 1 ? "x" + std::to_string(j - i) : "");
        i = j;
    }
    return text;
}

Model parseModel(const std::string& text, const std::string& file, const Image* skins) {
    Model model;
    for (const auto& section : parseText(text, file)) {
        Fields fields(section);
        if (section.kind.empty()) {
            model.base = fields.text("base", "");
            fields.finish();
            continue;
        }
        if (section.kind != "part") throw ProjectError(file, section.line, "A model can only have [part ...]");
        ModelPart part{.name = section.name.empty() ? "part" : section.name};
        part.position = fields.vector("position", {});
        part.size = fields.vector("size", part.size);
        if (part.size.x <= 0 || part.size.y <= 0 || part.size.z <= 0) {
            throw ProjectError(file, section.line, "A part's size must be more than zero in every direction");
        }
        const Vec3 turn = fields.vector("turn", {});
        part.turn = {turn.x, turn.y, turn.z};
        part.color = fields.color("color", part.color);
        part.mesh = readMesh(fields);
        part.smooth = fields.yes("smooth", false);
        part.symmetric = fields.yes("symmetric", false);
        part.mirrorOf = fields.text("mirror of", "");
        part.skin = readSkin(fields, part, skins);
        readGrids(fields, part, skins);
        readLayers(fields, part, skins);
        const auto within = [&](const std::string& key, double usual, double least, double most) {
            const auto* setting = fields.find(key);
            const double value = fields.number(key, usual);
            if (setting && !(value >= least && value <= most)) throw ProjectError(setting->file, setting->line, "'" + key + "' should be from " + number(least) + " to " + number(most));
            return value;
        };
        part.transparency = within("transparency", part.transparency, 0, 100);
        part.glowStrength = within("glow strength", part.glowStrength, 0, 100);
        part.glowReach = within("glow reach", part.glowReach, 0.1, Light::furthest);
        if (fields.find("joint")) part.joint = fields.vector("joint", {});
        part.attachedTo = fields.text("attached to", "");
        part.bendsWith = fields.text("bends with", "");
        if (const auto* style = fields.find("bend style")) {
            const std::string chosen = fields.text("bend style", "");
            if (chosen != "wave" && chosen != "together") throw ProjectError(style->file, style->line, "'bend style' should be together or wave");
            part.wave = chosen == "wave";
        }
        part.substance.softness = within("softness", part.substance.softness, 0, 100);
        part.substance.springsBack = within("springs back", part.substance.springsBack, 0, 100);
        part.substance.wobble = within("wobble", part.substance.wobble, 0, 100);
        part.substance.ripples = fields.yes("ripples", false);
        readPaint(fields, part.substance);
        if (const auto* hold = fields.find("held")) {
            const std::string chosen = fields.text("held", "");
            const auto found = std::find(holds.begin(), holds.end(), chosen);
            if (found == holds.end()) throw ProjectError(hold->file, hold->line, "'held' should be stiff, springy or loose");
            part.substance.hold = static_cast<Hold>(found - holds.begin());
        }
        fields.finish();
        model.parts.push_back(std::move(part));
    }
    if (model.parts.empty()) throw ProjectError(file, 1, "A model needs at least one [part ...]");
    for (std::size_t i = 0; i < model.parts.size(); ++i) {
        const ModelPart& part = model.parts[i];
        if (!part.bendsWith.empty()) {
            const auto leader = std::find_if(model.parts.begin(), model.parts.end(), [&](const ModelPart& each) { return each.name == part.bendsWith; });
            if (leader == model.parts.end() || part.bendsWith == part.name) throw ProjectError(file, 1, "Part '" + part.name + "' bends with '" + part.bendsWith + "', which is not another part");
            if (!leader->bendsWith.empty()) throw ProjectError(file, 1, "Part '" + part.name + "' bends with '" + part.bendsWith + "', which itself bends with '" + leader->bendsWith + "'. Use that one instead");
        }
        if (part.attachedTo.empty()) continue;
        const int parent = parentOf(model, i);
        if (parent < 0) throw ProjectError(file, 1, "Part '" + part.name + "' is attached to '" + part.attachedTo + "', which is not another part");
        if (wouldLoop(model, i, static_cast<std::size_t>(parent))) throw ProjectError(file, 1, "Part '" + part.name + "' is attached to itself, through other parts");
    }
    return model;
}

std::string writeModel(const Model& model) {
    std::ostringstream text;
    text << "# A model. Edit it with the model editor, or by hand.\n";
    if (!model.base.empty()) text << "\nbase = " << model.base << "\n";
    const Sheet sheet(model);
    for (std::size_t i = 0; i < model.parts.size(); ++i) {
        const ModelPart& part = model.parts[i];
        const Sheet::Part& places = sheet.parts[i];
        text << "\n[part " << part.name << "]\n"
             << "position = " << numbers(part.position.x, part.position.y, part.position.z) << "\n"
             << "size = " << numbers(part.size.x, part.size.y, part.size.z) << "\n";
        if (part.turn != Turn{}) text << "turn = " << numbers(part.turn.x, part.turn.y, part.turn.z) << "\n";
        text << "color = " << code(part.color) << "\n";
        if (part.transparency != 0) text << "transparency = " << number(part.transparency) << "\n";
        if (part.skin) {
            text << "skin = 0, " << places.skin.top << ", " << detailOf(part) << "\n";
            writeBesides(text, "skin", places.skin);
        }
        if (part.joint) text << "joint = " << numbers(part.joint->x, part.joint->y, part.joint->z) << "\n";
        if (parentOf(model, i) >= 0) text << "attached to = " << part.attachedTo << "\n";
        if (!part.bendsWith.empty()) text << "bends with = " << part.bendsWith << "\n" << "bend style = " << (part.wave ? "wave" : "together") << "\n";
        const Substance usual;
        if (part.substance.softness != usual.softness) text << "softness = " << number(part.substance.softness) << "\n";
        if (part.substance.springsBack != usual.springsBack) text << "springs back = " << number(part.substance.springsBack) << "\n";
        if (part.substance.wobble != usual.wobble) text << "wobble = " << number(part.substance.wobble) << "\n";
        if (part.substance.ripples) text << "ripples = yes\n";
        if (part.substance.hold != usual.hold) text << "held = " << holds.at(static_cast<std::size_t>(part.substance.hold)) << "\n";
        if (part.substance.paint) text << "painted softness = " << written(part.substance.paint->softness) << "\n" << "painted wobble = " << written(part.substance.paint->jiggle) << "\n";
        if (part.glowStrength != 1) text << "glow strength = " << number(part.glowStrength) << "\n";
        if (part.glowReach != 8) text << "glow reach = " << number(part.glowReach) << "\n";
        if (part.smooth) text << "smooth = yes\n";
        if (part.symmetric) text << "symmetric = yes\n";
        if (!part.mirrorOf.empty() && part.mirrorOf != part.name && std::any_of(model.parts.begin(), model.parts.end(), [&](const ModelPart& each) { return each.name == part.mirrorOf; })) text << "mirror of = " << part.mirrorOf << "\n";
        if (part.mesh) writeMesh(text, *part.mesh);
        if (places.grids.picture) {
            writeGrids(text, *part.grids, places.grids.top);
            writeBesides(text, "grid", places.grids);
        }
        writeLayers(text, part.layers, places);
    }
    return text.str();
}

Image skinsOf(const Model& model) {
    const Sheet sheet(model);
    Image all{sheet.width, sheet.height, {}};
    all.pixels.resize(static_cast<std::size_t>(all.width) * static_cast<std::size_t>(all.height) * 4);
    const auto copy = [&](const Image& from, int left, int top) {
        const std::size_t row = static_cast<std::size_t>(from.width) * 4;
        for (int y = 0; y < from.height; ++y) {
            std::copy_n(&from.pixels[static_cast<std::size_t>(y) * row], row,
                        &all.pixels[(static_cast<std::size_t>(top + y) * static_cast<std::size_t>(all.width) + static_cast<std::size_t>(left)) * 4]);
        }
    };
    const auto add = [&](const Sheet::Place& place) {
        if (!place.picture) return;
        copy(*place.picture, place.left, place.top);
        if (place.glow > 0) copy(glowPicture(*place.picture), place.left, place.top + place.glow);
        if (place.material > 0) copy(materialPicture(*place.picture), place.left, place.top + place.material);
    };
    for (const auto& part : sheet.parts) {
        add(part.skin);
        add(part.grids);
        for (const auto& layer : part.layers) add(layer[0]), add(layer[1]);
    }
    return all;
}

Model loadModel(const std::filesystem::path& path, const std::string& file) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) throw ProjectError("Could not open " + file);
    const std::string text{std::istreambuf_iterator<char>(stream), {}};
    const auto picture = pictureOf(path);
    if (!std::filesystem::exists(picture)) return parseModel(text, file);
    const Image skins = readImage(picture);
    return parseModel(text, file, &skins);
}

std::filesystem::path pictureOf(const std::filesystem::path& model) { return std::filesystem::path(model).replace_extension(".png"); }

void saveModel(const Model& model, const std::filesystem::path& path) {
    std::filesystem::create_directories(path.parent_path());
    // The picture first, because the text says where things are in it.
    const Image skins = skinsOf(model);
    if (skins.height > mostPixels) throw ProjectError("The skins are too large to save. Choose fewer pixels or fewer layers for some parts");
    if (skins.height > 0) writeImage(skins, pictureOf(path));
    auto unfinished = path;
    unfinished += ".saving";
    {
        std::ofstream stream(unfinished, std::ios::binary);
        stream << writeModel(model);
        stream.flush();
        if (!stream) throw ProjectError("Could not save " + toText(path));
    }
    std::filesystem::rename(unfinished, path);
}

Look lookOf(const Model& model, Vec3 offset) {
    Look look;
    for (const auto& part : model.parts) {
        for (auto& piece : looksOf(part, offset)) look.parts.push_back(std::move(piece));
    }
    // Flat pictures draw the parts in order, so the ones at the back come first.
    std::stable_sort(look.parts.begin(), look.parts.end(),
                     [](const LookPart& a, const LookPart& b) { return a.position.z > b.position.z; });
    return look;
}

} // namespace accursed

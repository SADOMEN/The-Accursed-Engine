// Made by AI
#include "accursed/project/importers.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <set>
#include <sstream>

#include "accursed/project/face_grids.hpp"
#include "accursed/rendering/image_file.hpp"

namespace accursed {

namespace fs = std::filesystem;

namespace {

// ---- Numbers worth changing ----
constexpr std::size_t mostFaces = 50000; // more would be too slow to edit
constexpr double thinnest = 0.001;       // meters, for something flat

struct ObjMaterial {
    Color color{0.8f, 0.8f, 0.8f};
    std::shared_ptr<const Image> picture;
};

struct Corner {
    int point = 0, place = -1; // place is where it is in the picture, or -1
};
struct Piece {
    std::string name, material;
    std::vector<std::vector<Corner>> faces;
    bool smooth = false;
};

std::string restOf(std::istringstream& words) {
    std::string rest;
    std::getline(words >> std::ws, rest);
    while (!rest.empty() && (rest.back() == '\r' || rest.back() == ' ' || rest.back() == '\t')) rest.pop_back();
    return rest;
}

double number(const std::string& word, const std::string& file, int line) {
    double value = 0;
    const auto [end, problem] = std::from_chars(word.data(), word.data() + word.size(), value);
    if (problem != std::errc{} || end != word.data() + word.size() || !std::isfinite(value)) throw ProjectError(file, line, "'" + word + "' is not a number");
    return value;
}

// Grids have no more than 256 pixels each way, so larger pictures lose some.
Image fitted(const Image& given) {
    const int most = std::max(given.width, given.height);
    if (most <= GridSize::most) return given;
    Image small{std::max(1, given.width * GridSize::most / most), std::max(1, given.height * GridSize::most / most), {}};
    small.pixels.resize(static_cast<std::size_t>(small.width) * static_cast<std::size_t>(small.height) * 4);
    for (int y = 0; y < small.height; ++y) {
        for (int x = 0; x < small.width; ++x) {
            const auto from = (static_cast<std::size_t>(y) * static_cast<std::size_t>(given.height) / static_cast<std::size_t>(small.height) * static_cast<std::size_t>(given.width) +
                               static_cast<std::size_t>(x) * static_cast<std::size_t>(given.width) / static_cast<std::size_t>(small.width)) * 4;
            const auto to = (static_cast<std::size_t>(y) * static_cast<std::size_t>(small.width) + static_cast<std::size_t>(x)) * 4;
            std::copy_n(given.pixels.begin() + static_cast<std::ptrdiff_t>(from), 4, small.pixels.begin() + static_cast<std::ptrdiff_t>(to));
        }
    }
    return small;
}

// Only files next to the model or in folders under it, so a model cannot open anything else.
fs::path beside(const fs::path& model, const std::string& name) {
    std::string clean = name;
    std::replace(clean.begin(), clean.end(), '\\', '/');
    const fs::path wanted = toPath(clean).lexically_normal();
    if (wanted.empty() || wanted.has_root_path() || *wanted.begin() == "..") return model.parent_path() / wanted.filename();
    return model.parent_path() / wanted;
}

void readMaterials(const fs::path& file, std::map<std::string, ObjMaterial>& all) {
    std::ifstream in(file);
    ObjMaterial* now = nullptr; // a missing file only means no colors
    int number_ = 0;
    for (std::string line; std::getline(in, line);) {
        ++number_;
        std::istringstream words(line);
        std::string kind;
        words >> kind;
        if (kind == "newmtl") now = &all[restOf(words)];
        if (!now) continue;
        if (kind == "Kd") {
            std::string red, green, blue;
            words >> red >> green >> blue;
            const auto part = [&](const std::string& word) { return static_cast<float>(std::clamp(number(word, toText(file.filename()), number_), 0.0, 1.0)); };
            now->color = {part(red), part(green), part(blue)};
        } else if (kind == "map_Kd") {
            const fs::path picture = beside(file, restOf(words));
            std::error_code none;
            if (!fs::is_regular_file(picture, none)) continue;
            try {
                now->picture = std::make_shared<const Image>(fitted(readImage(picture)));
            } catch (const std::exception&) {
                // A kind of picture that cannot be read. The model still can.
            }
        }
    }
}

ModelPart partOf(const Piece& piece, const std::vector<Vec3>& points, const std::vector<PicturePoint>& places, const ObjMaterial& material) {
    ModelPart part{.name = piece.name, .color = material.color, .smooth = piece.smooth};
    Mesh mesh;
    std::map<int, std::uint32_t> known; // the points that this piece uses
    LooseGrids grids;
    if (material.picture) grids.pictures.push_back(*material.picture);
    for (const auto& corners : piece.faces) {
        Mesh::Face face;
        FaceGrids::Use use;
        for (const auto& corner : corners) {
            const auto [at, isNew] = known.emplace(corner.point, static_cast<std::uint32_t>(mesh.points.size()));
            if (isNew) mesh.points.push_back(points.at(static_cast<std::size_t>(corner.point)));
            face.push_back(at->second);
            if (material.picture && corner.place >= 0) use.corners.push_back(places.at(static_cast<std::size_t>(corner.place)));
        }
        if (use.corners.size() == face.size()) {
            use.grid = 0;
            // Pictures repeat in other programs, so a face may lie in a copy beside the first one.
            float left = use.corners[0].x, top = use.corners[0].y;
            for (const auto& c : use.corners) left = std::min(left, c.x), top = std::min(top, c.y);
            left = std::floor(left + 1e-4f);
            top = std::floor(top + 1e-4f);
            for (auto& c : use.corners) c = {std::clamp(c.x - left, 0.0f, 1.0f), std::clamp(c.y - top, 0.0f, 1.0f)};
        } else {
            use.corners.clear();
        }
        mesh.faces.push_back(std::move(face));
        grids.faces.push_back(std::move(use));
    }
    Vec3 low = mesh.points.at(0), high = low;
    for (const auto& p : mesh.points) {
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
    }
    part.position = {(low.x + high.x) / 2, (low.y + high.y) / 2, (low.z + high.z) / 2};
    part.size = {std::max(high.x - low.x, thinnest), std::max(high.y - low.y, thinnest), std::max(high.z - low.z, thinnest)};
    for (auto& p : mesh.points) p = {(p.x - part.position.x) / part.size.x, (p.y - part.position.y) / part.size.y, (p.z - part.position.z) / part.size.z};
    part.mesh = std::make_shared<const Mesh>(std::move(mesh));
    if (material.picture) setGrids(part, std::move(grids));
    return part;
}

} // namespace

const ModelImporters& modelImporters() {
    static const ModelImporters all{{".obj", readObj}};
    return all;
}

Model readObj(const fs::path& file, const std::string& name) {
    std::ifstream in(file);
    if (!in) throw ProjectError(name + " could not be opened");
    std::vector<Vec3> points;
    std::vector<PicturePoint> places;
    std::map<std::string, ObjMaterial> materials;
    std::vector<Piece> pieces;
    std::string object = toText(file.stem()), material;
    bool smooth = false;
    std::size_t faces = 0;
    int line = 0;

    // Which one a number in a face means. They start at 1, and negative ones count back from the last.
    const auto which = [&](const std::string& word, std::size_t count) {
        const double value = number(word, name, line);
        const double at = value < 0 ? static_cast<double>(count) + value : value - 1;
        if (value != std::floor(value) || at < 0 || at >= static_cast<double>(count)) throw ProjectError(name, line, "There is no point " + word);
        return static_cast<int>(at);
    };

    for (std::string text; std::getline(in, text);) {
        ++line;
        std::istringstream words(text);
        std::string kind;
        words >> kind;
        if (kind == "v") {
            std::string x, y, z;
            words >> x >> y >> z;
            // The front of a model looks the other way here, so front and back are swapped.
            points.push_back({number(x, name, line), number(y, name, line), -number(z, name, line)});
        } else if (kind == "vt") {
            std::string x, y;
            words >> x >> y;
            places.push_back({static_cast<float>(number(x, name, line)), 1 - static_cast<float>(y.empty() ? 0 : number(y, name, line))});
        } else if (kind == "o" || kind == "g") {
            const std::string wanted = restOf(words);
            if (!wanted.empty()) object = wanted;
        } else if (kind == "usemtl") {
            material = restOf(words);
        } else if (kind == "mtllib") {
            readMaterials(beside(file, restOf(words)), materials);
        } else if (kind == "s") {
            const std::string group = restOf(words);
            smooth = group != "off" && group != "0";
        } else if (kind == "f") {
            std::vector<Corner> corners;
            for (std::string word; words >> word;) {
                std::istringstream parts(word);
                std::string point, place;
                std::getline(parts, point, '/');
                std::getline(parts, place, '/');
                const Corner corner{which(point, points.size()), place.empty() ? -1 : which(place, places.size())};
                if (corners.empty() || (corners.back().point != corner.point && corners.front().point != corner.point)) corners.push_back(corner);
            }
            if (corners.size() < 3) continue; // a line, or squeezed flat
            if (++faces > mostFaces) throw ProjectError(name + " has more than " + std::to_string(mostFaces) + " faces. Make it simpler in the program that it came from");
            std::reverse(corners.begin(), corners.end()); // or it would be inside out, now that front and back are swapped
            auto piece = std::find_if(pieces.begin(), pieces.end(), [&](const Piece& each) { return each.name == object && each.material == material; });
            if (piece == pieces.end()) piece = pieces.insert(pieces.end(), {object, material, {}, false});
            piece->smooth = piece->smooth || smooth;
            piece->faces.push_back(std::move(corners));
        }
    }
    if (pieces.empty()) throw ProjectError(name + " has no shapes in it");

    Model model;
    std::set<std::string> taken;
    for (auto& piece : pieces) {
        // Names that can stand in a heading, each only once.
        std::string clean;
        for (const char letter : piece.name) clean += letter == '[' || letter == ']' || letter == '\t' ? ' ' : letter;
        const auto first = clean.find_first_not_of(' '), last = clean.find_last_not_of(' ');
        clean = first == std::string::npos ? "part" : clean.substr(first, last - first + 1);
        piece.name = clean;
        for (int i = 2; !taken.insert(piece.name).second; ++i) piece.name = clean + " " + std::to_string(i);
        const auto found = materials.find(piece.material);
        model.parts.push_back(partOf(piece, points, places, found == materials.end() ? ObjMaterial{} : found->second));
    }
    return model;
}

} // namespace accursed

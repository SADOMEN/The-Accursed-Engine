#include "accursed/project/model.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>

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

Model parseModel(const std::string& text, const std::string& file) {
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
        fields.finish();
        model.parts.push_back(std::move(part));
    }
    if (model.parts.empty()) throw ProjectError(file, 1, "A model needs at least one [part ...]");
    return model;
}

std::string writeModel(const Model& model) {
    std::ostringstream text;
    text << "# A model. Edit it with the model editor, or by hand.\n";
    if (!model.base.empty()) text << "\nbase = " << model.base << "\n";
    for (const auto& part : model.parts) {
        text << "\n[part " << part.name << "]\n"
             << "position = " << numbers(part.position.x, part.position.y, part.position.z) << "\n"
             << "size = " << numbers(part.size.x, part.size.y, part.size.z) << "\n";
        if (part.turn != Turn{}) text << "turn = " << numbers(part.turn.x, part.turn.y, part.turn.z) << "\n";
        text << "color = " << code(part.color) << "\n";
        if (part.mesh) writeMesh(text, *part.mesh);
    }
    return text.str();
}

Model loadModel(const std::filesystem::path& path, const std::string& file) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) throw ProjectError("Could not open " + file);
    return parseModel({std::istreambuf_iterator<char>(stream), {}}, file);
}

void saveModel(const Model& model, const std::filesystem::path& path) {
    std::filesystem::create_directories(path.parent_path());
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

LookPart swapUp(const LookPart& part) {
    LookPart result = part;
    result.position = geometry::swapUp(part.position);
    result.turn = geometry::swapUp(part.turn);
    result.size = geometry::swapUp(part.size);
    if (part.mesh) {
        Mesh mesh = *part.mesh;
        for (auto& point : mesh.points) point = geometry::swapUp(point);
        // Swapping two directions is a mirror, which turns every face inside out.
        for (auto& face : mesh.faces) std::reverse(face.begin(), face.end());
        result.mesh = std::make_shared<const Mesh>(std::move(mesh));
    }
    return result;
}

Look lookOf(const Model& model, Vec3 offset) {
    Look look;
    for (const auto& part : model.parts) {
        look.parts.push_back({minus(part.position, offset), part.turn, part.size, part.color, part.mesh});
    }
    // Flat pictures draw the parts in order, so the ones at the back come first.
    std::stable_sort(look.parts.begin(), look.parts.end(),
                     [](const LookPart& a, const LookPart& b) { return a.position.z > b.position.z; });
    return look;
}

} // namespace accursed

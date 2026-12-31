// Made by AI
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <sstream>
#include <stdexcept>
#include <utility>

#include "accursed/blocks/block_grid.hpp"
#include "accursed/world/geometry.hpp"

namespace accursed {

using namespace geometry;

namespace {

constexpr double closeEnough = 1e-3;

double areaOf(const std::vector<Vec3>& points) {
    Vec3 sum;
    for (std::size_t i = 0; i < points.size(); ++i) sum = plus(sum, cross(points[i], points[(i + 1) % points.size()]));
    return std::sqrt(dot(sum, sum)) / 2;
}

// Which side of the block all the points lie on, or -1.
int sideOf(const std::vector<Vec3>& points) {
    for (int side = 0; side < 6; ++side) {
        const int d = side / 2;
        const double edge = (side % 2 == 0 ? -0.5 : 0.5) + (d == 1 ? 0.5 : 0);
        if (std::all_of(points.begin(), points.end(), [&](const Vec3& p) { return std::abs(part(p, d) - edge) < closeEnough; })) return side;
    }
    return -1;
}

} // namespace

BlockPlace blockAt(const Vec3& position) {
    return {static_cast<int>(std::floor(position.x + 0.5)), static_cast<int>(std::floor(position.y)),
            static_cast<int>(std::floor(position.z + 0.5))};
}

BlockKind plainBlock(const std::string& name, const Color& color) { return {name, {{.position = {0, 0.5, 0}, .color = color}}}; }

BlockKind turned(BlockKind kind, BlockTurn turn) {
    const Rotation& way = rotationOf(turn);
    for (auto& piece : kind.parts) {
        piece.position = turned(piece.position, turn);
        piece.turn = turnOf(combine(way, rotation(piece.turn)));
    }
    const auto turnLight = [&](Light& light, const Vec3& middle) {
        light.position = minus(turned(plus(light.position, middle), turn), middle);
        if (light.towards) light.towards = apply(way, *light.towards);
    };
    if (kind.light) turnLight(*kind.light, {0, 0.5, 0});
    for (auto& light : kind.glow) turnLight(light, {});
    return kind;
}

PicturePoint BlockKinds::place(const Image& skin) {
    constexpr int usualWidth = 2304, largest = 8192;
    const auto up = [](int value, int step) { return (value + step - 1) / step * step; };
    // Starts on a whole square, so its squares line up with the others.
    int x = up(rowX_, skin.square);
    if (x > 0 && x + skin.width > usualWidth) {
        x = 0;
        rowY_ += rowHeight_;
        rowHeight_ = 0;
    }
    const int y = up(rowY_, skin.square);
    rowX_ = x + skin.width;
    rowHeight_ = std::max(rowHeight_, y - rowY_ + skin.height);

    const auto copy = [](Image& to, const Image& from, int toX, int toY) {
        for (int line = 0; line < from.height; ++line) {
            for (int across = 0; across < from.width; ++across) {
                to.take(static_cast<std::size_t>(toY + line) * static_cast<std::size_t>(to.width) + static_cast<std::size_t>(toX + across),
                            from, static_cast<std::size_t>(line) * static_cast<std::size_t>(from.width) + static_cast<std::size_t>(across));
            }
        }
    };
    const int step = std::max(picture_ ? picture_->square : 1, skin.square);
    const int wide = up(std::max({picture_ ? picture_->width : 0, x + skin.width}), step), tall = up(std::max({picture_ ? picture_->height : 0, y + skin.height}), step);
    if (wide > largest || tall > largest) throw std::runtime_error("The skins of all blocks together are too large");
    // There can be thousands, so it gets room for more at once. picture_ and growing_ are the only two that have it, unless these kinds were copied.
    if (!growing_ || growing_.use_count() > 2 || wide > growing_->width || tall > growing_->height) {
        auto larger = std::make_shared<Image>();
        larger->square = growing_ ? growing_->square : skin.square;
        larger->width = wide;
        larger->height = std::min(up(picture_ && tall > picture_->height ? tall + tall / 2 : tall, step), largest / step * step);
        larger->pixels.resize(static_cast<std::size_t>(larger->width) * static_cast<std::size_t>(larger->height) * 4);
        if (picture_) copy(*larger, *picture_, 0, 0);
        growing_ = larger;
        picture_ = std::move(larger);
    }
    growing_->square = std::min(growing_->square, skin.square);
    copy(*growing_, skin, x, y);
    return {static_cast<float>(x), static_cast<float>(y)};
}

namespace {

// Whether these faces leave no hole in a side of the block. Their areas together do not tell, because they can overlap.
bool leavesNoHole(const std::vector<std::vector<Vec3>>& faces, int axis) {
    constexpr int samples = 32;
    const auto flat = [axis](const Vec3& p) { return axis == 0 ? std::pair{p.z + 0.5, p.y} : axis == 1 ? std::pair{p.x + 0.5, p.z + 0.5} : std::pair{p.x + 0.5, p.y}; };
    for (int i = 0; i < samples * samples; ++i) {
        const double u = (i % samples + 0.5) / samples, v = (i / samples + 0.5) / samples;
        const bool in = std::any_of(faces.begin(), faces.end(), [&](const std::vector<Vec3>& points) {
            bool inside = false;
            for (std::size_t a = 0, b = points.size() - 1; a < points.size(); b = a++) {
                const auto [au, av] = flat(points[a]);
                const auto [bu, bv] = flat(points[b]);
                if ((av > v) != (bv > v) && u < (bu - au) * (v - av) / (bv - av) + au) inside = !inside;
            }
            return inside;
        });
        if (!in) return false;
    }
    return true;
}

} // namespace

BlockId BlockKinds::add(BlockKind kind) {
    Known known;
    std::array<double, 6> filled{}, covered{};
    for (std::size_t number = 0; number < kind.parts.size(); ++number) {
        const LookPart& piece = kind.parts[number];
        const int rule = number < kind.partRules.size() ? kind.partRules[number] : -1;
        const bool turns = number < kind.turning.size() && kind.turning[number];
        const Mesh& mesh = piece.mesh ? *piece.mesh : boxMesh();
        const Rotation turned = rotation(piece.turn);
        Vec3 low{1e9, 1e9, 1e9}, high{-1e9, -1e9, -1e9};
        std::vector<Vec3> points;
        for (const auto& p : mesh.points) {
            points.push_back(plus(piece.position, apply(turned, {p.x * piece.size.x, p.y * piece.size.y, p.z * piece.size.z})));
            for (int d = 0; d < 3; ++d) {
                part(low, d) = std::min(part(low, d), part(points.back(), d));
                part(high, d) = std::max(part(high, d), part(points.back(), d));
            }
        }
        const bool skinned = piece.skin && !mesh.facePicture.empty();
        PicturePoint start;
        if (skinned) {
            const auto known_ = std::find_if(placed_.begin(), placed_.end(), [&](const auto& entry) { return entry.first.lock() == piece.skin; });
            if (known_ != placed_.end()) start = known_->second;
            else placed_.emplace_back(piece.skin, start = place(*piece.skin));
        }
        for (std::size_t f = 0; f < mesh.faces.size(); ++f) {
            const auto& corners = mesh.faces[f];
            Face face{{}, piece.color, {}, {}, -1, rule, piece.clear};
            if (!mesh.cornerNormals.empty()) {
                for (const auto& n : mesh.cornerNormals.at(f)) face.normals.push_back(unit(apply(turned, {n.x / piece.size.x, n.y / piece.size.y, n.z / piece.size.z})));
            }
            if (skinned) {
                for (const auto& at : mesh.facePicture.at(f)) {
                    face.skin.push_back({start.x + at.x * static_cast<float>(piece.skin->width), start.y + at.y * static_cast<float>(piece.skin->height)});
                }
            }
            for (const auto id : corners) face.points.push_back(points.at(id));
            face.turns = turns;
            face.side = turns ? -1 : sideOf(face.points); // it moves, so it hides nothing
            if (face.side >= 0 && rule < 0) {
                filled.at(static_cast<std::size_t>(face.side)) += areaOf(face.points);
                if (face.clear <= 0) covered.at(static_cast<std::size_t>(face.side)) += areaOf(face.points);
            }
            known.faces.push_back(std::move(face));
        }
        if (turns) {
            // Only what is inside of its own block is solid.
            for (int d = 0; d < 3; ++d) {
                const double lowest = d == 1 ? 0 : -0.5;
                part(low, d) = std::clamp(part(low, d), lowest, lowest + 1);
                part(high, d) = std::clamp(part(high, d), lowest, lowest + 1);
            }
        }
        if (!points.empty()) known.looks.push_back({times(plus(low, high), 0.5), minus(high, low), rule});
        if (kind.solid && !points.empty()) known.boxes.push_back(known.looks.back());
    }
    const auto whole = [&](int side, double area, bool clearToo) {
        if (area <= 1 - closeEnough) return false;
        std::vector<std::vector<Vec3>> faces;
        for (const auto& face : known.faces) {
            if (face.side == side && face.rule < 0 && (clearToo || face.clear <= 0)) faces.push_back(face.points);
        }
        return leavesNoHole(faces, side / 2);
    };
    for (int side = 0; side < 6; ++side) {
        if (whole(side, covered.at(static_cast<std::size_t>(side)), false)) known.covered |= 1 << side, known.filled |= 1 << side;
        else if (whole(side, filled.at(static_cast<std::size_t>(side)), true)) known.filled |= 1 << side;
    }
    // A block that is full on every side is one solid box, however many parts it has.
    if (kind.solid && known.filled == 63) known.boxes = {{{0, 0.5, 0}, {1, 1, 1}}};
    if (kind.round) known.covered = known.filled = 0; // one sees past its corners
    anyLight_ = anyLight_ || kind.light || !kind.glow.empty();
    known.kind = std::move(kind);
    kinds_.push_back(std::move(known));
    const auto id = static_cast<BlockId>(kinds_.size());
    const BlockKind& made = kinds_.back().kind;
    names_.emplace(made.name, id); // the first one counts
    if (!made.material.empty()) styled_.emplace(std::pair{made.material, made.style}, id);
    return id;
}

SolidBox panelBox(int side) {
    SolidBox box{{0, 0.5, 0}, {1, 1, 1}};
    part(box.size, side / 2) = panelThick;
    part(box.middle, side / 2) += (side % 2 == 0 ? -1 : 1) * (0.5 - panelThick / 2);
    return box;
}

std::vector<BlockKinds::Face> BlockKinds::panelFaces(BlockId id, int side, int others) const {
    Vec3 low{-0.5, 0, -0.5}, high{0.5, 1, 0.5};
    if (side % 2 == 0) part(high, side / 2) = part(low, side / 2) + panelThick;
    else part(low, side / 2) = part(high, side / 2) - panelThick;
    for (int other = 0; other < side; ++other) {
        if ((others >> other & 1) == 0 || other / 2 == side / 2) continue;
        if (other % 2 == 0) part(low, other / 2) += panelThick;
        else part(high, other / 2) -= panelThick;
    }
    std::vector<Face> made;
    for (const Face& whole : faces(id)) {
        if (whole.side < 0 || whole.rule >= 0 || whole.turns) continue;
        Face face = whole;
        face.normals.clear(); // these are all flat
        const int across = whole.side / 2;
        // Cuts off what is outside, and the same piece of its picture with it.
        for (int d = 0; d < 3 && !face.points.empty(); ++d) {
            if (d == across) continue;
            for (const bool upper : {false, true}) {
                const double edge = part(upper ? high : low, d);
                const auto inside = [&](const Vec3& p) { return upper ? part(p, d) <= edge + closeEnough : part(p, d) >= edge - closeEnough; };
                Face cut = face;
                cut.points.clear();
                cut.skin.clear();
                for (std::size_t i = 0; i < face.points.size(); ++i) {
                    const std::size_t j = (i + 1) % face.points.size();
                    const Vec3 &from = face.points[i], &to = face.points[j];
                    if (inside(from)) {
                        cut.points.push_back(from);
                        if (!face.skin.empty()) cut.skin.push_back(face.skin[i]);
                    }
                    if (inside(from) == inside(to)) continue;
                    const double share = (edge - part(from, d)) / (part(to, d) - part(from, d));
                    cut.points.push_back(plus(from, times(minus(to, from), share)));
                    if (!face.skin.empty()) {
                        const auto mix = [&](float a, float b) { return a + (b - a) * static_cast<float>(share); };
                        cut.skin.push_back({mix(face.skin[i].x, face.skin[j].x), mix(face.skin[i].y, face.skin[j].y)});
                    }
                }
                face = std::move(cut);
            }
        }
        if (face.points.size() < 3) continue;
        const double edge = part(whole.side % 2 == 0 ? low : high, across);
        for (auto& point : face.points) part(point, across) = edge;
        face.side = sideOf(face.points);
        made.push_back(std::move(face));
    }
    return made;
}

namespace {

// The piece of the picture at a point of a side, for a face with four corners.
PicturePoint skinAt(const BlockKinds::Face& face, const Vec3& at) {
    const auto share = [&](const Vec3& along) { return static_cast<float>(dot(minus(at, face.points[0]), along) / dot(along, along)); };
    const float u = share(minus(face.points[1], face.points[0])), v = share(minus(face.points[3], face.points[0]));
    const PicturePoint &a = face.skin[0], &b = face.skin[1], &d = face.skin[3];
    return {a.x + (b.x - a.x) * u + (d.x - a.x) * v, a.y + (b.y - a.y) * u + (d.y - a.y) * v};
}

// Turns what goes up so that it goes along another axis, around the middle of the block.
Vec3 along(int axis, const Vec3& p) { return axis == 1 ? p : axis == 0 ? Vec3{p.y, p.z, p.x} : Vec3{p.z, p.x, p.y}; }

} // namespace

std::vector<BlockKinds::Face> BlockKinds::roundFaces(BlockId id, const RoundPiece& piece) const {
    // First as if it goes up, with the sides as they are then.
    const auto isBeside = [&](int side) {
        const Vec3 way = along(piece.axis, side == 0 ? Vec3{-1, 0, 0} : side == 1 ? Vec3{1, 0, 0} : side == 4 ? Vec3{0, 0, -1} : Vec3{0, 0, 1});
        const int real = way.x != 0 ? (way.x < 0 ? 0 : 1) : way.y != 0 ? (way.y < 0 ? 2 : 3) : way.z < 0 ? 4 : 5;
        return (piece.beside >> real & 1) != 0;
    };
    const std::array<bool, 4> next{isBeside(1), isBeside(5), isBeside(0), isBeside(4)}; // +x, +z, -x, -z
    const int count = next[0] + next[1] + next[2] + next[3];
    struct Corner {
        double x = 0, z = 0, angle = 0; // the angle is where it looks, when it is a part of an arc
        bool arc = false;
        double radius = 0;
    };
    std::vector<Corner> outline;
    constexpr double quarter = std::numbers::pi / 2;
    for (std::size_t i = 0; i < 4; ++i) {
        // Between this side and the one after it.
        const double x = i == 0 || i == 3 ? 1 : -1, z = i <= 1 ? 1 : -1;
        if (next[i] || next[(i + 1) % 4]) {
            outline.push_back({x / 2, z / 2});
            continue;
        }
        // Four trunks next to each other are one thick one.
        const double radius = count == 2 && next[(i + 2) % 4] && next[(i + 3) % 4] ? 1 : 0.5;
        const int steps = radius > 0.5 ? 6 : 4;
        for (int step = 0; step <= steps; ++step) {
            const double angle = (static_cast<double>(i) + static_cast<double>(step) / steps) * quarter;
            outline.push_back({x * (0.5 - radius) + radius * std::cos(angle), z * (0.5 - radius) + radius * std::sin(angle), angle, true, radius});
        }
    }
    std::vector<Face> made;
    const auto finish = [&](Face face, const Vec3& out) {
        if (dot(cross(minus(face.points[1], face.points[0]), minus(face.points[2], face.points[0])), out) < 0) {
            std::reverse(face.points.begin(), face.points.end());
            std::reverse(face.skin.begin(), face.skin.end());
            std::reverse(face.normals.begin(), face.normals.end());
        }
        for (auto& point : face.points) point = plus(along(piece.axis, point), {0, 0.5, 0});
        for (auto& normal : face.normals) normal = along(piece.axis, normal);
        face.side = -1;
        made.push_back(std::move(face));
    };
    const std::array<int, 4> sides{1, 5, 0, 4};
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const Corner &a = outline[i], &b = outline[(i + 1) % outline.size()];
        if (std::hypot(a.x - b.x, a.z - b.z) < closeEnough) continue;
        const Vec3 out{(b.z - a.z), 0, -(b.x - a.x)};
        std::size_t to = std::abs(out.x) >= std::abs(out.z) ? (out.x > 0 ? 0 : 2) : out.z > 0 ? 1 : 3;
        const bool curved = a.arc && b.arc && std::abs(a.angle - b.angle) < 1;
        if (curved) to = static_cast<std::size_t>(std::floor((a.angle + b.angle) / 2 / quarter + 0.5)) % 4;
        else if (next[to]) continue; // it goes on there
        const double facing = static_cast<double>(to) * quarter;
        // How far from the middle of that side, as if the curve were bent open.
        const auto across = [&](const Corner& one) {
            const bool onX = to % 2 == 0;
            if (!curved) return onX ? one.z : one.x;
            const double off = std::remainder(one.angle - facing, 4 * quarter), way = off * (to == 0 || to == 3 ? 1 : -1);
            const double bent = (0.5 - one.radius) + one.radius * std::abs(off) / (quarter / 2);
            const bool upper = (curved && std::abs(off) < closeEnough) ? std::remainder((&one == &a ? b : a).angle - facing, 4 * quarter) * (to == 0 || to == 3 ? 1 : -1) > 0 : way > 0;
            return upper ? bent : -bent;
        };
        const double ua = across(a), ub = across(b);
        for (const Face& whole : faces(id)) {
            if (whole.side != sides[to] || whole.rule >= 0 || whole.points.size() != 4) continue;
            Face face{.color = whole.color, .clear = whole.clear};
            for (const auto& [corner, u, y] : {std::tuple{&a, ua, piece.low}, {&b, ub, piece.low}, {&b, ub, piece.high}, {&a, ua, piece.high}}) {
                face.points.push_back({corner->x, y, corner->z});
                const Vec3 flat = to % 2 == 0 ? Vec3{to == 0 ? 0.5 : -0.5, std::clamp(y, -0.5, 0.5) + 0.5, u} : Vec3{u, std::clamp(y, -0.5, 0.5) + 0.5, to == 1 ? 0.5 : -0.5};
                if (!whole.skin.empty()) face.skin.push_back(skinAt(whole, flat));
                face.normals.push_back(curved ? Vec3{std::cos(corner->angle), 0, std::sin(corner->angle)} : Vec3{std::cos(facing), 0, std::sin(facing)});
            }
            finish(std::move(face), out);
        }
    }
    for (const bool upper : {false, true}) {
        if (!(upper ? piece.endsHigh : piece.endsLow)) continue;
        for (const Face& whole : faces(id)) {
            if (whole.side != (upper ? 3 : 2) || whole.rule >= 0 || whole.points.size() != 4) continue;
            Face face{.color = whole.color, .clear = whole.clear};
            for (std::size_t i = 0; i < outline.size(); ++i) {
                const Corner &one = outline[i], &before = outline[(i + outline.size() - 1) % outline.size()];
                if (std::hypot(one.x - before.x, one.z - before.z) < closeEnough) continue;
                face.points.push_back({one.x, upper ? piece.high : piece.low, one.z});
                if (!whole.skin.empty()) face.skin.push_back(skinAt(whole, {one.x, upper ? 1.0 : 0.0, one.z}));
            }
            finish(std::move(face), {0, upper ? 1.0 : -1.0, 0});
        }
    }
    return made;
}

std::vector<BlockKinds::Face> BlockKinds::branchFaces(BlockId id, const Vec3& way, bool begins) const {
    constexpr int around = 8;
    constexpr double radius = 0.36;
    const double length = std::sqrt(dot(way, way));
    const Vec3 up = times(way, 1 / length), first = unit(std::abs(up.y) < 0.9 ? cross(up, {0, 1, 0}) : Vec3{1, 0, 0}), second = cross(up, first);
    // A little further than its middle, so that a bend has no hole.
    const double low = begins ? -radius / 2 : 0, high = length + 0.02;
    std::vector<Face> made;
    const auto bark = std::find_if(faces(id).begin(), faces(id).end(), [](const Face& face) { return face.side == 1 && face.rule < 0 && face.points.size() == 4; });
    if (bark == faces(id).end()) return made;
    const auto out = [&](int i) { return plus(times(first, std::cos(i * 2 * std::numbers::pi / around)), times(second, std::sin(i * 2 * std::numbers::pi / around))); };
    for (int i = 0; i < around; ++i) {
        Face face{.color = bark->color, .clear = bark->clear};
        for (const auto& [corner, far] : {std::pair{0, low}, {1, low}, {1, high}, {0, high}}) {
            const Vec3 normal = out(i + corner);
            face.points.push_back(plus(plus(times(normal, radius), times(up, far)), {0, 0.5, 0}));
            face.normals.push_back(normal);
            if (!bark->skin.empty()) face.skin.push_back(skinAt(*bark, {0.5, far == low ? 0.0 : 1.0, (i % 2 + corner) / 2.0 - 0.5}));
        }
        if (dot(cross(minus(face.points[1], face.points[0]), minus(face.points[2], face.points[0])), out(i)) < 0) {
            std::reverse(face.points.begin(), face.points.end());
            std::reverse(face.skin.begin(), face.skin.end());
            std::reverse(face.normals.begin(), face.normals.end());
        }
        made.push_back(std::move(face));
    }
    return made;
}

bool BlockKinds::joins(BlockId id, BlockId other, int side, BlockTurn otherTurn) const {
    if (other == air) return false;
    const auto& names = kind(id).joins;
    const std::string& name = kind(other).name;
    const auto& also = kind(other).countsAs;
    return std::any_of(names.begin(), names.end(), [&](const std::string& one) { return one == name || std::find(also.begin(), also.end(), one) != also.end() || (one == "solid" && kind(other).solid && fills(other, side ^ 1, otherTurn)); });
}

JoinRule readJoinRule(const std::string& text) {
    const auto sideNamed = [](const std::string& word) {
        constexpr std::array<const char*, 6> names{"left", "right", "below", "above", "front", "back"};
        const auto found = std::find(names.begin(), names.end(), word);
        if (found == names.end()) throw std::invalid_argument("'" + word + "' is not a side. Use left, right, above, below, front or back");
        return static_cast<int>(found - names.begin());
    };
    JoinRule rule;
    std::istringstream words(text);
    std::string word;
    bool more = static_cast<bool>(words >> word);
    while (more) {
        JoinTest test;
        if (word == "not") {
            test.no = true;
            if (!(words >> word)) throw std::invalid_argument("'not' needs a side after it");
        }
        test.side = sideNamed(word);
        more = static_cast<bool>(words >> word);
        if (more && word == "faces") {
            test.what = JoinTest::What::faces;
            if (!(words >> word)) throw std::invalid_argument("'faces' needs a side after it");
            test.way = sideNamed(word);
            more = static_cast<bool>(words >> word);
        } else if (more && word == "is") {
            test.what = JoinTest::What::is;
            while ((more = static_cast<bool>(words >> word)) && word != "and") test.block += (test.block.empty() ? "" : " ") + word;
            if (test.block.empty()) throw std::invalid_argument("'is' needs the name of a block after it");
        } else if (more && word != "and") {
            if (word.size() != 1 || word[0] < '1' || word[0] > '0' + joinReach) throw std::invalid_argument("'" + word + "' should be a number from 1 to " + std::to_string(joinReach));
            test.many = word[0] - '0';
            more = static_cast<bool>(words >> word);
        }
        rule.push_back(std::move(test));
        if (!more) break;
        if (word != "and") throw std::invalid_argument("There should be 'and' before '" + word + "'");
        if (!(words >> word)) throw std::invalid_argument("'and' needs something after it");
    }
    if (rule.empty()) throw std::invalid_argument("It is empty");
    return rule;
}

std::optional<BlockId> BlockKinds::find(const std::string& name) const {
    const auto found = names_.find(name);
    return found == names_.end() ? std::nullopt : std::optional(found->second);
}

std::optional<BlockId> BlockKinds::styled(const std::string& material, const std::string& style) const {
    const auto found = styled_.find({material, style});
    return found == styled_.end() ? std::nullopt : std::optional(found->second);
}

} // namespace accursed

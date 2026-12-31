// Made by AI
#include <algorithm>
#include <array>
#include <cmath>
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

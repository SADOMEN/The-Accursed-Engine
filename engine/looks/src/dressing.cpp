// Made by AI
#include "accursed/looks/dressing.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "accursed/project/skin.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double nearEnough = 0.22; // how far a pixel can be from a color to still belong to it. Black and white are 1.7 apart
constexpr double keepsShade = 0.7;  // how much of the light and dark spots is left in a new color

double apart(const Color& a, const Color& b) {
    return std::sqrt(std::pow(a.red - b.red, 2.0) + std::pow(a.green - b.green, 2.0) + std::pow(a.blue - b.blue, 2.0));
}
double lightness(const Color& color) { return 0.3 * color.red + 0.59 * color.green + 0.11 * color.blue; }

// The color that a pixel belongs to, or null.
const Recolor* nearest(const Color& color, const std::string& part, const std::vector<Recolor>& all) {
    const Recolor* best = nullptr;
    double least = nearEnough;
    for (const auto& one : all) {
        if (!one.parts.empty() && !one.parts.contains(part)) continue;
        if (const double away = apart(color, one.from); away < least) {
            least = away;
            best = &one;
        }
    }
    return best && !best->same ? best : nullptr;
}
Color changed(const Color& color, const Recolor& by) {
    const auto times = static_cast<float>(std::pow((lightness(color) + 0.02) / (lightness(by.from) + 0.02), keepsShade));
    return {std::min(by.to.red * times, 1.0f), std::min(by.to.green * times, 1.0f), std::min(by.to.blue * times, 1.0f)};
}

std::shared_ptr<const Image> recolored(const std::shared_ptr<const Image>& skin, const std::string& part, const std::vector<Recolor>& colors) {
    if (!skin) return skin;
    std::shared_ptr<Image> made;
    for (std::size_t i = 0; i + 3 < skin->pixels.size(); i += 4) {
        if (skin->pixels[i + 3] == 0) continue;
        const Color now{skin->pixels[i] / 255.0f, skin->pixels[i + 1] / 255.0f, skin->pixels[i + 2] / 255.0f};
        const Recolor* by = nearest(now, part, colors);
        if (!by) continue;
        if (!made) made = std::make_shared<Image>(*skin);
        const Color next = changed(now, *by);
        made->pixels[i] = static_cast<std::uint8_t>(std::lround(next.red * 255));
        made->pixels[i + 1] = static_cast<std::uint8_t>(std::lround(next.green * 255));
        made->pixels[i + 2] = static_cast<std::uint8_t>(std::lround(next.blue * 255));
    }
    return made ? made : skin;
}

// Both with the pixels of the finer one.
void paintOver(ModelPart& under, const ModelPart& over) {
    if (!over.skin || !isCuboid(under) || !isCuboid(over)) return;
    const int detail = std::max(detailOf(under), detailOf(over));
    auto skin = std::make_shared<Image>(under.skin ? withDetail(under, detail) : clearSkin(under, detail));
    const Image paint = withDetail(over, detail);
    for (std::size_t i = 0; i < skin->pixels.size() / 4 && i < paint.pixels.size() / 4; ++i) {
        if (paint.pixels[i * 4 + 3] >= 128) skin->take(i, paint, i);
    }
    under.skin = std::move(skin);
    under.layers.clear(); // the skin is already what they look like together
}

} // namespace

Model dressed(Model body, const std::vector<std::shared_ptr<const Model>>& worn, const std::vector<Recolor>& colors, double scale) {
    const std::size_t own = body.parts.size();
    const auto ofBody = [&](const std::string& name) {
        const auto end = body.parts.begin() + static_cast<std::ptrdiff_t>(own);
        const auto found = std::find_if(body.parts.begin(), end, [&](const ModelPart& part) { return part.name == name; });
        return found == end ? nullptr : &*found;
    };
    int number = 0;
    for (const auto& one : worn) {
        // Things from two files can have the same name.
        const std::string before = "worn " + std::to_string(++number) + " ";
        const auto named = [&](const std::string& name) { return name.empty() || ofBody(name) ? name : before + name; };
        for (ModelPart part : scaled(*one, scale).parts) {
            if (ModelPart* under = ofBody(part.name)) {
                paintOver(*under, part);
                continue;
            }
            part.name = named(part.name);
            part.attachedTo = named(part.attachedTo);
            part.bendsWith = named(part.bendsWith);
            body.parts.push_back(std::move(part));
        }
    }
    for (auto& part : body.parts) {
        // What is worn goes by the part of the body that it is on.
        const ModelPart* at = &part;
        for (std::size_t i = 0; i < body.parts.size() && !ofBody(at->name) && !at->attachedTo.empty(); ++i) {
            const auto next = std::find_if(body.parts.begin(), body.parts.end(), [&](const ModelPart& each) { return each.name == at->attachedTo; });
            if (next == body.parts.end()) break;
            at = &*next;
        }
        const std::string place = at->name;
        if (const Recolor* by = nearest(part.color, place, colors)) part.color = changed(part.color, *by);
        part.skin = recolored(part.skin, place, colors);
        part.gridSkin = recolored(part.gridSkin, place, colors);
    }
    return body;
}

} // namespace accursed

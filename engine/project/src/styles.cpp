// Made by AI
#include "styles.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <sstream>
#include <tuple>
#include <utility>

#include "accursed/blocks/block_grid.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/project/skin.hpp"

namespace accursed {

namespace {

struct SubstanceFound {
    std::string name, title, group, block, item, tool;
    double hardness = 0, weight = 0;
    std::map<std::string, std::vector<std::string>> blocks; // by style. The first is the one to use, and the others also count
};
struct StyleFound {
    std::string name, title, block, category, needs, station, whenMade, itemCounts, text, family;
    std::vector<std::string> takes;
    double hardness = 1, weight = 1;
    int makes = 1;
    const Section* from = nullptr;
    std::vector<Setting> others; // for the block
};

std::vector<std::string> listOf(const std::string& text) {
    std::vector<std::string> all;
    std::istringstream pieces(text);
    for (std::string one; std::getline(pieces, one, ',');) {
        if (!trimmed(one).empty()) all.push_back(trimmed(one));
    }
    return all;
}

std::string filled(std::string text, const std::string& with) {
    for (std::size_t at = 0; (at = text.find('*', at)) != std::string::npos; at += with.size()) text.replace(at, 1, with);
    return text;
}

std::string valueOf(const Section* section, const std::string& key) {
    if (!section) return "";
    const auto found = std::find_if(section->settings.begin(), section->settings.end(), [&](const Setting& one) { return one.key == key; });
    return found == section->settings.end() ? "" : found->value;
}

std::string shortNumber(double number) {
    std::ostringstream text;
    text << std::round(number * 1000) / 1000;
    return text.str();
}

} // namespace

void useStyles(std::vector<Section>& sections) {
    std::vector<Section> taken;
    for (const auto& section : sections) {
        if (section.kind == "substance" || section.kind == "style") taken.push_back(section);
    }
    if (taken.empty()) return;
    std::erase_if(sections, [](const Section& one) { return one.kind == "substance" || one.kind == "style"; });
    std::map<std::pair<std::string, std::string>, std::size_t> there;
    for (std::size_t i = 0; i < sections.size(); ++i) there.emplace(std::pair{sections[i].kind == "tile" ? "block" : sections[i].kind, sections[i].name}, i);
    const auto find = [&](const std::string& kind, const std::string& name) {
        const auto found = there.find({kind, name});
        return found == there.end() ? nullptr : &sections[found->second];
    };

    std::vector<StyleFound> styles;
    std::vector<SubstanceFound> materials;
    std::vector<const Section*> from; // of each material
    for (const auto& section : taken) {
        const auto wrong = [&](const std::string& what) { throw ProjectError(section.file, section.line, what); };
        if (section.name.empty()) wrong("This needs a name, such as [" + section.kind + (section.kind == "style" ? " bricks]" : " granite]"));
        Fields fields(section);
        if (section.kind == "style") {
            if (section.name == "block" || std::any_of(styles.begin(), styles.end(), [&](const StyleFound& one) { return one.name == section.name; })) wrong("There is already a style named '" + section.name + "'");
            StyleFound made{.name = section.name, .from = &section};
            made.takes = listOf(fields.text("takes", ""));
            if (made.takes.empty()) wrong("Say which substances it takes, such as: takes = rock");
            made.block = fields.text("block", "*_" + section.name);
            if (made.block.find('*') == std::string::npos) wrong("'block' needs a * where the name of the substance goes, such as: block = *_bricks");
            made.title = fields.text("title", "* " + section.name);
            made.family = fields.text("family", "");
            if (made.family.empty()) {
                made.family = trimmed(filled(made.title, ""));
                if (!made.family.empty() && made.family[0] >= 'a' && made.family[0] <= 'z') made.family[0] = static_cast<char>(made.family[0] - 'a' + 'A');
            }
            made.category = fields.text("category", "");
            made.needs = fields.text("needs", "1 block");
            const double makes = fields.number("makes", 1);
            if (makes < 1 || makes > 1000 || makes != std::floor(makes)) wrong("'makes' should be a whole number of 1 or more");
            made.makes = static_cast<int>(makes);
            made.station = fields.text("station", "");
            made.whenMade = fields.text("when made", "");
            made.itemCounts = fields.text("item counts as", "");
            made.text = fields.text("text", "");
            made.hardness = fields.number("hardness", 1);
            made.weight = fields.number("weight", 1);
            if (made.hardness < 0 || made.weight < 0) wrong("'hardness' and 'weight' are times those of the substance, so 0 or more");
            made.others = fields.others();
            if (valueOf(&section, "model").empty()) wrong("A style needs a 'model'");
            styles.push_back(std::move(made));
            continue;
        }
        if (std::any_of(materials.begin(), materials.end(), [&](const SubstanceFound& one) { return one.name == section.name; })) wrong("There is already a substance named '" + section.name + "'");
        SubstanceFound made{.name = section.name};
        made.group = fields.text("group", "");
        if (made.group.empty() || made.group.find(' ') != std::string::npos) wrong("Say what kind of substance it is in one word, such as: group = rock");
        made.block = fields.text("block", section.name);
        const Section* block = find("block", made.block);
        if (!block) wrong("There is no [block " + made.block + "] for this substance");
        made.item = valueOf(block, "item");
        made.tool = fields.text("tool", valueOf(block, "tool"));
        const Section* item = find("item", made.item);
        made.title = fields.text("title", !valueOf(item, "title").empty() ? valueOf(item, "title") : !valueOf(block, "title").empty() ? valueOf(block, "title") : section.name);
        made.hardness = fields.number("hardness", numberIn(valueOf(block, "hardness")).value_or(0));
        made.weight = fields.number("weight", numberIn(valueOf(item, "weight")).value_or(0));
        made.blocks["block"] = {made.block};
        for (const auto& setting : section.settings) {
            if (!setting.key.starts_with("block ")) continue;
            (void)fields.find(setting.key);
            made.blocks[trimmed(setting.key.substr(6))] = listOf(setting.value);
        }
        fields.finish();
        materials.push_back(std::move(made));
        from.push_back(&section);
    }

    const auto line = [](const Section& of, const std::string& key, const std::string& value) { return Setting{key, value, of.file, of.line}; };
    // What is there already only gets to know what it is.
    for (std::size_t i = 0; i < materials.size(); ++i) {
        const SubstanceFound& one = materials[i];
        for (const auto& [style, names] : one.blocks) {
            for (const auto& name : names) {
                const auto found = there.find({"block", name});
                if (found == there.end()) {
                    if (std::none_of(styles.begin(), styles.end(), [&, &style = style](const StyleFound& each) { return each.name == style; })) throw ProjectError(from[i]->file, from[i]->line, "There is no [block " + name + "], and no [style " + style + "] to make it");
                    continue;
                }
                auto& settings = sections[found->second].settings;
                settings.push_back(line(*from[i], "style", style));
                settings.push_back(line(*from[i], "substance", one.group + " " + one.name));
            }
        }
    }
    std::vector<Section> made;
    for (const auto& style : styles) {
        const auto wrong = [&](const std::string& what) { throw ProjectError(style.from->file, style.from->line, what); };
        for (const auto& group : style.takes) {
            if (std::none_of(materials.begin(), materials.end(), [&](const SubstanceFound& one) { return one.group == group; })) wrong("There is no [substance] with 'group = " + group + "'");
        }
        for (const auto& material : materials) {
            if (std::find(style.takes.begin(), style.takes.end(), material.group) == style.takes.end()) continue;
            // The name of the block of this material in any style.
            const auto nameIn = [&](const StyleFound& of) {
                const auto own = material.blocks.find(of.name);
                return own != material.blocks.end() && !own->second.empty() ? own->second.front() : filled(of.block, material.name);
            };
            const std::string name = nameIn(style), title = filled(style.title, material.title);
            const bool own = !there.contains({"block", name});
            if (own) {
                Section block{.kind = "block", .name = name, .file = style.from->file, .line = style.from->line};
                const auto set = [&](const std::string& key, const std::string& value) { block.settings.push_back(line(*style.from, key, value)); };
                set("title", title);
                set("made of", material.block);
                set("style", style.name);
                set("substance", material.group + " " + material.name);
                if (!material.item.empty()) set("item", name);
                if (material.hardness > 0) set("hardness", shortNumber(material.hardness * style.hardness));
                if (material.hardness > 0 && !material.tool.empty()) set("tool", material.tool);
                for (const auto& other : style.others) {
                    std::erase_if(block.settings, [&](const Setting& usual) { return usual.key == other.key; });
                    block.settings.push_back(other);
                }
                made.push_back(std::move(block));
            } else {
                auto& settings = sections[there.at({"block", name})].settings;
                if (std::none_of(settings.begin(), settings.end(), [](const Setting& one) { return one.key == "style"; })) {
                    settings.push_back(line(*style.from, "style", style.name));
                    settings.push_back(line(*style.from, "substance", material.group + " " + material.name));
                }
            }
            // Without an item for the material, players cannot have it in any style.
            if (material.item.empty()) continue;
            if (!there.contains({"item", name})) {
                Section item{.kind = "item", .name = name, .file = style.from->file, .line = style.from->line};
                const auto set = [&](const std::string& key, const std::string& value) { item.settings.push_back(line(*style.from, key, value)); };
                set("title", title);
                if (!style.category.empty()) set("category", style.category);
                if (!style.text.empty()) set("text", style.text);
                if (material.weight > 0) set("weight", shortNumber(material.weight * style.weight));
                set("used up", "no");
                std::string counts;
                for (const auto& one : listOf(style.itemCounts)) {
                    if (one != name) counts += (counts.empty() ? "" : ", ") + one;
                }
                if (!counts.empty()) set("counts as", counts);
                set("when used", "build with " + name);
                made.push_back(std::move(item));
            }
            if (style.needs == "nothing" || there.contains({"recipe", name})) continue;
            std::string needs;
            for (const auto& need : listOf(style.needs)) {
                const auto [first, rest] = firstWord(need);
                const auto count = numberIn(first);
                std::string what = count ? trimmed(rest) : need;
                if (what == "block") what = material.item;
                else if (const auto other = std::find_if(styles.begin(), styles.end(), [&](const StyleFound& one) { return one.name == what; }); other != styles.end()) what = nameIn(*other);
                needs += (needs.empty() ? "" : ", ") + (count ? first + " " : "1 ") + what;
            }
            Section recipe{.kind = "recipe", .name = name, .file = style.from->file, .line = style.from->line};
            const auto set = [&](const std::string& key, const std::string& value) { recipe.settings.push_back(line(*style.from, key, value)); };
            set("title", title);
            set("family", style.family);
            set("exactly", "yes");
            set("needs", needs);
            set("makes", std::to_string(style.makes) + " " + name);
            if (!style.station.empty()) set("station", style.station);
            if (!style.whenMade.empty()) set("when made", style.whenMade);
            made.push_back(std::move(recipe));
        }
    }
    sections.insert(sections.end(), std::make_move_iterator(made.begin()), std::make_move_iterator(made.end()));
}

void useGrown(std::vector<Section>& sections) {
    std::vector<Section> made;
    for (auto& section : sections) {
        if (section.kind != "block") continue;
        const auto found = std::find_if(section.settings.begin(), section.settings.end(), [](const Setting& one) { return one.key == "grown"; });
        if (found == section.settings.end()) continue;
        if (found->value != "round") throw ProjectError(found->file, found->line, "'grown' can only be round");
        Setting round{"round", "yes", found->file, found->line};
        section.settings.erase(found);
        Section grown = section;
        grown.name += BlockKinds::grownName;
        const auto counts = std::find_if(grown.settings.begin(), grown.settings.end(), [](const Setting& one) { return one.key == "counts as"; });
        if (counts == grown.settings.end()) grown.settings.push_back({"counts as", section.name, round.file, round.line});
        else counts->value += ", " + section.name;
        grown.settings.push_back(std::move(round));
        made.push_back(std::move(grown));
    }
    sections.insert(sections.end(), std::make_move_iterator(made.begin()), std::make_move_iterator(made.end()));
}

Model madeOf(Model style, const Model& material, BlockLooks::Skins& skins) {
    if (material.parts.empty()) return style;
    const ModelPart& below = material.parts.front();
    const bool pixels = isCuboid(below) && below.skin;
    for (auto& part : style.parts) {
        part.color = below.color;
        part.transparency = std::max(part.transparency, below.transparency);
        if (!pixels || !isCuboid(part)) continue;
        const std::tuple key{std::array{part.position.x, part.position.y, part.position.z, part.size.x, part.size.y, part.size.z, below.position.x, below.position.y, below.position.z, below.size.x, below.size.y, below.size.z}, part.skin.get(), below.skin.get()};
        if (const auto known = skins.find(key); known != skins.end()) {
            part.skin = known->second.second;
            continue;
        }
        const auto before = part.skin;
        const int detail = part.skin ? detailOf(part) : detailOf(below), belowDetail = detailOf(below);
        Image skin = clearSkin(part, detail);
        const auto spots = spotsOf(part, detail);
        for (std::size_t i = 0; i < spots.size() && i * 4 < skin.pixels.size(); ++i) {
            if (!spots[i].used || spots[i].face < 0) continue;
            const Pixel at = pixelAt(below, static_cast<std::size_t>(spots[i].face), spots[i].point, belowDetail);
            const std::size_t under = static_cast<std::size_t>(std::clamp(at.y, 0, below.skin->height - 1)) * static_cast<std::size_t>(below.skin->width) + static_cast<std::size_t>(std::clamp(at.x, 0, below.skin->width - 1));
            skin.take(i, *below.skin, under);
            if (!before) continue;
            const int over = before->pixels[i * 4 + 3], left = skin.pixels[i * 4 + 3];
            const int all = over + left * (255 - over) / 255;
            for (std::size_t c = 0; c < 3 && all > 0; ++c) {
                skin.pixels[i * 4 + c] = static_cast<std::uint8_t>((before->pixels[i * 4 + c] * over + skin.pixels[i * 4 + c] * left * (255 - over) / 255) / all);
            }
            skin.pixels[i * 4 + 3] = static_cast<std::uint8_t>(all);
        }
        part.skin = std::make_shared<const Image>(std::move(skin));
        skins[key] = {{before, below.skin}, part.skin}; // the two are kept, so that nothing else gets their place in memory
    }
    return style;
}

} // namespace accursed

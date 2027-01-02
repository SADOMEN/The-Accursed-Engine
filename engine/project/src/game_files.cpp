// Made by AI
// Turns a game's text files into data. To add a new setting, read it in
// readObject, readScene or loadGame, and describe it in docs/making-a-game.md.

#include "accursed/project/game_files.hpp"

#include "accursed/commands/commands.hpp"
#include "accursed/project/joints.hpp"
#include "accursed/project/skin.hpp"
#include "accursed/world/geometry.hpp"
#include "styles.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <set>
#include <system_error>
#include <tuple>

namespace accursed {

namespace {

namespace fs = std::filesystem;

using Templates = std::map<std::string, Section>;

// The game's models, and the ones that take their place for now.
class Models {
public:
    Models(Assets& assets, const GameExtras& extras) : assets_(&assets), extra_(&extras) {}

    std::shared_ptr<const Model> get(const Setting& setting) {
        if (const auto found = extra_->models.find(setting.value); found != extra_->models.end()) return found->second;
        try {
            return assets_->model(setting.value);
        } catch (const ProjectError& error) {
            // A mistake inside of the model already says where it is.
            if (std::string(error.what()).starts_with("There is no model")) throw ProjectError(setting.file, setting.line, error.what());
            throw;
        }
    }

private:
    Assets* assets_;
    const GameExtras* extra_;
};

// Every [sound] of the game. They can be used in any scene, wherever they are written.
class Sounds {
public:
    explicit Sounds(Assets& assets) : assets_(&assets) {}

    void read(const std::vector<Section>& sections) {
        for (const auto& section : sections) {
            if (section.kind == "sound") add(section);
        }
    }

    // The name in a setting, or empty when it is not there.
    std::string named(Fields& fields, const std::string& key) const {
        const auto* setting = fields.find(key);
        if (!setting) return "";
        if (std::none_of(all.begin(), all.end(), [&](const Sound& sound) { return sound.name == setting->value; })) {
            throw ProjectError(setting->file, setting->line, "There is no sound named '" + setting->value + "'. Add a [sound " + setting->value + "]");
        }
        return setting->value;
    }

    std::vector<Sound> all;

private:
    void add(const Section& section);

    Assets* assets_;
};

// Settings on the object win over the ones from its template.
Section withTemplate(const Section& object, const Templates& templates) {
    const auto chosen = std::find_if(object.settings.begin(), object.settings.end(),
                                     [](const Setting& setting) { return setting.key == "template"; });
    if (chosen == object.settings.end()) return object;
    const auto found = templates.find(chosen->value);
    if (found == templates.end()) {
        throw ProjectError(chosen->file, chosen->line, "There is no template named '" + chosen->value + "'");
    }
    Section result = object;
    for (const auto& setting : found->second.settings) {
        const bool replaced = std::any_of(object.settings.begin(), object.settings.end(),
                                          [&](const Setting& own) { return own.key == setting.key; });
        if (!replaced) result.settings.push_back(setting);
    }
    return result;
}

CommandLine readCommands(Fields& fields, const std::string& key) {
    const auto* setting = fields.find(key);
    return setting ? CommandLine{setting->value, setting->file, setting->line} : CommandLine{};
}

// The other settings are named start + reach and start + strength.
Light readLight(Fields& fields, const std::string& colorKey, const std::string& start) {
    Light light{.color = fields.color(colorKey, {})};
    const auto number = [&](const std::string& key, double usual, bool zero, double most) {
        const double value = fields.number(key, usual);
        if (value < 0 || (value == 0 && !zero) || value > most) {
            const auto* setting = fields.find(key);
            throw ProjectError(setting->file, setting->line, "'" + key + (zero ? "' should be from 0 to " : "' should be more than 0 and at most ") +
                                                                 std::to_string(static_cast<int>(most)));
        }
        return value;
    };
    light.reach = number(start + "reach", light.reach, false, Light::furthest);
    light.strength = number(start + "strength", light.strength, true, 100);
    return light;
}

// The light of an object or a block, when it has one. A template can leave the
// color to whatever uses it.
std::optional<Light> readOwnLight(Fields& fields, bool isTemplate = false) {
    if (fields.find("light") || isTemplate) return readLight(fields, "light", "light ");
    for (const std::string key : {"light reach", "light strength"}) {
        if (const auto* setting = fields.find(key)) {
            throw ProjectError(setting->file, setting->line, "'" + key + "' also needs a color, such as 'light = orange'");
        }
    }
    return std::nullopt;
}

// A number that has to be from least to most.
double numberWithin(Fields& fields, const std::string& key, double usual, double least, double most) {
    const double value = fields.number(key, usual);
    if (value < least || value > most) {
        const auto* setting = fields.find(key);
        throw ProjectError(setting->file, setting->line, "'" + key + "' should be from " + std::to_string(static_cast<int>(least)) + " to " +
                                                             std::to_string(static_cast<int>(most)));
    }
    return value;
}

// The file is optional, so that a sound can be tested with captions before there is one.
void Sounds::add(const Section& section) {
    if (section.name.empty()) throw ProjectError(section.file, section.line, "A sound needs a name");
    if (std::any_of(all.begin(), all.end(), [&](const Sound& sound) { return sound.name == section.name; })) {
        throw ProjectError(section.file, section.line, "There is already a sound named '" + section.name + "'");
    }
    Fields fields(section);
    Sound sound{.name = section.name};
    sound.caption = fields.text("caption", "");
    sound.volume = numberWithin(fields, "volume", sound.volume, 0, Sound::mostVolume);
    sound.seconds = numberWithin(fields, "seconds", sound.seconds, 0, 3600);
    if (sound.seconds <= 0) throw ProjectError(section.file, section.line, "'seconds' should be more than 0");
    const auto* given = fields.find("file");
    const std::string name = given ? given->value : section.name + ".wav";
    if (given || assets_->find("sounds/" + name)) {
        try {
            sound.clip = assets_->sound(name);
        } catch (const ProjectError& error) {
            throw ProjectError(section.file, given ? given->line : section.line, error.what());
        }
    }
    sound.group = fields.text("group", sound.group);
    sound.loudness = fields.number("loudness", sound.loudness);
    sound.everywhere = fields.yes("everywhere", sound.everywhere);
    if (sound.loudness < 0 || sound.loudness > 1) throw ProjectError(section.file, section.line, "'loudness' should be from 0 to 1");
    fields.finish();
    all.push_back(std::move(sound));
}

// The natural light, at the top of a scene.
Daylight readDaylight(Fields& fields) {
    Daylight daylight;
    daylight.color = fields.color("daylight", daylight.color);
    daylight.strength = numberWithin(fields, "daylight strength", daylight.strength, 0, 100);
    daylight.shade = numberWithin(fields, "shade", daylight.shade, 0, 1);
    daylight.shadows = fields.yes("shadows", daylight.shadows);
    if (const auto* setting = fields.find("daylight from")) {
        const Vec3 from = fields.vector("daylight from", {});
        if (from == Vec3{}) throw ProjectError(setting->file, setting->line, "'daylight from' cannot be 0, 0, 0");
        daylight.from = from;
    }
    return daylight;
}

void readCopies(Fields& fields, ObjectData& object, const Vec3& usualSpacing) {
    if (const auto* setting = fields.find("copies")) {
        const Vec3 copies = fields.vector("copies", {1, 1, 1});
        double total = 1;
        for (const double count : {copies.x, copies.y, copies.z}) {
            if (count < 1 || count != std::floor(count)) {
                throw ProjectError(setting->file, setting->line, "'copies' should be whole numbers of 1 or more");
            }
            total *= count;
        }
        if (total > 100000) throw ProjectError(setting->file, setting->line, "That is more than 100000 copies");
        object.copies = {static_cast<int>(copies.x), static_cast<int>(copies.y), static_cast<int>(copies.z)};
    }
    object.spacing = fields.vector("spacing", usualSpacing);
    if (fields.find("on ground")) object.onGround = fields.yes("on ground", true);
    // Only for the scene editor: what is selected together, and what the mouse leaves alone.
    (void)fields.find("group");
    (void)fields.yes("locked", false);
}

// A [light name]: nothing to see, only light.
ObjectData readLamp(const Section& section) {
    Fields fields(section);
    ObjectData object{.name = section.name, .file = section.file, .line = section.line};
    object.placement.position = fields.vector("position", {});
    object.light = readLight(fields, "color", "");
    readCopies(fields, object, {1, 1, 1});
    fields.finish();
    return object;
}

// A block's turn, which has to be in steps of 90 degrees.
BlockTurn readBlockTurn(Fields& fields) {
    const Vec3 turn = fields.vector("turn", {});
    for (const double degrees : {turn.x, turn.y, turn.z}) {
        if (std::fmod(degrees, 90) != 0) {
            const auto* setting = fields.find("turn");
            throw ProjectError(setting->file, setting->line, "Blocks turn in steps of 90 degrees, so 'turn' should be numbers such as 0, 90, 180 or 270");
        }
    }
    return blockTurn(Turn{turn.x, turn.y, turn.z});
}

// The way a player or NPC faces: up or down, around, and leaning over.
Facing readFacing(Fields& fields) {
    const Vec3 turn = fields.vector("turn", {});
    if (!canLook(turn.x)) {
        const auto* setting = fields.find("turn");
        throw ProjectError(setting->file, setting->line, "Players and NPCs can look up to 90, which is straight up, and down to 270, which is straight down");
    }
    Facing facing{.across = turn.y, .up = turn.x, .lean = turn.z};
    const auto* tilts = fields.find("tilts");
    if (tilts && lowercase(tilts->value) != "head" && lowercase(tilts->value) != "body") throw ProjectError(tilts->file, tilts->line, "'tilts' should be head or body");
    facing.wholeBody = tilts && lowercase(tilts->value) == "body";
    return allowed(facing);
}

// What an object or a character can be heard doing.
void readSounds(Fields& fields, const Section& section, ObjectData& object, const Sounds& sounds, bool isTemplate) {
    object.sound = sounds.named(fields, "sound");
    object.soundEvery = numberWithin(fields, "sound every", 0, 0, 3600);
    if (object.soundEvery > 0 && object.soundEvery < 0.1) object.soundEvery = 0.1;
    if (object.soundEvery > 0 && object.sound.empty() && !isTemplate) throw ProjectError(section.file, section.line, "'sound every' also needs a 'sound'");
    object.touchSound = sounds.named(fields, "touch sound");
    object.stepSound = sounds.named(fields, "step sound");
    object.jumpSound = sounds.named(fields, "jump sound");
    object.chaseSound = sounds.named(fields, "chase sound");
    if ((!object.stepSound.empty() || !object.jumpSound.empty()) && !object.player && !object.npc && !isTemplate) {
        throw ProjectError(section.file, section.line, "Only a player or an NPC can have a 'step sound' or a 'jump sound'");
    }
    if (!object.chaseSound.empty() && !object.npc && !isTemplate) throw ProjectError(section.file, section.line, "Only an NPC can have a 'chase sound'");
}

ObjectData readObject(const Section& section, Models& models, const Sounds& sounds, bool isTemplate = false, std::set<std::string>* asked = nullptr) {
    Fields fields(section);
    ObjectData object{.name = section.name, .file = section.file, .line = section.line};
    (void)fields.find("template"); // already used by withTemplate

    object.placement.position = fields.vector("position", {});
    if (const auto* model = fields.find("model")) object.model = models.get(*model);
    if (const auto* scale = fields.find("scale")) {
        const double times = numberWithin(fields, "scale", 1, 0, 100);
        object.scale = times;
        if (times < 0.01) throw ProjectError(scale->file, scale->line, "'scale' should be at least 0.01");
        if (object.model) object.model = std::make_shared<const Model>(scaled(*object.model, times));
        else if (!isTemplate) throw ProjectError(scale->file, scale->line, "'scale' is for objects with a model. Use 'size' for a box");
    }
    if (const auto* controls = fields.find("controls")) {
        const std::string by = lowercase(controls->value);
        if (by != "player" && by != "npc") throw ProjectError(controls->file, controls->line, "'controls' should be player or npc");
        object.player = by == "player";
        object.npc = by == "npc";
        if (object.npc && !object.model && !isTemplate) throw ProjectError(controls->file, controls->line, "An NPC needs a model");
    }
    if (object.model && (object.player || object.npc)) {
        object.facing = readFacing(fields);
    } else {
        const Vec3 turn = fields.vector("turn", {});
        object.placement.turn = {turn.x, turn.y, turn.z};
        if (isTemplate) (void)fields.find("tilts");
    }
    object.animation = fields.text("animation", "");
    if (!object.animation.empty() && !object.model && !isTemplate) throw ProjectError(section.file, section.line, "Only an object with a model can have an animation");
    object.watches = numberWithin(fields, "watches", object.watches, 0, 1000);
    object.ownSize = fields.find("size") != nullptr;
    object.ownSpacing = fields.find("spacing") != nullptr;
    const Vec3 size = fields.vector("size", object.model ? boundsOf(*object.model).size() : Vec3{1, 1, 1});

    Look look{.color = fields.color("color", {0.8f, 0.8f, 0.8f}), .size = size};
    look.layer = static_cast<int>(std::clamp(fields.number("layer", 0), -1e6, 1e6));
    object.light = readOwnLight(fields, isTemplate);
    look.glow = fields.yes("glows", object.light.has_value());
    if (fields.yes("visible", true)) object.look = look;

    readSounds(fields, section, object, sounds, isTemplate);
    object.touched = readCommands(fields, "when touched");
    object.used = readCommands(fields, "when used");
    object.hit = readCommands(fields, "when hit");
    object.starts = fields.yes("starts", true);
    const bool touchable = !object.touched.text.empty() || !object.touchSound.empty();
    object.wanders = numberWithin(fields, "wanders", 0, 0, 1000);
    object.chases = numberWithin(fields, "chases", 0, 0, 1000);
    object.hops = numberWithin(fields, "hops", 0, 0, 100);
    object.swims = fields.yes("swims", false);
    if (object.swims && !object.npc && !isTemplate) throw ProjectError(section.file, section.line, "Only an object with 'controls = npc' can have 'swims'");
    if (object.hops > 0 && !object.npc && !isTemplate) throw ProjectError(section.file, section.line, "Only an object with 'controls = npc' can have 'hops'");
    object.ethereal = fields.yes("ethereal", false);
    object.squeezes = fields.yes("squeezes", false);
    if ((object.ethereal || object.squeezes) && !object.npc && !isTemplate) throw ProjectError(section.file, section.line, "Only an object with 'controls = npc' can have 'ethereal' or 'squeezes'");
    object.mind = lowercase(fields.text("mind", ""));
    object.group = fields.text("group", "");
    if (const auto* setting = fields.find("chases when")) object.chasesWhen = {setting->value, setting->file, setting->line};
    object.needsToSee = fields.yes("needs to see", false);
    if (!object.mind.empty() && !object.npc && !isTemplate) throw ProjectError(section.file, section.line, "Only an object with 'controls = npc' can have a 'mind'");
    if ((object.wanders > 0 || object.chases > 0) && !object.npc && !isTemplate) {
        throw ProjectError(section.file, section.line, "Only an object with 'controls = npc' can have 'wanders' or 'chases'");
    }
    if (object.npc) object.speed = 3;
    object.speed = fields.number("speed", object.speed);
    object.jump = fields.number("jump", object.jump);
    const double climbs = numberWithin(fields, "climbs", object.player || object.npc ? 0.5 : 0, 0, 5);
    object.sprint = numberWithin(fields, "sprint", object.sprint, 1, 10);

    // Players move and touchable things can be touched, unless told otherwise.
    const std::string usual = object.player || object.npc ? "moving"
                              : touchable ? "sensor" : !object.hit.text.empty() ? "still" : "none";
    const std::string kind = lowercase(fields.text("body", usual));
    Body body{.size = size};
    body.velocity = fields.vector("velocity", {});
    body.bounce = fields.number("bounce", body.bounce);
    body.friction = fields.number("friction", body.friction);
    body.gravity = fields.number("gravity", body.gravity);
    body.passes = object.player || object.npc; // so nobody can stand in the way
    body.climbs = climbs;
    if (kind == "still") body.kind = BodyKind::still;
    else if (kind == "moving") body.kind = BodyKind::moving;
    else if (kind == "sensor") body.kind = BodyKind::sensor;
    else if (kind != "none") {
        const auto* setting = fields.find("body");
        throw ProjectError(setting->file, setting->line, "'body' should be still, moving, sensor or none");
    }
    if (kind == "none" && !object.hit.text.empty()) throw ProjectError(section.file, section.line, "An object with 'when hit' cannot have 'body = none'");
    if (kind != "none") object.body = body;
    if (object.player && kind != "moving") {
        throw ProjectError(section.file, section.line, "A player needs 'body = moving'");
    }
    if (touchable && kind == "none") {
        throw ProjectError(section.file, section.line, std::string("An object with '") + (object.touchSound.empty() ? "when touched" : "touch sound") + "' cannot have 'body = none'");
    }

    readCopies(fields, object, size);
    object.others = fields.others();
    if (asked) *asked = fields.asked();
    return object;
}

void addTemplate(Templates& templates, const Section& section, Models& models, const Sounds& sounds) {
    if (section.name.empty()) throw ProjectError(section.file, section.line, "A template needs a name");
    for (const auto& setting : section.settings) {
        if (setting.key == "template") {
            throw ProjectError(setting.file, setting.line, "A template cannot use another template");
        }
    }
    (void)readObject(section, models, sounds, true); // so mistakes show even before it is used
    if (!templates.emplace(section.name, section).second) {
        throw ProjectError(section.file, section.line, "There is already a template named '" + section.name + "'");
    }
}

// How much one sees through all of it, from 0 to 100. Without it, each part of the model has its own.
void readTransparency(Fields& fields, BlockKind& kind) {
    const auto* setting = fields.find("transparency");
    if (!setting) return;
    const double value = fields.number("transparency", 0);
    if (!(value >= 0 && value <= 100)) throw ProjectError(setting->file, setting->line, "'transparency' should be from 0 to 100");
    for (auto& part : kind.parts) part.clear = static_cast<float>(value / 100);
}

// A [fluid name] is a kind of block for each height it can have, from 1 to 8. What it does is up to
// the part that takes care of fluids.
void addFluid(BlockKinds& kinds, const Section& section, Models& models) {
    if (section.name.empty()) throw ProjectError(section.file, section.line, "A fluid needs a name");
    Fields fields(section);
    BlockKind full = plainBlock(section.name, fields.color("color", {0.2f, 0.4f, 0.8f}));
    if (const auto* setting = fields.find("model")) full.parts = lookOf(*models.get(*setting), {}).parts;
    readTransparency(fields, full);
    full.solid = false;
    full.fluid = section.name;
    const auto light = readOwnLight(fields);
    for (int amount = 1; amount <= mostFluid; ++amount) {
        BlockKind kind = full;
        kind.name += " " + std::to_string(amount);
        if (kinds.find(kind.name)) throw ProjectError(section.file, section.line, "There is already a fluid named '" + section.name + "'");
        kind.amount = amount;
        for (auto& part : kind.parts) {
            part.position.y *= static_cast<double>(amount) / mostFluid;
            part.size.y *= static_cast<double>(amount) / mostFluid;
        }
        kind.light = light;
        kinds.add(std::move(kind));
    }
}

bool isBlock(const Section& section) { return section.kind == "block" || section.kind == "tile"; }

// The same model in other colors, so that one flower can be a hundred. 'colors = petal #FF0000, leaf #00FF00'
// is about every part with a name that starts like that.
Model paint(const Section& section, Fields& fields, Model model) {
    std::istringstream pieces(fields.text("colors", ""));
    for (std::string piece; std::getline(pieces, piece, ',');) {
        const auto [name, color] = firstWord(piece);
        const Section one{.settings = {{"color", trimmed(color), section.file, section.line}}};
        const Color wanted = Fields(one).color("color", {});
        bool any = false;
        for (auto& part : model.parts) {
            if (!part.name.starts_with(name)) continue;
            part.color = wanted;
            any = true;
        }
        if (!any) throw ProjectError(section.file, section.line, "The model has no part with a name that starts with '" + name + "'");
    }
    return model;
}

// Blocks that join with what is next to them, such as a fence: 'joins = fence, solid', and 'part rail = left' for every
// part of the model with a name that starts like that. It is only there then.
std::vector<std::string> namesIn(Fields& fields, const std::string& setting) {
    std::vector<std::string> all;
    std::istringstream names(fields.text(setting, ""));
    for (std::string one; std::getline(names, one, ',');) {
        if (!trimmed(one).empty()) all.push_back(trimmed(one));
    }
    return all;
}
// Which parts of a model turn. They can reach out of the block, such as a large cogwheel.
bool startsWithOne(const std::string& name, const std::vector<std::string>& starts) {
    return std::any_of(starts.begin(), starts.end(), [&](const std::string& start) { return name.starts_with(start); });
}
void readJoins(const Section& section, Fields& fields, const Model& model, BlockKind& kind) {
    kind.joins = namesIn(fields, "joins");
    if (kind.joins.empty()) return;
    std::vector<int> rules(model.parts.size(), -1);
    std::vector<std::size_t> how(model.parts.size(), 0); // how much of its name a rule has matched
    for (const auto& setting : section.settings) {
        if (!setting.key.starts_with("part ")) continue;
        const std::string part = trimmed(setting.key.substr(5));
        (void)fields.find(setting.key);
        if (kind.rules.size() >= mostJoinRules) throw ProjectError(setting.file, setting.line, "A block can have at most " + std::to_string(mostJoinRules) + " parts with a condition");
        try {
            kind.rules.push_back(readJoinRule(setting.value));
        } catch (const std::invalid_argument& problem) {
            throw ProjectError(setting.file, setting.line, problem.what());
        }
        bool any = false;
        for (std::size_t i = 0; i < model.parts.size(); ++i) {
            if (!model.parts[i].name.starts_with(part)) continue;
            any = true;
            if (part.size() < how[i]) continue; // the longest name counts
            how[i] = part.size();
            rules[i] = static_cast<int>(kind.rules.size()) - 1;
        }
        if (!any) throw ProjectError(setting.file, setting.line, "The model has no part with a name that starts with '" + part + "'");
    }
    // One part of the model can be several here.
    kind.parts.clear();
    for (std::size_t i = 0; i < model.parts.size(); ++i) {
        Model one = model;
        one.parts = {model.parts[i]};
        for (auto& piece : lookOf(one, {}).parts) {
            kind.parts.push_back(std::move(piece));
            kind.partRules.push_back(rules[i]);
        }
    }
}

// A [block name] or [tile name]: one kind of block, one meter wide.
void addKind(BlockKinds& kinds, std::map<std::string, BlockSounds>& kindSounds, BlockLooks& looks, const Section& section, Models& models, const Sounds& sounds) {
    if (section.name.empty()) throw ProjectError(section.file, section.line, "A " + section.kind + " needs a name");
    if (kinds.find(section.name)) {
        throw ProjectError(section.file, section.line, "There is already a block or tile named '" + section.name + "'");
    }
    if (kinds.count() >= 60000) throw ProjectError(section.file, section.line, "That is too many kinds of blocks");
    Fields fields(section);
    BlockKind kind = plainBlock(section.name, fields.color("color", {0.55f, 0.57f, 0.62f}));
    if (const auto* setting = fields.find("model")) {
        const auto model = models.get(*setting);
        const auto turning = namesIn(fields, "turns parts");
        Model still = *model;
        std::erase_if(still.parts, [&](const auto& part) { return startsWithOne(part.name, turning); });
        if (!turning.empty() && still.parts.size() == model->parts.size()) throw ProjectError(setting->file, setting->line, "The model has no part with a name that starts with what 'turns parts' says");
        const Bounds bounds = still.parts.empty() ? Bounds{{0, 0, 0}, {0, 0, 0}} : boundsOf(still);
        constexpr double spare = 0.001;
        if (bounds.low.x < -0.5 - spare || bounds.low.y < -spare || bounds.low.z < -0.5 - spare || bounds.high.x > 0.5 + spare ||
            bounds.high.y > 1 + spare || bounds.high.z > 0.5 + spare) {
            throw ProjectError(setting->file, setting->line, "'" + setting->value + "' does not fit in one block, which is 1 x 1 x 1 meters");
        }
        Model painted = paint(section, fields, *model);
        if (const auto* of = fields.find("made of")) {
            const auto found = looks.models.find(of->value);
            if (found == looks.models.end()) throw ProjectError(of->file, of->line, "There is no block '" + of->value + "' with a model above this one");
            painted = madeOf(std::move(painted), found->second, *looks.skins);
        }
        looks.models[section.name] = painted;
        kind.parts = lookOf(painted, {}).parts;
        kind.glow = lightsOf(painted, {});
        if (!turning.empty()) {
            // One part of the model can be several here.
            kind.parts.clear();
            for (const auto& part : painted.parts) {
                Model one = painted;
                one.parts = {part};
                for (auto& piece : lookOf(one, {}).parts) {
                    kind.parts.push_back(std::move(piece));
                    kind.turning.push_back(startsWithOne(part.name, turning));
                }
            }
        }
        if (!turning.empty() && fields.find("joins")) throw ProjectError(setting->file, setting->line, "A block cannot have both 'joins' and 'turns parts'");
        readJoins(section, fields, painted, kind);
    } else if (const auto* colors = fields.find("colors")) throw ProjectError(colors->file, colors->line, "'colors' needs a 'model' with parts");
    readTransparency(fields, kind);
    kind.solid = fields.yes("solid", true);
    kind.round = fields.yes("round", false);
    kind.bars = fields.yes("bars", false);
    kind.countsAs = namesIn(fields, "counts as");
    // What it is made of, for whatever has to choose between materials: 'substance = rock granite', 'style = bricks'.
    std::tie(kind.materialGroup, kind.material) = firstWord(fields.text("substance", ""));
    kind.material = trimmed(kind.material);
    kind.style = fields.text("style", kind.material.empty() ? "" : "block");
    if (!kind.materialGroup.empty() && kind.material.empty()) throw ProjectError(section.file, section.line, "'substance' should be its kind and its name, such as: substance = rock granite");
    kind.light = readOwnLight(fields);
    kind = turned(std::move(kind), readBlockTurn(fields));
    kindSounds[section.name] = {sounds.named(fields, "dig sound"), sounds.named(fields, "build sound"), fields.text("item", ""), fields.text("when used", ""), fields.text("when dug", ""), fields.text("when found", ""), fields.text("bonus", ""), fields.text("title", "")};
    BlockSounds& made = kindSounds[section.name];
    made.hardness = fields.number("hardness", 0);
    made.tool = fields.text("tool", "");
    made.facesAway = fields.text("faces builder", "no") == "away";
    made.facesTouched = fields.text("faces builder", "no") == "touched";
    made.facesBuilder = made.facesAway || made.facesTouched || fields.yes("faces builder", false);
    made.toolLevel = static_cast<int>(fields.number("tool level", 0));
    made.tree = fields.text("tree", "");
    if (!made.tree.empty() && made.tree != "trunk" && made.tree != "leaves") throw ProjectError(section.file, section.line, "'tree' should be trunk or leaves");
    made.held = fields.text("held by", "");
    if (!made.held.empty() && made.held != "above" && made.held != "below" && made.held != "any") throw ProjectError(section.file, section.line, "'held by' should be above, below or any");
    if (made.hardness < 0 || made.hardness > 10000) throw ProjectError(section.file, section.line, "'hardness' should be from 0 to 10000 seconds");
    if (made.toolLevel < 0) throw ProjectError(section.file, section.line, "'tool level' should be 0 or more");
    if (made.toolLevel > 0 && made.tool.empty()) throw ProjectError(section.file, section.line, "'tool level' needs a 'tool', such as: tool = pick");
    if (!made.tool.empty() && made.hardness == 0) throw ProjectError(section.file, section.line, "'tool' needs a 'hardness', because without one the block is dug at once");
    if (!kindSounds[section.name].bonus.empty() && kindSounds[section.name].item.empty()) throw ProjectError(section.file, section.line, "'bonus' needs an 'item' to give more of");
    fields.finish();
    kinds.add(std::move(kind));
}

LandscapeData readLandscape(const Section& section, std::shared_ptr<const BlockKinds> kinds) {
    if (kinds->count() == 0) throw ProjectError(section.file, section.line, "A landscape needs a [block ...] or [tile ...] to be made of");
    Fields fields(section);
    LandscapeData data{.kinds = std::move(kinds), .file = section.file, .line = section.line};
    LandscapeSettings& s = data.settings;
    const auto whole = [&](const std::string& key, int usual, int least, int most) {
        const double value = fields.number(key, usual);
        if (value != std::floor(value) || value < least || value > most) {
            const auto* setting = fields.find(key);
            throw ProjectError(setting->file, setting->line, "'" + key + "' should be a whole number from " + std::to_string(least) +
                                                                 " to " + std::to_string(most));
        }
        return static_cast<int>(value);
    };
    const auto block = [&](const std::string& key, BlockId usual) {
        const auto* setting = fields.find(key);
        if (!setting) return usual;
        auto id = data.kinds->find(setting->value);
        if (!id) id = data.kinds->find(setting->value + " " + std::to_string(mostFluid));
        if (!id) throw ProjectError(setting->file, setting->line, "There is no block or tile named '" + setting->value + "'");
        return *id;
    };
    s.shape = lowercase(fields.text("shape", s.shape));
    s.seed = static_cast<std::uint32_t>(whole("seed", 1, 0, 1000000000));
    s.ground = whole("ground", s.ground, -1000, 1000);
    s.hills = whole("hills", s.hills, 0, 100);
    s.width = whole("hill width", static_cast<int>(s.width), 4, 10000);
    s.depth = whole("depth", s.depth, 1, 256);
    s.topsoil = whole("topsoil", s.topsoil, 0, 100);
    s.caves = fields.yes("caves", s.caves);
    s.surface = block("surface", 1);
    s.under = block("under", s.surface);
    s.deep = block("deep", s.under);
    s.core = block("core", s.deep);
    s.coreDepth = whole("core depth", s.coreDepth, 0, 256);
    s.version = whole("version", s.version, 1, 1000000);
    s.roof = whole("roof", s.roof, 0, 200);
    s.roofLight = block("roof light", air);
    s.islands = whole("islands", s.islands, 0, 1000);
    s.sea = block("sea", air);
    s.seaLevel = whole("sea level", s.ground, -1000, 1000);
    data.view = whole("view", static_cast<int>(data.view), 16, 256);
    data.buildCarried = lowercase(fields.text("build", "")) == "carried";
    if (!data.buildCarried) data.build = fields.yes("build", data.build);
    data.outline = fields.yes("outline", data.outline);
    s.daylightReach = numberWithin(fields, "daylight reach", 8, 0, 64);
    fields.finish();
    return data;
}

SceneData readScene(const std::vector<Section>& sections, const std::string& name, Templates templates,
                    BlockKinds kinds, std::map<std::string, BlockSounds> kindSounds, BlockLooks looks, Models& models, const Sounds& sounds, std::vector<OtherSection>& others) {
    const Section& top = sections.front();
    Fields fields(top);
    SceneData scene{.name = name, .file = top.file};
    const auto optional = [&](const std::string& key) -> std::optional<std::string> {
        const auto* setting = fields.find(key);
        return setting ? std::optional(setting->value) : std::nullopt;
    };
    scene.environment.environment = fields.text("environment", "");
    if (scene.environment.environment.empty()) {
        throw ProjectError(top.file, 1, "A scene needs a line such as 'environment = 2D'");
    }
    scene.environment.style = optional("style");
    scene.environment.space = optional("space");
    scene.environment.layout = optional("layout");
    scene.environment.regions = optional("regions");
    scene.environment.lookup = optional("lookup");
    scene.camera = fields.text("camera", "");
    scene.cameraTurns = fields.yes("camera turns", true);
    scene.background = fields.color("background", scene.background);
    if (fields.find("cave background")) scene.caveBackground = fields.color("cave background", {});
    scene.daylight = readDaylight(fields);
    if (fields.find("gravity")) scene.gravity = fields.vector("gravity", {});
    scene.lookAt = fields.vector("look at", {});
    const bool hasFallLimit = fields.find("fall limit") != nullptr;
    scene.fallLimit = fields.number("fall limit", scene.fallLimit);
    scene.keeps = fields.yes("keeps", false);
    scene.title = fields.text("title", "");
    scene.regionOf = fields.text("region of", "");
    if (!scene.regionOf.empty()) {
        const double number = fields.number("region", 0);
        if (number < 1 || number > 1000 || number != std::floor(number)) throw ProjectError(top.file, 1, "'region' should be a whole number from 1 to 1000, another one for each scene, and always the same for this one");
        scene.region = static_cast<int>(number);
        scene.scale = numberWithin(fields, "scale", 1, 0.01, 100);
        scene.pull = numberWithin(fields, "pull", 1, 0.02, 10);
    }
    scene.others = fields.others();

    for (const auto& section : sections) {
        if (section.kind == "template") addTemplate(templates, section, models, sounds);
        if (isBlock(section)) addKind(kinds, kindSounds, looks, section, models, sounds);
        if (section.kind == "fluid") throw ProjectError(section.file, section.line, "[fluid] belongs in game.txt");
    }
    const auto allKinds = std::make_shared<const BlockKinds>(std::move(kinds));
    for (const auto& section : sections) {
        if (section.kind.empty() || section.kind == "template" || section.kind == "sound" || isBlock(section)) continue;
        if (section.kind == "landscape") {
            if (scene.landscape) throw ProjectError(section.file, section.line, "A scene can only have one [landscape]");
            scene.landscape = readLandscape(section, allKinds);
            scene.landscape->sounds = kindSounds;
            scene.landscape->settings.scene = name;
            continue;
        }
        if (section.kind == "light") {
            scene.objects.push_back(readLamp(section));
            continue;
        }
        if (section.kind != "object") {
            others.push_back({name, section});
            continue;
        }
        scene.objects.push_back(readObject(withTemplate(section, templates), models, sounds));
    }
    for (auto& object : scene.objects) {
        if (!scene.landscape && object.onGround.value_or(false)) {
            throw ProjectError(object.file, object.line, "'on ground' needs a scene with a [landscape]");
        }
        object.onGround = scene.landscape && object.onGround.value_or(object.player || object.npc);
    }
    // Nobody should start again while still walking around in a cave.
    if (scene.landscape && !hasFallLimit) {
        scene.fallLimit = scene.landscape->settings.ground - scene.landscape->settings.hills - scene.landscape->settings.depth - 30;
    }
    return scene;
}


} // namespace

std::string sceneNames(const GameData& game) {
    std::string names;
    for (const auto& [name, scene] : game.scenes) names += (names.empty() ? "" : ", ") + name;
    return names;
}

std::string usualObjectSettings() {
    const auto assets = openAssets({});
    const GameExtras none;
    Models models(*assets, none);
    std::set<std::string> asked;
    (void)readObject({}, models, Sounds(*assets), true, &asked); // it asks for each one it knows
    std::string names;
    for (const auto& name : asked) names += (names.empty() ? "" : ", ") + name;
    return names;
}

std::string usualSceneSettings() {
    return "environment, style, space, layout, regions, lookup, camera, background, cave background, daylight, daylight strength, daylight from, "
           "shade, shadows, gravity, look at, fall limit, keeps";
}

std::string readTextFile(const fs::path& path, const std::string& name) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw ProjectError("Could not open " + name);
    return {std::istreambuf_iterator<char>(file), {}};
}

namespace {

// Measured from the middle of the body, which reaches down half its height.
Vec3 offsetOf(const ObjectData& object, bool zIsHeight) {
    const Bounds bounds = boundsOf(*object.model);
    const Vec3 middle = bounds.middle(), size = object.look->size;
    return {middle.x, bounds.low.y + (zIsHeight ? size.z : size.y) / 2, middle.z};
}

} // namespace

Rig rigLike(const ObjectData& object, const Model& model, bool zIsHeight) {
    Rig rig = rigOf(model, offsetOf(object, zIsHeight));
    if (zIsHeight) rig = accursed::swapUp(std::move(rig));
    if (object.light) rig.lights.push_back({-1, *object.light});
    return rig;
}

ObjectData fitted(ObjectData object, bool zIsHeight) {
    if (!object.model || !object.look) return object;
    using namespace geometry;
    if (zIsHeight && !object.ownSize) {
        object.look->size = swapUp(object.look->size);
        if (object.body) object.body->size = object.look->size;
    }
    if (!object.ownSpacing) object.spacing = object.look->size;
    const Vec3 offset = offsetOf(object, zIsHeight);
    if (object.moves()) {
        Rig rig = rigOf(*object.model, offset);
        if (zIsHeight) rig = accursed::swapUp(std::move(rig));
        Posed still = posed(rig, {}, object.facing);
        object.look->parts = std::move(still.parts);
        object.glow = std::move(still.lights);
        if (object.light) rig.lights.push_back({-1, *object.light});
        object.rig = std::make_shared<const Rig>(std::move(rig));
        // It can face any way, so it takes up as much room to the front as to the side.
        if (object.body && !object.ownSize && (object.player || object.npc)) {
            double& across = object.body->size.x;
            double& along = zIsHeight ? object.body->size.y : object.body->size.z;
            across = along = (across + along) / 2;
        }
        return object;
    }
    Look look = lookOf(*object.model, offset);
    object.glow = lightsOf(*object.model, offset);
    if (zIsHeight) {
        for (auto& part : look.parts) part = accursed::swapUp(part);
        for (auto& light : object.glow) light = accursed::swapUp(light);
    }
    object.look->parts = std::move(look.parts);
    return object;
}

std::vector<Placement> placesOf(const ObjectData& object, const Landscape* landscape) {
    std::vector<Placement> places;
    for (int x = 0; x < object.copies.at(0); ++x) {
        for (int y = 0; y < object.copies.at(1); ++y) {
            for (int z = 0; z < object.copies.at(2); ++z) {
                Placement place = object.placement;
                place.position.x += x * object.spacing.x;
                place.position.y += y * object.spacing.y;
                place.position.z += z * object.spacing.z;
                if (landscape && object.onGround.value_or(false)) {
                    // On the highest ground anywhere under it.
                    const Vec3 size = object.body ? object.body->size : object.look ? object.look->size : Vec3{};
                    const Vec3 half{size.x / 2 - 0.001, 0, size.z / 2 - 0.001};
                    const BlockPlace first = blockAt(geometry::minus(place.position, half)), last = blockAt(geometry::plus(place.position, half));
                    int top = landscape->surface(first.x, first.z);
                    for (int bz = first.z; bz <= last.z; ++bz) {
                        for (int bx = first.x; bx <= last.x; ++bx) top = std::max(top, landscape->surface(bx, bz));
                    }
                    place.position.y += top + size.y / 2;
                }
                places.push_back(place);
            }
        }
    }
    return places;
}

// A line of [controls], such as "jump = space, pad a".
static void setKeys(std::vector<GameAction>& actions, const Setting& setting) {
    const auto action = std::find_if(actions.begin(), actions.end(), [&](const GameAction& other) { return other.name == setting.key; });
    if (action == actions.end()) {
        std::string names;
        for (const auto& other : actions) names += (names.empty() ? "" : ", ") + other.name;
        throw ProjectError(setting.file, setting.line, "Players cannot '" + setting.key + "'. The choices are: " + names);
    }
    try {
        action->keys = parseKeys(setting.value);
    } catch (const InputError& error) {
        throw ProjectError(setting.file, setting.line, error.what());
    }
}

static GameInfo infoOf(const std::vector<Section>& sections, Fields& fields) {
    GameInfo info;
    info.title = fields.text("title", info.title);
    if (const auto* setting = fields.find("window")) {
        const Vec3 window = fields.vector("window", {});
        if (window.x < 100 || window.y < 100 || window.x > 10000 || window.y > 10000) {
            throw ProjectError(setting->file, setting->line, "'window' should be a width and height such as 1280, 720");
        }
        info.width = static_cast<int>(window.x);
        info.height = static_cast<int>(window.y);
    }
    for (const auto& section : sections) {
        if (section.kind != "modules") continue;
        for (const auto& setting : section.settings) info.modules[setting.key] = setting.value;
    }
    return info;
}

// Puts the sections of add/<name>.txt, from every folder, with those of a file. One with a name
// that is there already only changes the settings it has.
static void addTo(std::vector<Section>& sections, const Assets& assets, const std::string& name) {
    for (const auto& folder : assets.folders()) {
        const fs::path file = folder / "add" / toPath(name + ".txt");
        std::error_code none;
        if (!fs::is_regular_file(file, none)) continue;
        const std::string shown = file.lexically_relative(assets.folders().front()).generic_string();
        for (auto& more : parseText(readTextFile(file, shown), shown)) {
            const auto same = std::find_if(sections.begin(), sections.end(), [&](const Section& one) { return one.kind == more.kind && one.name == more.name; });
            if (same == sections.end() || (!more.kind.empty() && more.name.empty())) {
                sections.push_back(std::move(more));
                continue;
            }
            for (auto& setting : more.settings) {
                std::erase_if(same->settings, [&](const Setting& old) { return old.key == setting.key; });
                same->settings.push_back(std::move(setting));
            }
        }
    }
}

GameInfo readGameInfo(const fs::path& folder) {
    if (!fs::exists(folder / "game.txt")) throw ProjectError("There is no game.txt in " + toText(folder));
    const auto sections = parseText(readTextFile(folder / "game.txt", "game.txt"), "game.txt");
    Fields fields(sections.front());
    return infoOf(sections, fields);
}

GameData loadGame(const fs::path& folder, const GameExtras& extras) {
    if (!fs::exists(folder / "game.txt")) {
        throw ProjectError("There is no game.txt in " + toText(folder));
    }
    const std::shared_ptr<Assets> own = extras.assets ? nullptr : openAssets({folder});
    Assets& assets = extras.assets ? *extras.assets : *own;
    auto sections = parseText(readTextFile(folder / "game.txt", "game.txt"), "game.txt");
    addTo(sections, assets, "game");
    useStyles(sections);
    useGrown(sections);

    GameData game;
    game.folder = folder;
    game.actions = usualActions();
    Fields fields(sections.front());
    const GameInfo info = infoOf(sections, fields);
    game.title = info.title;
    game.width = info.width;
    game.height = info.height;
    game.modules = info.modules;

    // Every file first, because sounds can be used before the place where they are written.
    struct SceneText {
        std::string name;
        std::vector<Section> sections;
    };
    std::vector<SceneText> scenes;
    for (const auto& file : assets.list("scenes", {".txt"})) {
        const std::string name = toText(toPath(file).stem());
        if (!extras.scenes.contains(name)) scenes.push_back({name, parseText(readTextFile(*assets.find(file), file), file)});
    }
    for (const auto& [name, text] : extras.scenes) scenes.push_back({name, parseText(text, name)});
    for (auto& scene : scenes) addTo(scene.sections, assets, scene.name);
    for (const auto& file : assets.list("add", {".txt"})) {
        const std::string name = toText(toPath(file).stem());
        if (name != "game" && std::none_of(scenes.begin(), scenes.end(), [&](const SceneText& scene) { return scene.name == name; })) throw ProjectError(file, 1, "There is no scene named '" + name + "' to add to");
    }
    Sounds sounds(assets);
    sounds.read(sections);
    for (const auto& scene : scenes) sounds.read(scene.sections);

    Templates templates;
    Models models(assets, extras);
    BlockKinds kinds;
    std::map<std::string, BlockSounds> kindSounds;
    BlockLooks looks;
    for (const auto& section : sections) {
        if (section.kind.empty() || section.kind == "sound" || section.kind == "modules") continue;
        if (section.kind == "template") {
            addTemplate(templates, section, models, sounds);
        } else if (isBlock(section)) {
            addKind(kinds, kindSounds, looks, section, models, sounds);
        } else if (section.kind == "controls") {
            for (const auto& setting : section.settings) setKeys(game.actions, setting);
        } else {
            game.others.push_back({"", section});
        }
    }

    // After the blocks, so that those have the first numbers.
    for (const auto& section : sections) {
        if (section.kind == "fluid") addFluid(kinds, section, models);
    }

    for (const auto& scene : scenes) {
        game.scenes.emplace(scene.name, readScene(scene.sections, scene.name, templates, kinds, kindSounds, looks, models, sounds, game.others));
    }
    for (auto& [name, scene] : game.scenes) {
        if (scene.regionOf.empty()) continue;
        const auto whole = game.scenes.find(scene.regionOf);
        const auto wrong = [&file = scene.file](const std::string& what) { throw ProjectError(file, 1, what); };
        if (whole == game.scenes.end() || !whole->second.regionOf.empty() || !whole->second.landscape) wrong("'region of' should be the name of a scene with a [landscape]");
        if (!scene.landscape) wrong("A region needs a [landscape] of its own");
        if (!scene.objects.empty()) wrong("Objects of a region belong in the scene that it is a region of");
        LandscapeSettings& settings = whole->second.landscape->settings;
        for (const auto& other : settings.regions) {
            if (other.region == scene.region) wrong("The scene '" + other.scene + "' is region " + std::to_string(scene.region) + " already");
        }
        LandscapeSettings region = scene.landscape->settings;
        region.region = scene.region;
        region.version = settings.version;
        settings.regions.push_back(std::move(region));
        scene.objects = whole->second.objects; // whatever is there can be here too
    }
    game.sounds = std::move(sounds.all);
    game.clips = loadClips(assets);
    if (game.scenes.empty()) throw ProjectError("There are no scenes. Add a .txt file to the scenes folder");

    const auto* start = fields.find("start");
    fields.finish();
    if (!extras.start.empty()) {
        if (!game.scenes.contains(extras.start)) throw ProjectError("There is no scene named '" + extras.start + "'. The choices are: " + sceneNames(game));
        game.start = extras.start;
        game.startsElsewhere = true;
    } else if (start) {
        if (!game.scenes.contains(start->value)) {
            throw ProjectError(start->file, start->line, "There is no scene named '" + start->value +
                                                             "'. The choices are: " + sceneNames(game));
        }
        game.start = start->value;
    } else if (game.scenes.size() == 1) {
        game.start = game.scenes.begin()->first;
    } else {
        throw ProjectError("game.txt needs a line such as 'start = " + game.scenes.begin()->first + "'");
    }

    return game;
}

} // namespace accursed

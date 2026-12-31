// Made by AI
#include "accursed/day/day.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "accursed/blocks/blocks.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/project/project.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double sunrise = 6, sunset = 19;  // hours
constexpr double turning = 1.2;             // hours before and after those in which the light changes
constexpr double skyAway = 420;             // meters to the sun, the moon and the stars
constexpr double sunSize = 34, moonSize = 26, starSize = 1.6;
constexpr int stars = 260;
constexpr double caveBegins = 2, caveFades = 8; // meters below the ground where the light of the scene itself takes over
constexpr double shadowSteps = 0.5;         // degrees that the sun moves at once, so that shadows do not crawl all the time

struct DayKind {
    double length = 1200, starts = 8, night = 0.25;
    double moonDays = 8;
    bool sky = true;
    Color nightColor{0.55f, 0.65f, 1.0f}, nightSky{0.02f, 0.03f, 0.08f};
    Color duskColor{1.0f, 0.62f, 0.38f}, duskSky{0.93f, 0.52f, 0.36f};
    std::optional<double> always; // the hour that it seems to be all the time
    std::string morning, evening; // commands
    std::string file;
    int line = 0;
};

Color mixed(const Color& a, const Color& b, double part) {
    const auto p = static_cast<float>(part);
    return {a.red + (b.red - a.red) * p, a.green + (b.green - a.green) * p, a.blue + (b.blue - a.blue) * p};
}
double smooth(double part) {
    part = std::clamp(part, 0.0, 1.0);
    return part * part * (3 - 2 * part);
}

class DayModule final : public Module, public Day, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-day", {0, 1}, {{"day", {1, 1}}}, {{"world", {1, 0}}, {"rendering", {1, 7}}, {"blocks", {1, 3}}, {"commands", {1, 0}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        rendering_ = &kernel.get<Rendering>();
        blocks_ = &kernel.get<Blocks>();
        commands_ = &kernel.get<Commands>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        const auto hour = [](const std::string& text) {
            const auto number = numberIn(trimmed(text));
            if (!number || *number < 0 || *number >= 24) throw CommandError("This needs an hour from 0 to 23, such as 7 or 18.5");
            return *number;
        };
        commands_->add({"sleep until", "sleep until <hour>: goes on to that hour of the day, such as for a bed", [this, hour](const std::string& rest, const Doer&) {
            const double wanted = hour(rest);
            if (!kind()) return;
            if (guest()) throw CommandError("Only the host of a shared game can let the time pass");
            const double now = std::fmod(hours_, 24);
            pass(wanted > now ? wanted - now : wanted + 24 - now);
        }, [hour](const std::string& rest) { (void)hour(rest); }});
        commands_->addReader([this](const std::string& name, const Doer&) -> std::optional<std::string> {
            if (kinds_.empty()) return std::nullopt;
            const double now = std::fmod(hours_, 24);
            if (name == "hour") return std::to_string(static_cast<int>(now));
            if (name == "time") {
                const int minutes = static_cast<int>(now * 60);
                const std::string hour = std::to_string(minutes / 60), minute = std::to_string(minutes % 60);
                return std::string(2 - hour.size(), '0') + hour + ":" + std::string(2 - minute.size(), '0') + minute;
            }
            if (name == "day number") return std::to_string(static_cast<long long>(hours_ / 24) + 1);
            if (name == "night") return dark() ? "yes" : "no";
            if (name == "part of day") return dark() ? "night" : now < 11 ? "morning" : now < 17 ? "day" : "evening";
            if (name == "moon") {
                static const char* const names[] = {"new moon", "waxing moon", "full moon", "waning moon"};
                return names[static_cast<int>(moon() * 4 + 0.5) % 4];
            }
            return std::nullopt;
        });
        kernel.provide<Day>(*this);
    }

    void stop() noexcept override {
        parts_->remove(*this);
        kinds_.clear();
        scene_.clear();
        project_ = nullptr;
        inSky_.clear();
    }

    double hours() const override { return hours_; }
    void setHours(double hours) override {
        if (!(hours >= 0 && hours < 1e9)) return;
        hours_ = hours;
    }
    double light() const override { return kind() ? lightAt(std::fmod(hours_, 24)) : 1; }
    bool here() const override { return kind() != nullptr; }
    void setClouds(const Clouds& clouds) override {
        clouds_ = clouds;
        clouded_ = true;
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"day"}; }

    void load(const GameData& game) override {
        std::map<std::string, DayKind> kinds;
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "day") continue;
            const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
            Fields fields(section);
            DayKind made{.file = section.file, .line = section.line};
            const auto within = [&](const std::string& key, double usual, double low, double high) {
                const double number = fields.number(key, usual);
                if (!(number >= low && number <= high)) wrong("'" + key + "' should be from " + textOf(low) + " to " + textOf(high));
                return number;
            };
            made.length = within("length", made.length, 10, 86400);
            made.starts = within("starts", made.starts, 0, 23.99);
            made.night = within("night light", made.night, 0, 1);
            if (fields.find("always")) made.always = within("always", 12, 0, 23.99);
            made.moonDays = within("moon days", made.moonDays, 1, 1000);
            made.sky = fields.yes("sun and stars", made.sky);
            made.nightColor = fields.color("night color", made.nightColor);
            made.nightSky = fields.color("night sky", made.nightSky);
            made.duskColor = fields.color("dusk color", made.duskColor);
            made.duskSky = fields.color("dusk sky", made.duskSky);
            made.morning = fields.text("when morning", "");
            made.evening = fields.text("when evening", "");
            fields.finish();
            if (!kinds.emplace(scene, made).second) wrong("There can only be one [day] here");
        }
        kinds_ = std::move(kinds);
    }
    void check(const GameData&) override {
        for (const auto& [scene, kind] : kinds_) {
            for (const auto& line : {kind.morning, kind.evening}) {
                try {
                    if (!line.empty()) commands_->check(line);
                } catch (const std::exception& error) {
                    throw ProjectError(kind.file, kind.line, error.what());
                }
            }
        }
    }

    void enter(Project& project, const RunningScene& scene) override {
        const bool first = !project_;
        project_ = &project;
        scene_ = scene.name;
        data_ = scene.data;
        inSky_.clear();
        // The time goes on from one scene to the next.
        if (const DayKind* now = kind(); now && (first || !began_)) {
            hours_ = now->starts;
            began_ = true;
        }
        show();
    }
    void leave() override {
        // What is in the sky goes away with the scene.
        scene_.clear();
        data_ = nullptr;
        clouds_ = {};
        clouded_ = false;
        inSky_.clear();
    }

    void tick(double seconds) override {
        const DayKind* now = kind();
        if (!project_ || (!now && !clouded_)) return;
        if (now && !project_->paused()) pass(seconds * 24 / now->length);
        show();
    }

    void save(SaveData& to) const override {
        if (!kinds_.empty()) to["day"]["hours"] = textOf(hours_);
    }
    void restore(const SaveData& from) override {
        const auto group = from.find("day");
        const auto number = group == from.end() || !group->second.contains("hours") ? std::nullopt : numberIn(group->second.at("hours"));
        if (const DayKind* now = kind()) hours_ = now->starts;
        if (number) setHours(*number);
        show();
    }

private:
    [[nodiscard]] const DayKind* kind() const {
        if (scene_.empty()) return nullptr;
        auto found = kinds_.find(scene_);
        if (found == kinds_.end()) found = kinds_.find("");
        return found == kinds_.end() ? nullptr : &found->second;
    }
    [[nodiscard]] bool guest() const { return commands_->read("network", {}).value_or("") == "guest"; }

    void pass(double hours) {
        const DayKind* now = kind();
        const double before = hours_;
        hours_ += hours;
        const auto passed = [&](double hour) { return std::floor((hours_ - hour) / 24) > std::floor((before - hour) / 24); };
        // Copies, because a command can load another scene.
        const std::string morning = passed(sunrise) ? now->morning : "", evening = passed(sunset) ? now->evening : "";
        for (const auto& line : {morning, evening}) {
            if (!line.empty() && project_) (void)commands_->run(line, {scene_, project_->player(), 0});
        }
    }

    [[nodiscard]] static double lightAt(double hour) {
        return smooth((hour - (sunrise - turning)) / (2 * turning)) * smooth(((sunset + turning) - hour) / (2 * turning));
    }
    // From 0 to 1: how red the sky is.
    [[nodiscard]] static double duskAt(double hour) { return smooth(1 - std::min(std::abs(hour - sunrise), std::abs(hour - sunset)) / (turning * 1.3)); }
    [[nodiscard]] bool dark() const {
        const double now = std::fmod(hours_, 24);
        return now < sunrise || now >= sunset;
    }
    // From 0 at one new moon to 1 at the next.
    [[nodiscard]] double moon() const {
        const DayKind* now = kind();
        const double days = now ? now->moonDays : kinds_.begin()->second.moonDays;
        // It changes at noon, so that a night has the same moon from its start to its end.
        return std::fmod(std::floor((hours_ + 12) / 24), days) / days;
    }

    // Where something is that rises at one hour and sets at another.
    [[nodiscard]] static Vec3 along(double hour, double rises, double sets) {
        double since = hour - rises, whole = sets - rises;
        if (since < 0) since += 24;
        const double angle = since / whole * 3.14159265358979;
        const Vec3 way{std::cos(angle), std::sin(angle), -0.45};
        return geometry::times(way, 1 / std::sqrt(geometry::dot(way, way)));
    }

    [[nodiscard]] bool deep() const { return data_->environment.environment.starts_with("3") || data_->environment.environment.starts_with("2.5"); }

    void show() {
        if (!data_ || !project_) return;
        Scene* scene = world_->findScene(scene_);
        const ObjectId player = project_->player();
        if (!scene) return;
        // Another dimension has its own light, and can have a [day] of its own.
        const SceneData& area = scene->has(player) ? project_->areaAt(scene->placement(player).position) : *data_;
        const DayKind* now = kind();
        if (area.region != 0) {
            const auto own = kinds_.find(area.name);
            now = own == kinds_.end() ? nullptr : &own->second;
        }
        const bool moved = std::exchange(region_, area.region) != area.region;
        if (!now && !clouded_ && !moved && area.region == 0) return;
        if ((!now || !now->sky) && !inSky_.empty()) {
            for (const auto& [object, shown] : inSky_) {
                if (scene->has(object)) scene->remove(object);
            }
            inSky_.clear();
        }
        const double hour = now && now->always ? *now->always : std::fmod(hours_, 24), day = lightAt(hour), dusk = duskAt(hour);
        // Deep in the ground it is always the same time.
        double under = 0;
        const Vec3 at = scene->has(player) ? scene->placement(player).position : Vec3{};
        if (const BlockGrid* grid = blocks_->find(scene_)) {
            const BlockPlace place = blockAt(at);
            under = std::clamp((grid->landscape().surface(place.x, place.z) - at.y - caveBegins) / caveFades, 0.0, 1.0);
        }
        Daylight light = area.daylight;
        const double full = light.strength;
        // A flash is as bright as the day, also at night.
        const auto behindClouds = [&](const Color& sky) {
            light.strength = std::max(light.strength * (1 - clouds_.dark), full * 1.4 * clouds_.flash);
            light.strength += (full - light.strength) * under;
            light.color = mixed(light.color, {0.85f, 0.9f, 1.0f}, std::max(clouds_.cover * 0.5, clouds_.flash) * (1 - under));
            rendering_->setDaylight(light);
            const double day = now ? lightAt(hour) : 1;
            const Color cloud = mixed(now ? now->nightSky : clouds_.color, clouds_.color, 0.15 + 0.85 * day);
            const Color seen = mixed(mixed(sky, cloud, clouds_.cover), {0.9f, 0.93f, 1.0f}, clouds_.flash * 0.7);
            project_->setSky(seen);
            return seen;
        };
        if (!now) {
            (void)behindClouds(area.background); // no sun and no stars
            return;
        }
        // Around the full moon a night is brighter.
        const double night = now->night * (0.7 + 0.6 * (1 - std::abs(moon() * 2 - 1)));
        light.strength = full * (std::min(night, 1.0) + (1 - std::min(night, 1.0)) * day);
        light.color = mixed(mixed(now->nightColor, area.daylight.color, day), now->duskColor, dusk * 0.55);
        const Vec3 sun = along(hour, sunrise - 0.5, sunset + 0.5), moonAt = along(hour, sunset - 0.5, sunrise + 24.5);
        if (deep()) {
            const auto stepped = [&](double rises, double sets) {
                const double step = shadowSteps / 180 * (sets - rises);
                Vec3 way = along(std::floor(hour / step) * step, rises, sets);
                way.y = std::max(way.y, 0.0) + 0.25; // never flat along the ground, where shadows would have no end
                return way;
            };
            light.from = day > 0.35 ? stepped(sunrise - 0.5, sunset + 0.5) : stepped(sunset - 0.5, sunrise + 24.5);
        }
        light.color = mixed(light.color, area.daylight.color, under);
        const Color sky = behindClouds(mixed(mixed(now->nightSky, area.background, day), now->duskSky, dusk * 0.6));
        if (now->sky && deep()) paint(*scene, at, sky, sun, moonAt, day, under);
    }

    // The sun, the moon and the stars are far away, and go along with the player.
    void paint(Scene& scene, const Vec3& at, const Color& sky, const Vec3& sun, const Vec3& moonAt, double day, double under) {
        if (inSky_.empty()) {
            for (int i = 0; i < 2 + stars; ++i) inSky_.push_back({scene.add({at, {}}), false});
            std::mt19937 dice(7);
            std::uniform_real_distribution<double> any(-1, 1);
            starsAt_.clear();
            while (starsAt_.size() < static_cast<std::size_t>(stars)) {
                const Vec3 way{any(dice), any(dice), any(dice)};
                const double far_ = std::sqrt(geometry::dot(way, way));
                if (far_ > 0.1 && far_ < 1) starsAt_.push_back(geometry::times(way, 1 / far_));
            }
        }
        const auto place = [&](std::size_t which, const Vec3& way, double size, const Color& color, bool seen) {
            auto& [object, shown] = inSky_[which];
            if (!scene.has(object)) return;
            // What is not in the sky now is too far below to be drawn.
            if (seen || shown) scene.place(object, {seen ? geometry::plus(at, geometry::times(way, skyAway)) : Vec3{at.x, at.y - 10000, at.z}, {}});
            if (seen) rendering_->setLook(scene_, object, Look{.color = color, .size = {size, size, size}, .parts = {}, .glow = true});
            shown = seen;
        };
        const bool above = under < 1 && clouds_.cover < 0.5;
        place(0, sun, sunSize, mixed({1.0f, 0.55f, 0.3f}, {1.0f, 0.95f, 0.7f}, std::clamp(sun.y * 2.5, 0.0, 1.0)), above && sun.y > -0.15 && day > 0);
        const double lit = 1 - std::abs(moon() * 2 - 1); // 0 is a new moon
        place(1, moonAt, moonSize, mixed(mixed(sky, {0.5f, 0.55f, 0.65f}, 0.25), {0.93f, 0.95f, 1.0f}, lit), above && moonAt.y > -0.1 && day < 0.9);
        const double angle = hours_ / 24 * 2 * 3.14159265358979, c = std::cos(angle), s = std::sin(angle);
        for (std::size_t i = 0; i < starsAt_.size(); ++i) {
            const Vec3& star = starsAt_[i];
            const Vec3 way{star.x * c - star.y * s, star.x * s + star.y * c, star.z};
            const double size = starSize * (0.7 + 0.8 * static_cast<double>(i % 5) / 4);
            place(i + 2, way, size, mixed({0.95f, 0.97f, 1.0f}, sky, day), above && day < 0.6 && way.y > -0.1);
        }
    }

    World* world_ = nullptr;
    Rendering* rendering_ = nullptr;
    Blocks* blocks_ = nullptr;
    Commands* commands_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    const SceneData* data_ = nullptr;
    std::string scene_;
    std::map<std::string, DayKind> kinds_; // by scene, and "" for all others
    Clouds clouds_;
    bool clouded_ = false; // whether anybody set them in this scene
    int region_ = 0; // the dimension that the player was in
    double hours_ = 8;
    bool began_ = false;
    std::vector<std::pair<ObjectId, bool>> inSky_; // the sun, the moon and the stars, and whether each has a look
    std::vector<Vec3> starsAt_;
};

} // namespace

std::unique_ptr<Module> makeDay() { return std::make_unique<DayModule>(); }

} // namespace accursed

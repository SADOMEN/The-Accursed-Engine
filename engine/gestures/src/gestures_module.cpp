// Made by AI
#include <algorithm>
#include <map>

#include "accursed/animation/animation.hpp"
#include "accursed/creatures/creatures.hpp"
#include "accursed/equipment/equipment.hpp"
#include "accursed/gestures/gestures.hpp"
#include "accursed/holding/holding.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/magic/magic.hpp"
#include "accursed/project/game_part.hpp"
#include "accursed/project/project.hpp"
#include "accursed/project/text_file.hpp"
#include "accursed/rigging/rigging.hpp"

namespace accursed {

namespace {

const std::string nothing = "none";

// The [gestures] of a game: the animations for each kind of attack. They are made for the main hand, and mirrored for the other.
struct GesturesKind {
    std::string weapon = "swing", hand = "punch", spell = "swipe", touch = "punch", both = "clap", bite = "bite";
    std::string file;
    int line = 0;
    bool there = false;
};
struct Wanted {
    std::string animation, file;
    int line = 0;
};

class GesturesModule final : public Module, public Gestures, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-gestures", {0, 1}, {{"gestures", {1, 0}}},
                {{"animation", {1, 1}}, {"rigging", {1, 1}}, {"equipment", {1, 1}}, {"magic", {1, 2}}, {"creatures", {1, 2}}, {"holding", {1, 2}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        animation_ = &kernel.get<Animation>();
        rigging_ = &kernel.get<Rigging>();
        holding_ = &kernel.get<Holding>();
        messages_ = &kernel.messages();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        attacks_ = messages_->subscribe<Attacked>([this](const Attacked& attack) {
            if (!project_) return;
            const std::string own = !attack.animation.empty() ? attack.animation : attack.item.empty() ? kind_.hand : kind_.weapon;
            make(project_->player(), own, !attack.main);
        });
        spells_ = messages_->subscribe<SpellCast>([this](const SpellCast& spell) {
            if (!project_ || spell.by == SpellCast::By::book) return;
            const bool both = spell.by == SpellCast::By::both;
            make(project_->player(), both ? kind_.both : spell.touches ? kind_.touch : kind_.spell, spell.by == SpellCast::By::offHand);
        });
        // In a game without [fighting], and while building. Otherwise the hand moves already.
        hits_ = messages_->subscribe<Struck>([this](const Struck& hit) {
            if (project_ && !animation_->acting(scene_, hit.by)) make(hit.by, holding_->armed(hit.by) ? kind_.weapon : kind_.hand, false);
        });
        creatures_ = messages_->subscribe<ObjectAttacks>([this](const ObjectAttacks& attack) {
            const PlacedObject* object = project_ ? project_->find(attack.object) : nullptr;
            if (!object) return;
            const auto own = wanted_.find({scene_, object->data->name});
            const bool other = turns_ = !turns_; // one hand and then the other
            if (own != wanted_.end()) return make(object->id, own->second.animation, false);
            if (!hasArms(object->id)) return make(object->id, kind_.bite, false);
            if (holding_->armed(object->id)) return make(object->id, kind_.weapon, false);
            make(object->id, attack.far ? kind_.spell : kind_.hand, other);
        });
        kernel.provide<Gestures>(*this);
    }
    void stop() noexcept override {
        attacks_.reset();
        spells_.reset();
        hits_.reset();
        creatures_.reset();
        parts_->remove(*this);
        project_ = nullptr;
    }

    void show(ObjectId object, const std::string& animation, bool mirrored) override {
        if (project_ && animation_->findClip(animation) && rigging_->rig(scene_, object)) animation_->act(scene_, object, animation, mirrored);
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"gestures"}; }
    std::vector<std::string> objectSettings() const override { return {"attack animation"}; }
    void load(const GameData& game) override {
        GesturesKind kind;
        std::map<std::pair<std::string, std::string>, Wanted> wanted;
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "gestures") continue;
            if (kind.there) throw ProjectError(section.file, section.line, "There can only be one [gestures]");
            Fields fields(section);
            kind.there = true;
            kind.file = section.file;
            kind.line = section.line;
            kind.weapon = fields.text("weapon", kind.weapon);
            kind.hand = fields.text("empty hand", kind.hand);
            kind.spell = fields.text("spell", kind.spell);
            kind.touch = fields.text("touch", kind.touch);
            kind.both = fields.text("both hands", kind.both);
            kind.bite = fields.text("no arms", kind.bite);
            fields.finish();
        }
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "gear") continue;
            if (const std::string own = Fields(section).text("animation", ""); !own.empty()) wanted[{"/gear", section.name}] = {own, section.file, section.line};
        }
        for (const auto& [name, scene] : game.scenes) {
            for (const auto& object : scene.objects) {
                const Section section = othersOf(object);
                Fields fields(section);
                if (const std::string own = fields.text("attack animation", ""); !own.empty()) wanted[{name, object.name}] = {own, section.file, section.line};
            }
        }
        kind_ = std::move(kind);
        wanted_ = std::move(wanted);
    }
    void check(const GameData& game) override {
        // Those of the game itself are only given to the "animation" contract when all is well.
        const auto known = [&](const std::string& name, const std::string& file, int line) {
            if (name != nothing && !animation_->findClip(name) && std::none_of(game.clips.begin(), game.clips.end(), [&](const Clip& clip) { return clip.name == name; })) throw ProjectError(file, line, "There is no animation named '" + name + "'");
        };
        if (kind_.there) {
            for (const auto* one : {&kind_.weapon, &kind_.hand, &kind_.spell, &kind_.touch, &kind_.both, &kind_.bite}) known(*one, kind_.file, kind_.line);
        }
        for (const auto& [object, one] : wanted_) known(one.animation, one.file, one.line);
    }
    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
    }
    void leave() override {
        project_ = nullptr;
        scene_.clear();
    }

private:
    void make(ObjectId object, const std::string& animation, bool mirrored) {
        if (animation == nothing || !animation_->findClip(animation) || !rigging_->rig(scene_, object)) return;
        // A spell that goes on for a while does not begin the same movement again and again.
        if (const auto* now = animation_->acting(scene_, object); now && now->clip == animation && now->mirrored == mirrored && now->share >= 1) return;
        animation_->act(scene_, object, animation, mirrored);
        messages_->publish(Gestured{object, animation, mirrored});
    }
    [[nodiscard]] bool hasArms(ObjectId object) const {
        const Rig* rig = rigging_->rig(scene_, object);
        return rig && (rig->find("left arm") || rig->find("left upper arm"));
    }

    GesturesKind kind_;
    std::map<std::pair<std::string, std::string>, Wanted> wanted_; // by scene and object. Those of gear are only checked
    bool turns_ = false;
    std::string scene_;
    Animation* animation_ = nullptr;
    Rigging* rigging_ = nullptr;
    Holding* holding_ = nullptr;
    MessageBus* messages_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    Subscription attacks_, spells_, hits_, creatures_;
};

} // namespace

std::unique_ptr<Module> makeGestures() { return std::make_unique<GesturesModule>(); }

} // namespace accursed

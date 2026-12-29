// Made by AI
// Parts that are soft, dented, loose, falling or hit.

#include <chrono>
#include <cmath>
#include <iostream>
#include <memory>

#include "accursed/project/game_files.hpp"
#include "accursed/project/joints.hpp"
#include "accursed/rigging/soft.hpp"
#include "check.hpp"

using namespace accursed;
using namespace accursed::geometry;

namespace {

constexpr double frame = 1.0 / 60;

ModelPart cube(const std::string& name, Vec3 position, Vec3 size, Substance substance = {}) {
    ModelPart part{.name = name, .position = position, .size = size};
    part.substance = substance;
    return part;
}

struct Run {
    std::unique_ptr<SoftSolver> solver = makeSoftSolver();
    std::shared_ptr<const Rig> rig;
    explicit Run(const Model& model, const Happening& happening = {}, const Pose& pose = {}) : rig(std::make_shared<const Rig>(rigOf(model, {}))) {
        solver->start(rig, happening, pose, {}, {});
    }
    void go(double seconds, const Pose& pose = {}, const Vec3& at = {}) {
        for (int i = 0; i < static_cast<int>(std::lround(seconds * 60)); ++i) solver->step(pose, {}, at, frame);
    }
    // The box around one part as it is drawn. Parts are drawn in another order, so it is found by its color.
    [[nodiscard]] Bounds box(float red = 0.8f) const {
        Bounds box{{1e9, 1e9, 1e9}, {-1e9, -1e9, -1e9}};
        for (const auto& look : solver->shown().parts) {
            if (std::abs(look.color.red - red) > 0.001f) continue;
            const Rotation turn = rotation(look.turn);
            for (const auto& p : (look.mesh ? *look.mesh : boxMesh()).points) {
                const Vec3 at = plus(look.position, apply(turn, {p.x * look.size.x, p.y * look.size.y, p.z * look.size.z}));
                for (int d = 0; d < 3; ++d) part(box.low, d) = std::min(part(box.low, d), part(at, d)), part(box.high, d) = std::max(part(box.high, d), part(at, d));
            }
        }
        return box;
    }
};

bool near_(double a, double b, double off) { return std::abs(a - b) < off; }

Model block(const Substance& substance) { return {"", {cube("block", {0, 0.5, 0}, {1, 1, 1}, substance)}}; }
const Substance rock{}, metal{11, 10, 10}, rubber{30, 100, 60}, jelly{70, 100, 80}, clay{66, 0, 0};

void say(const std::string& what, const Bounds& box) {
    std::cout << what << ": " << box.size().x << " x " << box.size().y << " x " << box.size().z << ", bottom " << box.low.y << ", middle " << box.middle().x << ", " << box.middle().z << "\n";
}

} // namespace

int main() {
    // Left alone, a soft part keeps the shape that it was made in.
    {
        Run run(block(jelly));
        CHECK(run.solver->resting());
        run.go(1);
        const Bounds box = run.box();
        CHECK(near_(box.size().x, 1, 1e-6) && near_(box.size().y, 1, 1e-6) && near_(box.low.y, 0, 1e-6));
        CHECK(run.solver->resting());
    }
    // Moved, it lags behind and then comes back.
    {
        Run run(block(jelly));
        double most = 0;
        for (int i = 1; i <= 30; ++i) {
            run.solver->step({}, {}, {i * 0.05, 0, 0}, frame);
            most = std::max(most, run.box().size().x);
        }
        std::cout << "wobble while moving: " << most << "\n";
        CHECK(most > 1.05 && most < 2);
        run.go(8, {}, {1.5, 0, 0});
        say("after moving", run.box());
        CHECK(near_(run.box().size().x, 1, 0.01) && near_(run.box().middle().x, 0, 0.01));
    }
    // With ripples, each landing sends one bulge from the bottom to the top, and nothing goes on wobbling after it.
    {
        Substance substance = jelly;
        substance.ripples = true;
        Model model{"", {cube("body", {0, 0.5, 0}, {1, 1, 1}, substance), cube("hat", {0, 1.1, 0}, {0.5, 0.2, 0.5})}};
        model.parts[1].color.red = 0.25f;
        model.parts[1].attachedTo = "body";
        Run run(model);
        const auto points = [&] {
            std::vector<Vec3> all;
            for (const auto& look : run.solver->shown().parts) {
                if (std::abs(look.color.red - 0.8f) > 0.001f) continue;
                for (const auto& p : look.mesh->points) all.push_back(plus(look.position, {p.x * look.size.x, p.y * look.size.y, p.z * look.size.z}));
            }
            return all;
        };
        const std::vector<Vec3> first = points();
        // How much wider the points are that began at this height. Its picture is cut in 7.
        const auto widthAt = [&](double height) {
            const std::vector<Vec3> now = points();
            double most = 0;
            for (std::size_t p = 0; p < now.size(); ++p) {
                if (std::abs(first[p].y - height) < 0.01) most = std::max(most, now[p].x);
            }
            return most * 2 - 1;
        };
        CHECK(run.solver->resting());
        for (int hop = 0; hop < 2; ++hop) {
            for (int i = 1; i <= 15; ++i) run.solver->step({}, {}, {0, i * 0.05, 0}, frame);
            CHECK(near_(run.box().size().x, 1, 1e-6) && near_(run.box().size().y, 1, 1e-6)); // going up is no step
            for (int i = 14; i >= 0; --i) run.solver->step({}, {}, {0, i * 0.05, 0}, frame);
            CHECK(near_(run.box().size().x, 1, 1e-6));
            std::array<double, 5> when{}, most{};
            std::array<int, 5> bulges{};
            std::array<double, 5> before{};
            std::array<bool, 5> rising{};
            double hat = 0;
            for (int i = 1; i <= 75; ++i) {
                run.go(frame);
                hat = std::max(hat, std::abs(run.box(0.25f).low.y - 1));
                CHECK(run.box().low.y > -0.001);
                for (std::size_t h = 0; h < 5; ++h) {
                    const double wide = widthAt(static_cast<double>(h + 1) / 7);
                    CHECK(wide > -0.001); // it never swings back the other way
                    if (wide > before[h] + 1e-4) rising[h] = true;
                    else if (rising[h] && wide < before[h] - 1e-4) rising[h] = false, ++bulges[h];
                    if (wide > most[h]) most[h] = wide, when[h] = i;
                    before[h] = wide;
                }
            }
            std::cout << "ripple:";
            for (std::size_t h = 0; h < 5; ++h) std::cout << " " << most[h] * 100 << " cm after " << when[h] << " frames, " << bulges[h] << " times;";
            std::cout << " hat " << hat * 100 << " cm\n";
            for (std::size_t h = 0; h < 5; ++h) CHECK(bulges[h] == 1 && most[h] > 0.05 && (h == 0 || when[h] > when[h - 1]));
            CHECK(hat > 0.01 && near_(run.box(0.25f).low.y, 1, 1e-6));
            CHECK(near_(run.box().size().x, 1, 1e-6) && run.solver->resting());
        }
        // A blow does the same, and a fall still squashes it.
        run.solver->push({3, 0, 0});
        run.go(0.25);
        CHECK(!run.solver->resting() && run.box().size().x > 1.03);
        run.go(1);
        CHECK(run.solver->resting() && near_(run.box().size().x, 1, 1e-6));
        Run falling(model, {.fall = 1});
        falling.go(0.55);
        CHECK(falling.box().size().y < 0.95);
        CHECK(parseModel(writeModel(model), "test").parts.front().substance == substance);
    }
    // How far each one is squashed by the same fall, and what stays of it.
    {
        const auto fall = [](const std::string& name, const Substance& substance) {
            Run run(block(substance), {.fall = 2});
            double least = 10, widest = 0;
            for (int i = 0; i < 90; ++i) {
                run.go(frame);
                least = std::min(least, run.box().size().y);
                widest = std::max(widest, run.box().size().x);
            }
            run.go(8);
            std::cout << name << " squashed to " << least << " and as wide as " << widest << "; ";
            say("at the end", run.box());
            CHECK(run.box().low.y > -0.02 && run.box().low.y < 0.02);
            return std::array<double, 3>{least, widest, run.box().size().y};
        };
        const auto a = fall("rock", rock), b = fall("rubber", rubber), c = fall("jelly", jelly), d = fall("clay", clay), e = fall("metal", metal);
        CHECK(near_(a[0], 1, 1e-6) && near_(a[1], 1, 1e-6));
        CHECK(b[0] < 0.97 && c[0] < b[0] - 0.1 && c[0] > 0.25);
        CHECK(c[1] > 1.1);                          // it bulges out while it is squashed
        CHECK(b[2] > 0.95 && c[2] > 0.8);            // these come back
        CHECK(d[2] < 0.86 && d[2] > 0.3);            // and this one does not
        CHECK(e[2] < 0.999 && e[2] > 0.8);
    }
    // A heavy ball leaves a dent in clay, and pushes a rock away.
    {
        for (const auto& [name, substance] : {std::pair{"rock", rock}, {"clay", clay}, {"jelly", jelly}}) {
            for (const auto side : {Happening::Hit::above, Happening::Hit::front}) {
                Run run(block(substance), {.fall = 0.001, .hit = side, .hitTime = 0.7, .hitSpeed = 6});
                run.go(0.6);
                const Bounds before = run.box();
                run.go(3);
                say(std::string(name) + (side == Happening::Hit::above ? " hit from above" : " hit from the front"), run.box());
                CHECK(near_(before.size().z, 1, 0.12));
                if (side == Happening::Hit::front) CHECK(run.box().middle().z > 0.05);
                CHECK(run.solver->shown().parts.size() == 2); // with the ball
            }
        }
    }
    // A loose arm hangs down, a springy one swings back, and a stiff one follows the animation exactly.
    {
        const auto arm = [](Hold hold) {
            Substance substance;
            substance.hold = hold;
            Model model{"", {cube("body", {0, 1.5, 0}, {1, 2, 1}), cube("left arm", {1, 2.25, 0}, {1, 0.25, 0.25}, substance)}};
            model.parts[1].color.red = 0.25f;
            model.parts[1].joint = Vec3{-0.5, 0, 0};
            model.parts[1].attachedTo = "body";
            return model;
        };
        const Pose up{{"left arm", {{0, 0, 45}, {}}}};
        Run stiff(arm(Hold::stiff)), springy(arm(Hold::springy)), loose(arm(Hold::loose));
        for (Run* each : {&stiff, &springy, &loose}) each->go(0.05, up);
        const double early = springy.box(0.25f).high.y, exact = stiff.box(0.25f).high.y;
        CHECK(exact > 2.9 && early < exact - 0.1);
        for (Run* each : {&stiff, &springy, &loose}) each->go(12, up);
        say("springy", springy.box(0.25f));
        say("loose", loose.box(0.25f));
        CHECK(near_(springy.box(0.25f).high.y, exact, 0.03));
        CHECK(loose.box(0.25f).high.y < 2.45 && loose.box(0.25f).low.y < 1.35);
        CHECK(near_(loose.box().size().y, 2, 1e-6)); // the body stays where it is
        // Everything falls together, and stays together.
        Run falling(arm(Hold::stiff), {.fall = 1});
        falling.go(6);
        say("fallen body", falling.box());
        say("fallen arm", falling.box(0.25f));
        const Vec3 between = minus(falling.box().middle(), falling.box(0.25f).middle());
        CHECK(near_(std::sqrt(dot(between, between)), 1.25, 0.06));
    }
    // A hard hat goes along on a soft head.
    {
        Model model{"", {cube("body", {0, 0.5, 0}, {1, 1, 1}, jelly), cube("hat", {0, 1.1, 0}, {0.5, 0.2, 0.5})}};
        model.parts[1].color.red = 0.25f;
        Run run(model);
        for (int i = 1; i <= 20; ++i) run.solver->step({}, {}, {i * 0.06, 0, 0}, frame);
        CHECK(run.box(0.25f).middle().x < -0.02);
        run.go(20, {}, {1.2, 0, 0});
        say("hat", run.box(0.25f));
        CHECK(near_(run.box(0.25f).middle().x, 0, 0.02) && near_(run.box(0.25f).low.y, 1, 0.03));
    }
    // A person made of hard parts lands without jumping up again, and ends up lying still.
    {
        Model model{"", {cube("torso", {0, 1.125, 0}, {0.5, 0.75, 0.25}), cube("head", {0, 1.75, 0}, {0.5, 0.5, 0.5}), cube("left arm", {0.375, 1.125, 0}, {0.25, 0.75, 0.25}),
                         cube("right arm", {-0.375, 1.125, 0}, {0.25, 0.75, 0.25}), cube("left leg", {0.125, 0.375, 0}, {0.25, 0.75, 0.25}), cube("right leg", {-0.125, 0.375, 0}, {0.25, 0.75, 0.25})}};
        for (const Hold hold : {Hold::stiff, Hold::springy, Hold::loose}) {
            for (auto& part : model.parts) part.substance.hold = part.name == "torso" ? Hold::stiff : hold;
            Run run(model, {.fall = 1.5});
            double jumped = 0;
            for (int i = 0; i < 480; ++i) {
                run.go(frame);
                if (i > 35) jumped = std::max(jumped, run.box().low.y);
            }
            std::cout << "jumped up " << jumped << ", resting " << run.solver->resting() << "; ";
            say("person", run.box());
            CHECK(jumped < (hold == Hold::springy ? 0.3 : 0.05) && run.box().low.y > -0.02);
            if (hold == Hold::stiff) CHECK(near_(run.box().size().y, 2, 0.01)); // it stays standing
            if (hold == Hold::loose) CHECK(run.box().size().y < 1.2);
        }
    }
    // The ball also hits what is still falling.
    {
        Run run(Model{"", {cube("rock", {0, 0.5, 0}, {1, 1, 1})}}, {.fall = 3, .hit = Happening::Hit::left, .hitTime = 0.6, .hitSpeed = 8});
        run.go(0.55);
        const double before = run.box().middle().x;
        run.go(0.2);
        CHECK(near_(before, 0, 0.001) && run.box().middle().x > 0.05 && run.box().low.y > 0.1);
    }
    // The softest parts sink down further and further, until only a puddle is left.
    {
        double before = 2;
        for (const double softness : {0.0, 75.0, 85.0, 95.0, 100.0}) {
            Model model{"", {cube("torso", {0, 1.125, 0}, {0.5, 0.75, 0.25}), cube("head", {0, 1.75, 0}, {0.5, 0.5, 0.5}), cube("left arm", {0.375, 1.125, 0}, {0.25, 0.75, 0.25}),
                             cube("right arm", {-0.375, 1.125, 0}, {0.25, 0.75, 0.25}), cube("left leg", {0.125, 0.375, 0}, {0.25, 0.75, 0.25}), cube("right leg", {-0.125, 0.375, 0}, {0.25, 0.75, 0.25})}};
            for (auto& part : model.parts) part.substance = {softness, 100, 40};
            Run run(model);
            const Bounds first = run.box();
            run.go(4);
            const Bounds box = run.box();
            say("melted " + std::to_string(softness) + " resting " + std::to_string(run.solver->resting()), box);
            CHECK(softness < 80 ? box.size().y > 1.9 : box.size().y < before - 0.1);
            CHECK(near_(first.size().y, box.size().y, 0.15) && near_(first.size().x, box.size().x, 0.25)); // it is a puddle from the start
            CHECK(run.solver->resting() && box.low.y > -0.02);
            if (softness == 100) CHECK(box.size().y < 0.25 && box.size().x > 1.1);
            before = box.size().y;
        }
        // Something firm stays on top of it, out of the ground.
        Run run(Model{"", {cube("body", {0, 0.4, 0}, {1, 0.8, 1}, {100, 100, 40}), cube("eye", {0.2, 0.5, -0.45}, {0.15, 0.2, 0.1})}});
        run.go(3);
        say("eye on a puddle, resting " + std::to_string(run.solver->resting()), run.box());
        CHECK(run.solver->resting() && run.box().low.y > -0.02 && run.box().size().y < 0.3 && run.box().size().y > 0.15);
    }
    // The same moment can be gone back to, and gives the same again.
    {
        Run run(block(jelly), {.fall = 1});
        run.go(0.5);
        Run other(block(jelly));
        other.solver = run.solver->copy();
        run.go(0.7);
        other.go(0.7);
        CHECK(run.box().high == other.box().high && run.box().low == other.box().low);
    }
    // Files keep it.
    {
        Model model = block({35, 60, 20, Hold::springy});
        const Model again = parseModel(writeModel(model), "test");
        CHECK(again.parts.front().substance == model.parts.front().substance);
        CHECK(writeModel(block(rock)).find("softness") == std::string::npos);
        CHECK_FAILS((void)parseModel("[part a]\nsoftness = 101\n", "test"), "test");
        const auto paint = parseModel("[part a]\nwobble = 30\npainted softness = 0x700, 40, 55x28\n", "test").parts.front().substance.paint;
        CHECK(paint && paint->softness[699] == 0 && paint->softness[700] == 40 && paint->softness[728] == 55 && paint->jiggle[5] == 30);
        for (const char* wrong : {"0x700", "0x800", "0x729, 1", "101x729", "-1x729", "0y729", "0x", "", "0x-729", "soft", "0x99999999999"}) {
            CHECK_FAILS((void)parseModel(std::string("[part a]\npainted softness = ") + wrong + "\n", "test"), "test");
        }
        CHECK_FAILS((void)parseModel("[part a]\nheld = tight\n", "test"), "test");
        Clip clip{.name = "fall", .length = 2, .repeat = false};
        clip.happening = {.fall = 1.5, .hit = Happening::Hit::left, .hitTime = 0.75, .hitSpeed = 9};
        CHECK(!clip.empty() && parseClip(writeClip(clip), "fall", "test").happening == clip.happening);
        CHECK_FAILS((void)parseClip("hit = below\n", "a", "test"), "test");
        CHECK_FAILS((void)parseClip("fall = -1\n", "a", "test"), "test");
    }
    {
        const auto begin = std::chrono::steady_clock::now();
        Run run(block(jelly), {.fall = 1});
        run.go(2);
        const auto middle = std::chrono::steady_clock::now();
        for (int i = 0; i < 100; ++i) (void)run.solver->shown();
        const auto milliseconds = [](auto time) { return std::chrono::duration<double, std::milli>(time).count(); };
        std::cout << "one jelly block: " << milliseconds(middle - begin) / 120 << " ms for a frame, " << milliseconds(std::chrono::steady_clock::now() - middle) / 100 << " ms to show it\n";
    }
    return failures == 0 ? 0 : 1;
}

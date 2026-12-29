// Made by AI
// The physics of soft parts. Every part is a block of small weights. In a soft part they are held together
// by springs, and each room between eight of them keeps its volume, so squashing one way bulges out the
// other. In a hard part they keep their places. Joints and contacts then push the weights around.
// The way of solving is called XPBD with small steps: many short steps, with every rule used once in each.

#include "accursed/rigging/soft.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numbers>
#include <optional>
#include <set>
#include <utility>

namespace accursed {

using namespace geometry;

namespace {

// ---- Numbers worth changing ----
constexpr double stepsPerSecond = 720;     // more is stiffer and more exact, and takes longer
constexpr int mostRooms = 4;               // along the longest side of a soft part
constexpr int paintedRooms = 7;            // the same for a painted one, because each spot can be different
constexpr double together = 2;             // more makes painted spots hang together, and less lets them ripple
constexpr double calmRipples = 30;         // how fast ripples inside a painted spot end, without slowing down how it swings
constexpr double narrowSpots = 1;          // more makes small painted spots stiffer
constexpr double firmEnough = 2;           // softness. A painted spot below this does not move by itself
constexpr double softest = 5, hardest = 70; // how often the springs would swing each second, for a part of 1 meter
constexpr double melting = 75;             // softness. Softer parts begin to sink down, and at 100 they are a puddle
constexpr double puddleHeight = 0.1;       // of a puddle, compared with the part that melted
constexpr double puddleWidth = 2;
constexpr double puddleApart = 0.2;       // how far parts flow away from each other. At 1, they lie beside each other
constexpr double gravity = 9.8;
constexpr int triesInFall = 3;               // how often joints and contacts are looked at in each step of a fall
constexpr double grip = 0.6;               // how rough the ground is
constexpr double nearGround = 0.01;        // meters. Closer than this, hard things have landed
constexpr double airDrag = 0.15;           // how much speed the air takes each second
constexpr double springyJoint = 2.2;       // swings each second
constexpr double furthestJump = 3;         // meters in one step. Further is not moving but being put somewhere else
constexpr double ballSize = 0.22;          // compared with the height of the model
constexpr double ballWeight = 0.5;         // compared with the weight of the model
constexpr double rippleSize = 0.2;         // how much wider a ripple makes the softest parts, after a hard landing
constexpr double rippleWidth = 0.25;       // from the middle of a ripple to its edge, compared with all that it goes through
constexpr double rippleTime = 0.5;         // seconds it takes to go up. Quicker steps make quicker ripples, so there is one at a time
constexpr double leastRippleTime = 0.15;
constexpr double softRipple = 0.6;         // the size after the softest step, compared with the hardest landing
constexpr double hardLanding = 5;          // meters a second, which gives the largest ripple
constexpr double leastStep = 0.2;          // meters a second. Going down slower than this is not a step
constexpr double stillMove = 0.004;        // meters. What moves less than this,
constexpr double stillTime = 0.5;          // for this many seconds, has come to rest
constexpr std::size_t mostTouching = 260;  // points of each part that can touch something
constexpr std::size_t mostFaces = 6000;    // of a shape that is cut finer to bend

double length(const Vec3& v) { return std::sqrt(dot(v, v)); }
Vec3 per(const Vec3& a, const Vec3& b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }

// Turns by an axis whose length is the angle.
Rotation turnedBy(const Vec3& axis, const Rotation& r) {
    const double angle = length(axis);
    if (angle < 1e-12) return r;
    const Vec3 k = times(axis, 1 / angle);
    const double c = std::cos(angle), s = std::sin(angle);
    const auto one = [&](const Vec3& v) { return plus(plus(times(v, c), times(cross(k, v), s)), times(k, dot(k, v) * (1 - c))); };
    Rotation result{one(r.x), one(r.y), one(r.z)};
    result.x = unit(result.x);
    result.y = unit(minus(result.y, times(result.x, dot(result.x, result.y))));
    result.z = cross(result.x, result.y);
    return result;
}

// A place inside a part, as shares of eight weights. They can be below 0 for a place just outside.
struct Spot {
    std::array<int, 8> at{};
    std::array<double, 8> share{};
};

struct Link { // two weights that are held at a distance
    int a = 0, b = 0;
    double give = 0, calm = 0; // how far it gives way, and how fast wobbling ends
    double even = 0;           // how fast ripples end: both going different ways, in any direction
};
struct Room { // eight weights, and the volume between them
    std::array<int, 8> at{};
    double volume = 0, give = 0;
};
// Six shapes with four corners that fill a room together. Corner 1 is one further in x, 2 in y and 4 in z.
constexpr int sixths[6][4]{{0, 1, 3, 7}, {0, 3, 2, 7}, {0, 2, 6, 7}, {0, 6, 4, 7}, {0, 4, 5, 7}, {0, 5, 1, 7}};

// A piece of a soft part as it is drawn: the same shape with more points, so that it can bend.
struct Skin {
    LookPart look;
    Mesh shape;                            // its points are made anew every time
    std::vector<Spot> spots;               // where each point is in the part
    std::vector<std::vector<Vec3>> normals; // of each corner, along the part's own directions
};

struct Body {
    int first = 0;                // of its weights
    std::array<int, 3> count{2, 2, 2};
    bool soft = false, falls = false; // falls: feels gravity
    bool held = false;            // goes exactly where the animation says
    Vec3 middle, size, apart;     // its box before anything moves, and the distance between its weights
    Rotation way;                 // how that box is turned
    double weight = 1;            // of each of its weights
    bool ripples = false;         // no springs: it goes where the animation says, except for the ripple of each step
    bool painted = false;         // each spot has its own softness. Its firm spots go where the animation says when it is held
    std::vector<int> firm;        // the weights that keep their shape among each other
    Vec3 firmMiddle;              // of those
    double yield = 1, creep = 0;  // where dents begin, and how fast they stay
    double low = 0;               // the height of its lowest weights before anything moves
    double melt = 0;              // from 0 to 1, a puddle
    std::size_t firstLink = 0, lastLink = 0, firstRoom = 0, lastRoom = 0;
    std::vector<Spot> touching;   // points that can touch the ground or the ball
    std::vector<Skin> skins;

    [[nodiscard]] bool fixed() const { return held && (!painted || ripples); } // nothing in it moves by springs
    [[nodiscard]] int weights() const { return count[0] * count[1] * count[2]; }
    [[nodiscard]] int number(int x, int y, int z) const { return first + x + count[0] * (y + count[1] * z); }

    // A place in the model before anything moves.
    [[nodiscard]] Spot spotOf(const Vec3& place) const {
        const Vec3 in = undo(way, minus(place, middle));
        std::array<int, 3> cell{};
        std::array<double, 3> share{};
        for (int d = 0; d < 3; ++d) {
            const double along = part(in, d) / part(apart, d) + (count[static_cast<std::size_t>(d)] - 1) / 2.0;
            const int most = count[static_cast<std::size_t>(d)] - 2;
            cell[static_cast<std::size_t>(d)] = std::clamp(static_cast<int>(std::floor(along)), 0, most);
            share[static_cast<std::size_t>(d)] = along - cell[static_cast<std::size_t>(d)];
        }
        Spot spot;
        for (int c = 0; c < 8; ++c) {
            const int x = c & 1, y = (c >> 1) & 1, z = c >> 2;
            spot.at[static_cast<std::size_t>(c)] = number(cell[0] + x, cell[1] + y, cell[2] + z);
            spot.share[static_cast<std::size_t>(c)] = (x ? share[0] : 1 - share[0]) * (y ? share[1] : 1 - share[1]) * (z ? share[2] : 1 - share[2]);
        }
        return spot;
    }
};

// A joint: some points of a part, and where they belong in the part that carries it.
struct Joined {
    int body = 0, carrier = -1; // or -1 when the animation says where they belong
    std::vector<Vec3> places;   // in the model, before anything moves
    std::vector<Spot> spots;
    std::vector<Vec3> shifted;  // how far each of them is from there when something has melted, or empty
    double give = 0, slow = 0;  // how far a springy joint gives way, and how fast swinging ends
};

// Everything that stays the same while it moves.
struct Plan {
    std::shared_ptr<const Rig> rig;
    Rig hard; // only the pieces of parts that are not soft
    Happening happening;
    std::vector<Body> bodies; // one for each joint
    std::vector<Joined> joined;
    std::vector<Vec3> rest;   // of every weight
    std::vector<Vec3> sunk;   // the same after melting. Only different when something is that soft
    bool melts = false;
    std::vector<double> light; // 1 / weight, or 0 for what is held
    std::vector<Link> links;
    std::vector<Room> rooms;
    double floor = 0, height = 1, ballRadius = 0.2, ballLight = 1;
    int rippling = -1;        // the first part that ripples, or -1
    double rippleLow = 0, rippleHigh = 0; // the heights that a ripple goes through
    bool allFixed = false;    // no part needs small steps
    bool bounces = false;     // whether anything in it can store a push, like a spring
};

// Cuts every edge of a shape in this many pieces. Neighbors stay connected, because they cut an edge the same way.
struct Finer {
    std::vector<Vec3> points;
    std::vector<std::vector<Vec3>> corners; // the points of each new face
    std::vector<std::vector<PicturePoint>> picture;
    std::vector<std::vector<Vec3>> normals;
    std::vector<std::size_t> from; // the face it was
};

Finer finer(const Mesh& mesh, int cuts) {
    Finer result;
    struct Corner {
        Vec3 point, normal;
        PicturePoint at;
    };
    const auto mixed = [](const std::vector<std::pair<Corner, double>>& all) {
        Corner sum{{}, {}, {0, 0}};
        for (const auto& [corner, share] : all) {
            sum.point = plus(sum.point, times(corner.point, share));
            sum.normal = plus(sum.normal, times(corner.normal, share));
            sum.at.x += corner.at.x * static_cast<float>(share);
            sum.at.y += corner.at.y * static_cast<float>(share);
        }
        return sum;
    };
    for (std::size_t f = 0; f < mesh.faces.size(); ++f) {
        const auto& face = mesh.faces[f];
        const Vec3 flat = faceNormal(mesh, face);
        std::vector<Corner> corners;
        for (std::size_t i = 0; i < face.size(); ++i) {
            const bool round = f < mesh.cornerNormals.size() && !mesh.cornerNormals[f].empty();
            corners.push_back({mesh.points.at(face[i]), round ? mesh.cornerNormals[f][i] : flat, mesh.facePicture.empty() ? PicturePoint{} : mesh.facePicture[f].at(i)});
        }
        const auto add = [&](const std::vector<Corner>& made) {
            std::vector<Vec3> points, normals;
            std::vector<PicturePoint> picture;
            for (const auto& corner : made) points.push_back(corner.point), normals.push_back(corner.normal), picture.push_back(corner.at);
            result.corners.push_back(std::move(points));
            result.normals.push_back(std::move(normals));
            result.picture.push_back(std::move(picture));
            result.from.push_back(f);
        };
        if (cuts == 1) {
            add(corners);
            continue;
        }
        if (corners.size() == 4) {
            const auto at = [&](int i, int j) {
                const double x = static_cast<double>(i) / cuts, y = static_cast<double>(j) / cuts;
                return mixed({{corners[0], (1 - x) * (1 - y)}, {corners[1], x * (1 - y)}, {corners[2], x * y}, {corners[3], (1 - x) * y}});
            };
            for (int j = 0; j < cuts; ++j) {
                for (int i = 0; i < cuts; ++i) add({at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1)});
            }
            continue;
        }
        // Any other face is cut into triangles first, around its middle.
        std::vector<std::array<Corner, 3>> triangles;
        if (corners.size() == 3) {
            triangles.push_back({corners[0], corners[1], corners[2]});
        } else {
            std::vector<std::pair<Corner, double>> all;
            for (const auto& corner : corners) all.emplace_back(corner, 1.0 / static_cast<double>(corners.size()));
            const Corner middle = mixed(all);
            for (std::size_t i = 0; i < corners.size(); ++i) triangles.push_back({corners[i], corners[(i + 1) % corners.size()], middle});
        }
        for (const auto& three : triangles) {
            const auto at = [&](int i, int j) {
                const double x = static_cast<double>(i) / cuts, y = static_cast<double>(j) / cuts;
                return mixed({{three[0], 1 - x - y}, {three[1], x}, {three[2], y}});
            };
            for (int j = 0; j < cuts; ++j) {
                for (int i = 0; i + j < cuts; ++i) {
                    add({at(i, j), at(i + 1, j), at(i, j + 1)});
                    if (i + j + 1 < cuts) add({at(i + 1, j), at(i + 1, j + 1), at(i, j + 1)});
                }
            }
        }
    }
    return result;
}

class Solver final : public SoftSolver {
public:
    void start(std::shared_ptr<const Rig> rig, const Happening& happening, const Pose& pose, const Facing& facing, const Vec3& at) override {
        auto plan = std::make_shared<Plan>();
        plan->rig = std::move(rig);
        plan->happening = happening;
        build(*plan);
        plan_ = std::move(plan);
        begin(pose, facing, at);
    }

    void step(const Pose& pose, const Facing& facing, const Vec3& at, double seconds) override {
        if (!plan_ || !(seconds > 0)) return;
        if (length(minus(at, at_)) > furthestJump) return begin(pose, facing, at);
        seconds = std::min(seconds, 0.1); // a slow moment is not made up for
        auto next = placesOf(*plan_->rig, pose, facing), nextLying = lyingAt(facing);
        feelSteps(next, at, seconds);
        ripple(next, time_ + seconds);
        const int steps = plan_->allFixed ? 1 : std::max(static_cast<int>(std::ceil(seconds * stepsPerSecond - 1e-6)), 1);
        const double each = seconds / steps;
        const std::vector<Vec3> heldFrom = targetsAt(places_, lying_, at_, time_), heldTo = targetsAt(next, nextLying, at, time_ + seconds);
        for (int i = 1; i <= steps; ++i) {
            const double share = static_cast<double>(i) / steps;
            oneStep(heldFrom, heldTo, share, plan_->floor + at_.y + (at.y - at_.y) * share, each);
            time_ += each;
        }
        places_ = std::move(next);
        lying_ = std::move(nextLying);
        at_ = at;
        std::erase_if(ripples_, [&](const Ripple& one) { return time_ >= one.begun + one.lasts; });
        const auto moved = [&] {
            if (calmAt_.size() != now_.size()) return true;
            for (std::size_t w = 0; w < now_.size(); ++w) {
                const Vec3 by = minus(now_[w], calmAt_[w]);
                if (dot(by, by) > stillMove * stillMove) return true;
            }
            return false;
        };
        if (moved()) calmAt_ = now_, calm_ = 0;
        else calm_ += seconds;
    }

    Posed shown() const override {
        std::vector<JointPlace> places = places_;
        for (std::size_t i = 0; i < plan_->bodies.size(); ++i) {
            const Body& body = plan_->bodies[i];
            if (!body.held) places[i] = placeOf(body, i);
        }
        Posed result = posedAt(plan_->hard, places);
        for (std::size_t i = 0; i < plan_->bodies.size(); ++i) {
            for (const auto& skin : plan_->bodies[i].skins) result.parts.push_back(drawn(plan_->bodies[i], skin));
        }
        backFirst(*plan_->rig, result);
        if (ball_) {
            LookPart look{.position = minus(ball_->at, at_), .size = {plan_->ballRadius * 2, plan_->ballRadius * 2, plan_->ballRadius * 2}, .color = {0.35f, 0.37f, 0.42f}, .mesh = ballShape()};
            result.parts.push_back(plan_->rig->zIsHeight ? swapUp(look) : look);
        }
        return result;
    }

    void push(const Vec3& speed) override {
        if (!plan_) return;
        if (length(speed) >= leastStep && ripples_.empty()) beginRipple(length(speed), rippleTime);
        for (const auto& body : plan_->bodies) {
            for (int w = body.first; w < body.first + body.weights(); ++w) {
                if (plan_->light[index(w)] > 0) speed_[index(w)] = plus(speed_[index(w)], speed);
            }
        }
        calm_ = 0;
    }

    bool resting() const override { return calm_ > stillTime && ripples_.empty() && (plan_->happening.hit == Happening::Hit::none || time_ > plan_->happening.hitTime + 1); }

    std::unique_ptr<SoftSolver> copy() const override { return std::make_unique<Solver>(*this); }

private:
    struct Ball {
        Vec3 at, speed;
        bool touched = false; // before that it flies in a straight line
    };

    struct Ripple {
        double begun = 0, lasts = 0, size = 0; // size: from 0 to 1
    };

    // ---- Making it ready ----

    // Whether a painted part has firm spots that can hold the rest.
    static bool firmInside(const Body& body, const Substance& substance) {
        return body.painted && std::count_if(substance.paint->softness.begin(), substance.paint->softness.end(), [](float value) { return value < firmEnough; }) > static_cast<long>(SoftPaint::count / 8);
    }

    static void build(Plan& plan) {
        const Rig& rig = *plan.rig;
        const std::size_t joints = rig.joints.size();
        plan.hard = rig;
        plan.hard.pieces.clear();
        const bool falls = plan.happening.fall > 0;
        const auto carrierOf = [&](std::size_t i) { return rig.joints[i].parent; };

        // The shape of each piece, turned and placed as in the model.
        std::vector<std::vector<LookPart>> pieces(joints);
        for (const auto& piece : rig.pieces) {
            LookPart look = piece.look;
            if (rig.zIsHeight) { // its shape was made ready for that, but not its place
                const LookPart back = swapUp(look);
                look.mesh = back.mesh;
                look.size = back.size;
            }
            pieces[static_cast<std::size_t>(piece.joint)].push_back(std::move(look));
        }

        double lowest = 1e9, highest = -1e9;
        Vec3 low{1e9, 1e9, 1e9}, high{-1e9, -1e9, -1e9};
        plan.bodies.resize(joints);
        for (std::size_t i = 0; i < joints; ++i) {
            Body& body = plan.bodies[i];
            const Substance& substance = rig.joints[i].substance;
            body.soft = substance.soft() && !pieces[i].empty();
            body.painted = body.soft && substance.paint;
            body.ripples = body.soft && substance.ripples && !plan.happening.any(); // a fall or a hit needs springs
            Vec3 least{-0.05, -0.05, -0.05}, most{0.05, 0.05, 0.05};
            body.middle = rig.joints[i].place;
            if (!pieces[i].empty()) {
                body.way = rotation(pieces[i].front().turn);
                body.middle = pieces[i].front().position;
                least = {1e9, 1e9, 1e9}, most = {-1e9, -1e9, -1e9};
                for (const auto& piece : pieces[i]) {
                    const Rotation turn = rotation(piece.turn);
                    for (const auto& point : (piece.mesh ? *piece.mesh : boxMesh()).points) {
                        const Vec3 place = plus(piece.position, apply(turn, per(point, piece.size))), own = undo(body.way, minus(place, body.middle));
                        for (int d = 0; d < 3; ++d) {
                            part(least, d) = std::min(part(least, d), part(own, d)), part(most, d) = std::max(part(most, d), part(own, d));
                            part(low, d) = std::min(part(low, d), part(place, d)), part(high, d) = std::max(part(high, d), part(place, d));
                        }
                        lowest = std::min(lowest, place.y), highest = std::max(highest, place.y);
                    }
                }
            }
            body.middle = plus(body.middle, apply(body.way, times(plus(least, most), 0.5)));
            body.size = minus(most, least);
            const double longest = std::max({body.size.x, body.size.y, body.size.z, 0.01});
            for (int d = 0; d < 3; ++d) {
                double& size = part(body.size, d);
                size = std::max(size, longest * 0.05); // flat pictures too
                auto& count = body.count[static_cast<std::size_t>(d)];
                if (body.painted || body.ripples) count = 1 + std::clamp(static_cast<int>(std::lround(size / longest * paintedRooms)), 2, paintedRooms);
                else if (body.soft && rig.joints[i].substance.softness > melting) count = mostRooms + 1; // to become round
                else count = body.soft ? 1 + std::clamp(static_cast<int>(std::lround(size / longest * mostRooms)), 1, mostRooms) : 2;
                if (body.ripples && d == 1) count = 2 * (count - 1) + 1; // a ripple goes up, and has to stay round
                // Weights at these places turn as easily as a solid box.
                part(body.apart, d) = body.soft ? size / (count - 1) : size / std::numbers::sqrt3;
            }
        }
        if (lowest > highest) lowest = highest = 0;
        plan.floor = lowest;
        plan.height = std::max(highest - lowest, 0.05);

        // What moves by itself: soft parts, joints that swing, and all that hangs on those.
        const auto work = [&](const auto& self, std::size_t i, std::size_t depth) -> std::pair<bool, bool> { // free, falls
            const Substance& substance = rig.joints[i].substance;
            const bool firm = !plan.bodies[i].soft || plan.bodies[i].ripples || firmInside(plan.bodies[i], substance);
            std::pair<bool, bool> result{falls || !firm || substance.hold != Hold::stiff, falls || substance.hold == Hold::loose};
            if (carrierOf(i) < 0) {
                if (!falls && firm) result = {false, false}; // nothing to hang on
            } else if (depth <= joints) {
                const auto [carrierFree, carrierFalls] = self(self, static_cast<std::size_t>(carrierOf(i)), depth + 1);
                result.first |= carrierFree;
                result.second |= carrierFalls;
            }
            return result;
        };
        double whole = 0;
        for (std::size_t i = 0; i < joints; ++i) {
            Body& body = plan.bodies[i];
            const Substance& substance = rig.joints[i].substance;
            const auto [isFree, isFalling] = work(work, i, 0);
            body.held = !isFree;
            body.ripples &= body.held; // on something that swings it has springs
            body.falls = isFalling;
            body.first = static_cast<int>(plan.rest.size());
            const double all = body.size.x * body.size.y * body.size.z;
            whole += all;
            body.weight = all / body.weights();
            for (int z = 0; z < body.count[2]; ++z) {
                for (int y = 0; y < body.count[1]; ++y) {
                    for (int x = 0; x < body.count[0]; ++x) {
                        const Vec3 own{(x - (body.count[0] - 1) / 2.0) * body.apart.x, (y - (body.count[1] - 1) / 2.0) * body.apart.y, (z - (body.count[2] - 1) / 2.0) * body.apart.z};
                        plan.rest.push_back(plus(body.middle, apply(body.way, own)));
                        const double soft = body.painted ? SoftPaint::at(substance.paint->softness, {own.x / body.size.x, own.y / body.size.y, own.z / body.size.z}) : body.soft ? 100 : 0;
                        const bool isFirm = soft < firmEnough;
                        if (isFirm) body.firm.push_back(static_cast<int>(plan.light.size()));
                        plan.light.push_back(body.held && (isFirm || body.ripples) ? 0 : 1 / body.weight);
                    }
                }
            }
            for (const int w : body.firm) body.firmMiddle = plus(body.firmMiddle, times(plan.rest[index(w)], 1.0 / static_cast<double>(body.firm.size())));
            body.melt = body.soft && !body.painted && !body.ripples ? std::clamp((substance.softness - melting) / (100 - melting), 0.0, 1.0) : 0;
            plan.melts |= body.melt > 0;
            plan.bounces |= body.soft || substance.hold == Hold::springy || plan.happening.hit != Happening::Hit::none;
            addShape(body, pieces[i]);
            if (body.soft) continue;
            for (const auto& piece : rig.pieces) {
                if (piece.joint == static_cast<int>(i)) plan.hard.pieces.push_back(piece);
            }
        }
        plan.allFixed = plan.happening.hit == Happening::Hit::none && std::all_of(plan.bodies.begin(), plan.bodies.end(), [](const Body& body) { return body.fixed(); });
        for (std::size_t i = 0; i < joints; ++i) {
            const Body& body = plan.bodies[i];
            if (!body.ripples) continue;
            const auto [bottom, top] = heightsOf(body, plan.rest);
            plan.bodies[i].low = bottom;
            plan.rippleLow = plan.rippling < 0 ? bottom : std::min(plan.rippleLow, bottom);
            plan.rippleHigh = plan.rippling < 0 ? top : std::max(plan.rippleHigh, top);
            if (plan.rippling < 0) plan.rippling = static_cast<int>(i);
        }
        melt(plan);
        for (std::size_t i = 0; i < joints; ++i) {
            if (plan.bodies[i].soft && !plan.bodies[i].fixed()) spring(plan, plan.bodies[i], rig.joints[i].substance);
        }
        plan.ballRadius = plan.height * ballSize;
        plan.ballLight = 1 / std::max(whole * ballWeight, 1e-9);

        for (std::size_t i = 0; i < joints; ++i) {
            const Body& body = plan.bodies[i];
            const int carrier = carrierOf(i);
            if (body.held || (falls && carrier < 0)) continue;
            Joined one;
            one.body = static_cast<int>(i);
            if (carrier >= 0 && !plan.bodies[static_cast<std::size_t>(carrier)].held) one.carrier = carrier;
            const Vec3& joint = rig.joints[i].place;
            one.places.push_back(joint);
            const Hold hold = rig.joints[i].substance.hold;
            if (hold != Hold::stiff) one.slow = 5 * std::pow(0.03, std::clamp(rig.joints[i].substance.wobble, 0.0, 100.0) / 100);
            if (hold != Hold::loose || carrier < 0) {
                // Points around the joint keep it from turning.
                const double reach = std::min({body.size.x, body.size.y, body.size.z}) * 0.5;
                for (int d = 0; d < 3; ++d) {
                    for (const double side : {-1.0, 1.0}) {
                        Vec3 own = undo(body.way, minus(joint, body.middle));
                        part(own, d) += side * reach;
                        one.places.push_back(plus(body.middle, apply(body.way, own)));
                    }
                }
                if (hold == Hold::springy && carrier >= 0) {
                    const double longest = std::max({body.size.x, body.size.y, body.size.z}), swing = 2 * std::numbers::pi * springyJoint * longest / reach;
                    one.give = static_cast<double>(one.places.size()) / (body.weight * body.weights() * swing * swing);
                }
            }
            for (const auto& place : one.places) one.spots.push_back(body.spotOf(place));
            if (carrier >= 0) {
                const Body& below = plan.bodies[static_cast<std::size_t>(carrier)];
                for (std::size_t p = 0; (body.melt > 0 || below.melt > 0) && p < one.places.size(); ++p) {
                    one.shifted.push_back(minus(placeAt(one.spots[p], plan.sunk), placeAt(below.spotOf(one.places[p]), plan.sunk)));
                }
            }
            if (body.melt > 0 && one.carrier < 0) {
                for (std::size_t p = 0; p < one.places.size(); ++p) one.places[p] = placeAt(one.spots[p], plan.sunk);
            }
            plan.joined.push_back(std::move(one));
        }
    }

    [[nodiscard]] static double lower(double melt) { return 1 + (puddleHeight - 1) * melt; }
    [[nodiscard]] static double wider(double melt) { return 1 + (puddleWidth - 1) * melt; }

    // Where everything lies when the softest parts have sunk down: lower, wider and rounder, and thin at the edge.
    static void melt(Plan& plan) {
        plan.sunk = plan.rest;
        if (!plan.melts) return;
        const auto& joints = plan.rig->joints;
        // How far a part goes along with what carries it.
        const auto along = [&](const auto& self, std::size_t i, std::size_t depth) -> Vec3 {
            if (joints[i].parent < 0 || depth > joints.size()) return {};
            const auto p = static_cast<std::size_t>(joints[i].parent);
            const Body& below = plan.bodies[p];
            Vec3 by = self(self, p, depth + 1);
            const Vec3 from = minus(joints[i].place, below.middle);
            by.x += from.x * (wider(below.melt) - 1) * puddleApart;
            by.z += from.z * (wider(below.melt) - 1) * puddleApart;
            if (below.melt > 0) by.y = (joints[i].place.y - plan.floor) * (lower(below.melt) - 1);
            return by;
        };
        for (std::size_t i = 0; i < plan.bodies.size(); ++i) {
            const Body& body = plan.bodies[i];
            Vec3 by = along(along, i, 0);
            if (body.melt <= 0 && by.y < 0) { // something firm stays on top of a puddle
                double deepest = 1e9;
                for (const auto& spot : body.touching) deepest = std::min(deepest, placeAt(spot, plan.rest).y);
                by.y = std::max(by.y, plan.floor - deepest);
            }
            Vec3 half{1e-9, 0, 1e-9};
            for (int w = body.first; w < body.first + body.weights(); ++w) {
                const Vec3 off = minus(plan.rest[index(w)], body.middle);
                half = {std::max(half.x, std::abs(off.x)), 0, std::max(half.z, std::abs(off.z))};
            }
            for (int w = body.first; w < body.first + body.weights(); ++w) {
                Vec3& at = plan.sunk[index(w)];
                if (body.melt <= 0) {
                    at = plus(at, by);
                    continue;
                }
                const double u = (at.x - body.middle.x) / half.x, v = (at.z - body.middle.z) / half.z, m = body.melt;
                const double x = u * (1 - m + m * std::sqrt(1 - v * v / 2)), z = v * (1 - m + m * std::sqrt(1 - u * u / 2));
                at.x = body.middle.x + by.x + x * half.x * wider(m);
                at.z = body.middle.z + by.z + z * half.z * wider(m);
                at.y = plan.floor + (at.y - plan.floor) * lower(m) * (1 - 0.6 * m * std::min(x * x + z * z, 1.0));
            }
        }
    }

    // A small painted spot is held by the firm ones all around it, so it would hardly move. To look as soft as a large
    // part of the same softness, its springs are weaker: as many times as it is narrower. Gives that for each weight.
    static std::vector<double> narrowness(const Plan& plan, const Body& body) {
        std::vector<double> result(static_cast<std::size_t>(body.weights()), 1);
        if (body.firm.empty()) return result;
        const std::set<int> firm(body.firm.begin(), body.firm.end());
        const auto cellOf = [&](int w) {
            const int n = w - body.first;
            return std::array<int, 3>{n % body.count[0], n / body.count[0] % body.count[1], n / body.count[0] / body.count[1]};
        };
        std::set<int> seen;
        for (int begin = body.first; begin < body.first + body.weights(); ++begin) {
            if (firm.contains(begin) || !seen.insert(begin).second) continue;
            std::vector<int> spot{begin}; // everything soft that hangs together
            double deepest = 0;
            for (std::size_t i = 0; i < spot.size(); ++i) {
                const auto at = cellOf(spot[i]);
                double nearest = 1e9;
                for (const int w : body.firm) nearest = std::min(nearest, length(minus(plan.rest[index(w)], plan.rest[index(spot[i])])));
                deepest = std::max(deepest, nearest);
                for (int d = 0; d < 6; ++d) {
                    auto next = at;
                    next[static_cast<std::size_t>(d / 2)] += d % 2 ? 1 : -1;
                    if (next[static_cast<std::size_t>(d / 2)] < 0 || next[static_cast<std::size_t>(d / 2)] >= body.count[static_cast<std::size_t>(d / 2)]) continue;
                    const int w = body.number(next[0], next[1], next[2]);
                    if (!firm.contains(w) && seen.insert(w).second) spot.push_back(w);
                }
            }
            const double longest = std::max({body.size.x, body.size.y, body.size.z});
            for (const int w : spot) result[index(w - body.first)] = std::clamp(deepest / longest * narrowSpots, 0.15, 1.0);
        }
        return result;
    }

    static void spring(Plan& plan, Body& body, const Substance& substance) {
        const double hardness = 1 - std::clamp(substance.softness / melting, 0.0, 1.0), longest = std::max({body.size.x, body.size.y, body.size.z});
        // Compared with its size, a small part gives way as much as a large one.
        const auto giveOf = [&](double hard, double narrow = 1) {
            const double swing = narrow * 2 * std::numbers::pi * softest * std::pow(hardest / softest, hard) / std::sqrt(longest);
            return 1 / (body.weight * swing * swing);
        };
        const auto calmOf = [](double wobble) { return 60 * std::pow(0.004, std::clamp(wobble, 0.0, 100.0) / 100); };
        // The softness and the jiggle in the middle between some weights.
        const auto paintAt = [&](std::initializer_list<int> weights) {
            Vec3 middle;
            for (const int w : weights) middle = plus(middle, times(plan.rest[index(w)], 1.0 / static_cast<double>(weights.size())));
            const Vec3 own = undo(body.way, minus(middle, body.middle)), place{own.x / body.size.x, own.y / body.size.y, own.z / body.size.z};
            return std::pair{SoftPaint::at(substance.paint->softness, place), SoftPaint::at(substance.paint->jiggle, place)};
        };
        const std::set<int> firmSpots(body.firm.begin(), body.firm.end());
        const std::vector<double> narrow = body.painted ? narrowness(plan, body) : std::vector<double>{};
        const auto narrowAt = [&](std::initializer_list<int> weights) {
            // Only where it is fastened. Further in it hangs together, so that it swings as one mass instead of rippling.
            double least = 1;
            bool fastened = false;
            for (const int w : weights) least = std::min(least, narrow[index(w - body.first)]), fastened |= firmSpots.contains(w);
            return fastened ? least : std::min(1.0, least * together);
        };
        const double room = body.apart.x * body.apart.y * body.apart.z, side = std::cbrt(room);
        const auto volumeGive = [&](double give) { return give * side * side * side * side / 8; };
        body.creep = (1 - std::clamp(substance.springsBack, 0.0, 100.0) / 100) * 120;
        body.yield = 0.004 + 0.03 * (1 - hardness);

        body.firstLink = plan.links.size();
        body.firstRoom = plan.rooms.size();
        std::set<std::pair<int, int>> known;
        const auto& [nx, ny, nz] = body.count;
        for (int z = 0; z + 1 < nz; ++z) {
            for (int y = 0; y + 1 < ny; ++y) {
                for (int x = 0; x + 1 < nx; ++x) {
                    Room one;
                    for (int c = 0; c < 8; ++c) one.at[static_cast<std::size_t>(c)] = body.number(x + (c & 1), y + ((c >> 1) & 1), z + (c >> 2));
                    for (const auto& four : sixths) {
                        const auto at = [&](int c) { return plan.sunk[static_cast<std::size_t>(one.at[static_cast<std::size_t>(four[c])])]; };
                        one.volume += dot(cross(minus(at(1), at(0)), minus(at(2), at(0))), minus(at(3), at(0))) / 6;
                    }
                    for (std::size_t a = 0; a < 8; ++a) {
                        for (std::size_t b = a + 1; b < 8; ++b) {
                            if (!known.insert(std::minmax(one.at[a], one.at[b])).second) continue;
                            if (plan.light[index(one.at[a])] <= 0 && plan.light[index(one.at[b])] <= 0) continue; // neither can move
                            Link link{one.at[a], one.at[b], giveOf(hardness), calmOf(substance.wobble)};
                            if (body.painted) {
                                const auto [soft, jiggle] = paintAt({link.a, link.b});
                                link.give = giveOf(1 - soft / melting, narrowAt({link.a, link.b})); // paint goes on getting softer, and never melts
                                if (!firmSpots.contains(link.a) && !firmSpots.contains(link.b)) link.even = calmRipples * std::pow(std::min(narrow[index(link.a - body.first)], narrow[index(link.b - body.first)]), 2);
                                link.calm = calmOf(jiggle);
                            }
                            plan.links.push_back(link);
                        }
                    }
                    one.give = volumeGive(giveOf(body.painted ? 1 - paintAt({one.at[0], one.at[7]}).first / melting : hardness, body.painted ? narrowAt({one.at[0], one.at[1], one.at[2], one.at[3], one.at[4], one.at[5], one.at[6], one.at[7]}) : 1));
                    if (std::any_of(one.at.begin(), one.at.end(), [&](int w) { return plan.light[index(w)] > 0; })) plan.rooms.push_back(one);
                }
            }
        }
        body.lastLink = plan.links.size();
        body.lastRoom = plan.rooms.size();
    }

    // The lowest and the highest of its weights.
    static std::pair<double, double> heightsOf(const Body& body, const std::vector<Vec3>& rest) {
        std::pair<double, double> result{1e9, -1e9};
        for (int w = body.first; w < body.first + body.weights(); ++w) result = {std::min(result.first, rest[index(w)].y), std::max(result.second, rest[index(w)].y)};
        return result;
    }

    // Cuts the pieces of a soft part finer, and chooses the points of any part that can touch things.
    static void addShape(Body& body, const std::vector<LookPart>& pieces) {
        std::set<std::array<long long, 3>> used;
        std::vector<Vec3> all;
        for (const auto& piece : pieces) {
            const Mesh& mesh = piece.mesh ? *piece.mesh : boxMesh();
            int cuts = body.painted || body.ripples ? paintedRooms : mostRooms;
            while (cuts > 1 && mesh.faces.size() * static_cast<std::size_t>(cuts * cuts) > mostFaces) --cuts;
            if (!body.soft) cuts = mesh.faces.size() <= 6 ? 6 : mesh.faces.size() <= 24 ? 3 : 1;
            const Finer fine = finer(mesh, cuts);
            const Rotation turn = rotation(piece.turn);
            Skin skin{.look = piece, .shape = {}, .spots = {}, .normals = {}};
            std::map<std::array<long long, 3>, std::uint32_t> numbers;
            for (std::size_t f = 0; f < fine.corners.size(); ++f) {
                Mesh::Face face;
                std::vector<Vec3> normals;
                for (std::size_t c = 0; c < fine.corners[f].size(); ++c) {
                    const Vec3 place = plus(piece.position, apply(turn, per(fine.corners[f][c], piece.size)));
                    const std::array<long long, 3> key{std::llround(place.x * 1e5), std::llround(place.y * 1e5), std::llround(place.z * 1e5)};
                    if (used.insert(key).second) all.push_back(place);
                    if (!body.soft) continue;
                    const auto [found, isNew] = numbers.try_emplace(key, static_cast<std::uint32_t>(skin.spots.size()));
                    if (isNew) skin.spots.push_back(body.spotOf(place));
                    face.push_back(found->second);
                    // Normals belong to the shape before it is stretched.
                    const Vec3& n = fine.normals[f][c];
                    normals.push_back(undo(body.way, apply(turn, {n.x / piece.size.x, n.y / piece.size.y, n.z / piece.size.z})));
                }
                if (!body.soft) continue;
                skin.shape.faces.push_back(std::move(face));
                skin.normals.push_back(std::move(normals));
                if (!mesh.facePicture.empty()) skin.shape.facePicture.push_back(fine.picture[f]);
                if (!mesh.faceColors.empty()) skin.shape.faceColors.push_back(mesh.faceColors[fine.from[f]]);
                if (!mesh.faceGlows.empty()) skin.shape.faceGlows.push_back(mesh.faceGlows[fine.from[f]]);
            }
            if (body.soft) body.skins.push_back(std::move(skin));
        }
        const std::size_t every = std::max<std::size_t>((all.size() + mostTouching - 1) / mostTouching, 1);
        for (std::size_t i = 0; i < all.size(); i += every) body.touching.push_back(body.spotOf(all[i]));
    }

    void begin(const Pose& pose, const Facing& facing, const Vec3& at) {
        const Plan& plan = *plan_;
        places_ = placesOf(*plan.rig, pose, facing);
        lying_ = lyingAt(facing);
        at_ = at;
        time_ = 0;
        ripples_.clear();
        fastestDown_ = 0;
        lastStep_ = -rippleTime * 2;
        lastHeight_ = plan.rippling < 0 ? 0 : heightOf(places_, at);
        calm_ = plan.melts || std::any_of(plan_->bodies.begin(), plan_->bodies.end(), [](const Body& body) { return body.falls; }) ? 0 : 2 * stillTime; // nothing moves until something moves it
        calmAt_.clear();
        ball_.reset();
        now_.resize(plan.rest.size());
        const Vec3 up{0, plan.happening.fall, 0};
        turned_.clear();
        for (std::size_t i = 0; i < plan.bodies.size(); ++i) {
            const Body& body = plan.bodies[i];
            for (int w = body.first; w < body.first + body.weights(); ++w) now_[index(w)] = plus(plus(posedAs(i, plan.sunk[index(w)], places_, lying_), at), up);
            turned_.push_back(places_[i].turn);
        }
        before_ = now_;
        speed_.assign(now_.size(), {});
        if (plan.happening.fall > 0) {
            // A nudge that cannot be seen, or else loose parts can stay balanced on top of each other.
            for (std::size_t i = 0; i < plan.bodies.size(); ++i) {
                const Body& body = plan.bodies[i];
                if (plan.rig->joints[i].substance.hold != Hold::loose) continue;
                for (int w = body.first; w < body.first + body.weights(); ++w) speed_[index(w)] = times({1, 0, 0.6}, (plan.rest[index(w)].y - body.middle.y) * 0.3);
            }
        }
        lengths_.clear();
        for (const auto& link : plan.links) lengths_.push_back(length(minus(plan.sunk[index(link.a)], plan.sunk[index(link.b)])));
    }

    // ---- Moving ----

    static std::size_t index(int number) { return static_cast<std::size_t>(number); }

    // ---- Ripples ----

    [[nodiscard]] double heightOf(const std::vector<JointPlace>& places, const Vec3& at) const {
        return places[index(plan_->rippling)].of(plan_->rig->joints[index(plan_->rippling)].place).y + at.y;
    }

    // A foot comes down when the body stops going down, and so does something that hops. This works for any animation.
    void feelSteps(const std::vector<JointPlace>& next, const Vec3& at, double seconds) {
        if (plan_->rippling < 0) return;
        const double height = heightOf(next, at), down = (lastHeight_ - height) / seconds;
        lastHeight_ = height;
        if (down > leastStep / 10) {
            fastestDown_ = std::max(fastestDown_, down);
            return;
        }
        if (fastestDown_ >= leastStep) {
            // A little quicker than the steps, so that the last one is at the top when the next one begins.
            beginRipple(fastestDown_, (time_ - lastStep_) * 0.95);
            lastStep_ = time_;
        }
        fastestDown_ = 0;
    }

    void beginRipple(double speed, double lasts) {
        if (plan_->rippling < 0) return;
        ripples_.push_back({time_, std::clamp(lasts, leastRippleTime, rippleTime), softRipple + (1 - softRipple) * std::min(speed / hardLanding, 1.0)});
        calm_ = 0;
    }

    // How far ripples move a place of a part, both before the animation turns it.
    [[nodiscard]] Vec3 rippleAt(std::size_t i, const Vec3& place, double when) const {
        const Plan& plan = *plan_;
        const Body& body = plan.bodies[i];
        const Joint& joint = plan.rig->joints[i];
        if (!body.ripples || ripples_.empty()) return {};
        double soft = joint.substance.softness;
        if (body.painted) {
            const Vec3 own = undo(body.way, minus(place, body.middle));
            soft = SoftPaint::at(joint.substance.paint->softness, {own.x / body.size.x, own.y / body.size.y, own.z / body.size.z});
        }
        const double width = std::max((plan.rippleHigh - plan.rippleLow) * rippleWidth, 1e-6);
        Vec3 sum;
        for (const auto& one : ripples_) {
            const double share = (when - one.begun) / one.lasts;
            if (share <= 0 || share >= 1) continue;
            const double middle = plan.rippleLow - width + share * (plan.rippleHigh - plan.rippleLow + 2 * width);
            const auto along = [&](double height) { return std::clamp((height - middle) / width, -1.0, 1.0); };
            // How much of the ripple is below a height. What gets wider gets lower too, so that it keeps its volume.
            const auto below = [&](double height) { return width * (along(height) + 1 + std::sin(std::numbers::pi * along(height)) / std::numbers::pi) / 2; };
            const double wider = rippleSize * one.size * soft / 100, bulge = wider * (1 + std::cos(std::numbers::pi * along(place.y))) / 2;
            sum = plus(sum, {(place.x - joint.place.x) * bulge, -2 * wider * (below(place.y) - below(body.low)), (place.z - joint.place.z) * bulge});
        }
        return sum;
    }

    // What sits on a part that ripples goes along with it, and leans over the way its surface does.
    void ripple(std::vector<JointPlace>& places, double when) const {
        if (ripples_.empty()) return;
        const auto& joints = plan_->rig->joints;
        const std::vector<JointPlace> still = places;
        for (std::size_t i = 0; i < joints.size(); ++i) {
            for (std::size_t child = i; joints[child].parent >= 0; child = index(joints[child].parent)) {
                const std::size_t parent = index(joints[child].parent);
                if (!plan_->bodies[parent].ripples) continue;
                const Vec3& place = joints[child].place;
                const double reach = plan_->bodies[parent].size.y * 0.05;
                const Vec3 leans = times(minus(rippleAt(parent, plus(place, {0, reach, 0}), when), rippleAt(parent, minus(place, {0, reach, 0}), when)), 1 / (2 * reach));
                const Vec3 axis = apply(still[parent].turn, cross({0, 1, 0}, leans)), around = still[parent].of(place);
                const Vec3 by = apply(still[parent].turn, rippleAt(parent, place, when));
                const Rotation lean = turnedBy(axis, {});
                places[i] = {combine(lean, places[i].turn), plus(plus(around, by), apply(lean, minus(places[i].move, around)))};
            }
        }
    }

    // A puddle does not swing its arms, so it only turns with the whole model.
    [[nodiscard]] std::vector<JointPlace> lyingAt(const Facing& facing) const {
        Facing way;
        way.across = facing.across;
        return plan_->melts ? accursed::placesOf(*plan_->rig, {}, way) : std::vector<JointPlace>{};
    }
    [[nodiscard]] Vec3 posedAs(std::size_t body, const Vec3& place, const std::vector<JointPlace>& places, const std::vector<JointPlace>& lying) const {
        const double melt = plan_->bodies[body].melt;
        if (melt <= 0) return places[body].of(place);
        return plus(times(places[body].of(place), 1 - melt), times(lying[body].of(place), melt));
    }

    // Where the animation wants what it holds: the weights of parts that are held, and then the points of joints.
    [[nodiscard]] std::vector<Vec3> targetsAt(const std::vector<JointPlace>& places, const std::vector<JointPlace>& lying, const Vec3& at, double when) const {
        const Plan& plan = *plan_;
        std::vector<Vec3> targets;
        for (std::size_t i = 0; i < plan.bodies.size(); ++i) {
            const Body& body = plan.bodies[i];
            for (int w = body.first; body.held && w < body.first + body.weights(); ++w) targets.push_back(plus(places[i].of(plus(plan.rest[index(w)], rippleAt(i, plan.rest[index(w)], when))), at));
        }
        for (const auto& joint : plan.joined) {
            const JointPlace& own = places[index(joint.body)];
            for (const auto& place : joint.places) {
                const Vec3 wanted = joint.carrier < 0 ? posedAs(index(joint.body), place, places, lying) : own.of(place);
                if (joint.carrier < 0) {
                    targets.push_back(plus(wanted, at));
                } else { // measured in the carrier, before anything moves
                    const JointPlace& carrier = places[index(joint.carrier)];
                    targets.push_back(undo(carrier.turn, minus(wanted, carrier.move)));
                }
            }
        }
        return targets;
    }

    [[nodiscard]] static Vec3 placeAt(const Spot& spot, const std::vector<Vec3>& weights) {
        Vec3 sum;
        for (std::size_t i = 0; i < 8; ++i) sum = plus(sum, times(weights[index(spot.at[i])], spot.share[i]));
        return sum;
    }
    [[nodiscard]] double lightnessOf(const Spot& spot) const {
        double sum = 0;
        for (std::size_t i = 0; i < 8; ++i) sum += spot.share[i] * spot.share[i] * plan_->light[index(spot.at[i])];
        return sum;
    }
    void push(const Spot& spot, const Vec3& by) {
        for (std::size_t i = 0; i < 8; ++i) {
            const std::size_t w = index(spot.at[i]);
            now_[w] = plus(now_[w], times(by, spot.share[i] * plan_->light[w]));
        }
    }

    void oneStep(const std::vector<Vec3>& heldFrom, const std::vector<Vec3>& heldTo, double share, double floor, double seconds) {
        const Plan& plan = *plan_;
        std::size_t target = 0;
        const auto wanted = [&] {
            const Vec3 at = plus(times(heldFrom[target], 1 - share), times(heldTo[target], share));
            ++target;
            return at;
        };
        // Where the targets of the joints are, after those of the parts that are held.
        const std::vector<Vec3> joints = [&] {
            std::size_t held = 0;
            for (const auto& body : plan.bodies) held += body.held ? static_cast<std::size_t>(body.weights()) : 0;
            std::vector<Vec3> result;
            for (std::size_t i = held; i < heldTo.size(); ++i) result.push_back(plus(times(heldFrom[i], 1 - share), times(heldTo[i], share)));
            return result;
        }();
        before_ = now_;
        backwards_ = !backwards_;
        const bool settles = plan.happening.fall > 0 && !plan.joined.empty();
        if (settles) {
            // What is still a little out of place is put right first, without giving it any speed. Otherwise whatever lands jumps up again.
            for (int tries = 0; tries < triesInFall; ++tries) useJoints(joints, floor, 0);
            before_ = now_;
        }
        const double drag = std::max(1 - airDrag * seconds, 0.0);
        for (const auto& body : plan.bodies) {
            for (int w = body.first; w < body.first + body.weights(); ++w) {
                if (body.held) {
                    const Vec3 at = wanted();
                    if (plan.light[index(w)] <= 0) {
                        now_[index(w)] = at;
                        continue;
                    }
                }
                Vec3& speed = speed_[index(w)];
                if (body.falls) speed.y -= gravity * seconds;
                speed = times(speed, drag);
                now_[index(w)] = plus(now_[index(w)], times(speed, seconds));
            }
        }
        moveBall(floor, seconds);
        for (const auto& body : plan.bodies) {
            if (body.soft && !body.fixed()) useSprings(body, seconds);
        }
        for (int tries = 0; tries < (settles ? triesInFall : 1); ++tries) useJoints(joints, floor, seconds);
        for (const auto& body : plan.bodies) {
            if (body.fixed()) continue;
            for (int w = body.first; w < body.first + body.weights(); ++w) speed_[index(w)] = times(minus(now_[index(w)], before_[index(w)]), 1 / seconds);
            if (body.soft) calmDown(body, seconds);
        }
        if (settles && !plan.bounces) {
            // Hard things do not jump up from the ground, whatever is left of the pushes between their parts.
            double lowest = 1e9, all = 0, up = 0;
            for (std::size_t w = 0; w < now_.size(); ++w) {
                const double weight = plan.light[w] > 0 ? 1 / plan.light[w] : 0;
                all += weight;
                up += weight * speed_[w].y;
            }
            for (const auto& body : plan.bodies) {
                for (const auto& spot : body.touching) lowest = std::min(lowest, placeAt(spot, now_).y);
            }
            if (up > 0 && lowest < floor + nearGround) {
                for (auto& speed : speed_) speed.y -= up / all;
            }
        }
        for (const auto& joint : plan.joined) {
            if (joint.slow <= 0) continue; // a swinging part ends up hanging still
            const Body& body = plan.bodies[index(joint.body)];
            const Vec3 along = placeAt(joint.spots.front(), speed_);
            const double stays = std::exp(-joint.slow * seconds);
            for (int w = body.first; w < body.first + body.weights(); ++w) speed_[index(w)] = plus(along, times(minus(speed_[index(w)], along), stays));
        }
    }

    // With 0 seconds, springy joints are left alone.
    void useJoints(const std::vector<Vec3>& goals, double floor, double seconds) {
        const Plan& plan = *plan_;
        std::size_t next = 0;
        for (const auto& joint : plan.joined) {
            if (joint.give > 0 && seconds <= 0) {
                next += joint.spots.size();
                continue;
            }
            const double give = joint.give > 0 ? joint.give / (seconds * seconds) : 0;
            for (std::size_t p = 0; p < joint.spots.size(); ++p) {
                const Spot& own = joint.spots[p];
                const Vec3 goal = goals[next++];
                if (joint.carrier < 0) {
                    push(own, times(minus(goal, placeAt(own, now_)), 1 / (lightnessOf(own) + give)));
                    continue;
                }
                const Spot other = plan.bodies[index(joint.carrier)].spotOf(goal);
                Vec3 aim = placeAt(other, now_);
                if (!joint.shifted.empty()) aim = plus(aim, apply(lying_.front().turn, joint.shifted[p]));
                const Vec3 by = times(minus(aim, placeAt(own, now_)), 1 / (lightnessOf(own) + lightnessOf(other) + give));
                push(own, by);
                push(other, times(by, -1));
            }
        }
        for (std::size_t i = 0; i < plan.bodies.size(); ++i) {
            const Body& body = plan.bodies[i];
            touch(body, floor);
            if (!body.held && (!body.soft || (body.painted && body.firm.size() >= 4))) keepShape(body, i);
        }
    }

    void useSprings(const Body& body, double seconds) {
        const Plan& plan = *plan_;
        const double each = 1 / (seconds * seconds);
        const double stays = body.creep > 0 ? 1 - std::exp(-body.creep * seconds) : 0;
        const auto one = [&](std::size_t i) {
            const auto& [a, b, give, calm, even] = plan.links[i];
            const double lightA = plan.light[index(a)], lightB = plan.light[index(b)];
            const Vec3 between = minus(now_[index(a)], now_[index(b)]);
            const double long_ = length(between), off = long_ - lengths_[i];
            if (long_ < 1e-9) return;
            const Vec3 by = times(between, -off / (long_ * (lightA + lightB + give * each)));
            now_[index(a)] = plus(now_[index(a)], times(by, lightA));
            now_[index(b)] = minus(now_[index(b)], times(by, lightB));
            // Bent too far, some of it stays.
            const double most = body.yield * lengths_[i];
            if (stays > 0 && std::abs(off) > most) {
                const double first = length(minus(plan.sunk[index(a)], plan.sunk[index(b)]));
                lengths_[i] = std::clamp(lengths_[i] + (off - std::copysign(most, off)) * stays, first * 0.35, first * 1.8);
            }
        };
        // From the front and from the back in turns, so that it does not lean to one side.
        if (backwards_) for (std::size_t i = body.lastLink; i-- > body.firstLink;) one(i);
        else for (std::size_t i = body.firstLink; i < body.lastLink; ++i) one(i);
        for (std::size_t r = body.firstRoom; r < body.lastRoom; ++r) {
            const Room& room = plan.rooms[r];
            std::array<Vec3, 8> ways{};
            double volume = 0;
            for (const auto& four : sixths) {
                const Vec3 p0 = now_[index(room.at[static_cast<std::size_t>(four[0])])];
                const Vec3 a = minus(now_[index(room.at[static_cast<std::size_t>(four[1])])], p0), b = minus(now_[index(room.at[static_cast<std::size_t>(four[2])])], p0),
                           c = minus(now_[index(room.at[static_cast<std::size_t>(four[3])])], p0);
                const Vec3 ga = times(cross(b, c), 1.0 / 6), gb = times(cross(c, a), 1.0 / 6), gc = times(cross(a, b), 1.0 / 6);
                volume += dot(a, ga);
                ways[static_cast<std::size_t>(four[1])] = plus(ways[static_cast<std::size_t>(four[1])], ga);
                ways[static_cast<std::size_t>(four[2])] = plus(ways[static_cast<std::size_t>(four[2])], gb);
                ways[static_cast<std::size_t>(four[3])] = plus(ways[static_cast<std::size_t>(four[3])], gc);
                ways[static_cast<std::size_t>(four[0])] = minus(ways[static_cast<std::size_t>(four[0])], plus(ga, plus(gb, gc)));
            }
            double sum = 0;
            for (std::size_t i = 0; i < 8; ++i) sum += dot(ways[i], ways[i]) * plan.light[index(room.at[i])];
            if (sum < 1e-18) continue;
            const double by = -(volume - room.volume) / (sum + room.give * each);
            for (std::size_t i = 0; i < 8; ++i) now_[index(room.at[i])] = plus(now_[index(room.at[i])], times(ways[i], by * plan.light[index(room.at[i])]));
        }
    }

    // Slows down weights that move compared with their neighbors, but not the part as a whole.
    void calmDown(const Body& body, double seconds) {
        double calmNow = -1, share = 0, evenNow = 0, evenShare = 0;
        for (std::size_t i = body.firstLink; i < body.lastLink; ++i) {
            const auto& [a, b, give, calm, even] = plan_->links[i];
            if (calm != calmNow) calmNow = calm, share = (1 - std::exp(-calm * seconds)) * 0.5;
            const double lightA = plan_->light[index(a)], lightB = plan_->light[index(b)], all = (lightA + lightB) / 2;
            const Vec3 between = minus(now_[index(a)], now_[index(b)]);
            const double long2 = dot(between, between);
            if (long2 < 1e-18) continue;
            if (even != evenNow) evenNow = even, evenShare = (1 - std::exp(-even * seconds)) * 0.5;
            if (even > 0) {
                const Vec3 change = times(minus(speed_[index(a)], speed_[index(b)]), evenShare / all);
                speed_[index(a)] = minus(speed_[index(a)], times(change, lightA));
                speed_[index(b)] = plus(speed_[index(b)], times(change, lightB));
            }
            const Vec3 by = times(between, dot(minus(speed_[index(a)], speed_[index(b)]), between) / long2 * share / all);
            speed_[index(a)] = minus(speed_[index(a)], times(by, lightA));
            speed_[index(b)] = plus(speed_[index(b)], times(by, lightB));
        }
    }

    // Puts the weights of a hard part back in its own shape, turned and moved the way that fits best.
    void keepShape(const Body& body, std::size_t i) {
        const auto& rest = plan_->rest;
        Vec3 middle;
        for (const int w : body.firm) middle = plus(middle, times(now_[index(w)], 1.0 / static_cast<double>(body.firm.size())));
        Rotation sums{{}, {}, {}};
        for (const int w : body.firm) {
            const Vec3 off = minus(now_[index(w)], middle), own = minus(rest[index(w)], body.firmMiddle);
            sums.x = plus(sums.x, times(off, own.x));
            sums.y = plus(sums.y, times(off, own.y));
            sums.z = plus(sums.z, times(off, own.z));
        }
        Rotation& turn = turned_[i];
        for (int tries = 0; tries < 12; ++tries) {
            const Vec3 way = plus(plus(cross(turn.x, sums.x), cross(turn.y, sums.y)), cross(turn.z, sums.z));
            const double fits = std::abs(dot(turn.x, sums.x) + dot(turn.y, sums.y) + dot(turn.z, sums.z)) + 1e-12;
            const Vec3 by = times(way, 1 / fits);
            if (dot(by, by) < 1e-18) break;
            turn = turnedBy(by, turn);
        }
        for (const int w : body.firm) now_[index(w)] = plus(middle, apply(turn, minus(rest[index(w)], body.firmMiddle)));
    }

    void moveBall(double floor, double seconds) {
        const Plan& plan = *plan_;
        using Hit = Happening::Hit;
        const Hit from = plan.happening.hit;
        if (from == Hit::none) return;
        const double speed = std::max(plan.happening.hitSpeed, 0.1);
        const Vec3 way = from == Hit::above ? Vec3{0, -1, 0} : from == Hit::front ? Vec3{0, 0, 1} : from == Hit::back ? Vec3{0, 0, -1} : from == Hit::left ? Vec3{1, 0, 0} : Vec3{-1, 0, 0};
        const double ahead = 0.6; // seconds that it can be seen coming
        if (!ball_) {
            if (time_ < plan.happening.hitTime - ahead) return;
            // It arrives in time at the outside of the model, wherever that will have fallen to.
            Vec3 low{1e9, 1e9, 1e9}, high{-1e9, -1e9, -1e9};
            for (const auto& at : now_) {
                for (int d = 0; d < 3; ++d) part(low, d) = std::min(part(low, d), part(at, d)), part(high, d) = std::max(part(high, d), part(at, d));
            }
            const double wait = std::max(plan.happening.hitTime - time_, 0.0);
            double down = 0;
            if (plan.happening.fall > 0) {
                double fastest = 0;
                for (const auto& each : speed_) fastest = std::max(fastest, -each.y);
                down = std::clamp(fastest * wait + gravity * wait * wait / 2, 0.0, std::max(low.y - floor, 0.0));
            }
            const Vec3 middle = minus(times(plus(low, high), 0.5), {0, down, 0}), half = times(minus(high, low), 0.5);
            const double outside = std::abs(dot(half, way)) + plan.ballRadius + wait * speed;
            ball_ = Ball{minus(middle, times(way, outside)), times(way, speed)};
        }
        if (ball_->touched) ball_->speed.y -= gravity * seconds;
        const Vec3 start = ball_->at;
        ball_->at = plus(ball_->at, times(ball_->speed, seconds));
        const double radius = plan.ballRadius;
        for (const auto& body : plan.bodies) {
            for (const auto& spot : body.touching) {
                const Vec3 off = minus(placeAt(spot, now_), ball_->at);
                const double far2 = dot(off, off);
                if (far2 >= radius * radius || far2 < 1e-12) continue;
                ball_->touched = true;
                const double far_ = std::sqrt(far2), light = lightnessOf(spot);
                const Vec3 by = times(off, (radius - far_) / (far_ * (light + plan.ballLight)));
                push(spot, by);
                ball_->at = minus(ball_->at, times(by, plan.ballLight));
            }
        }
        if (ball_->touched) ball_->at.y = std::max(ball_->at.y, floor + radius);
        ball_->speed = times(minus(ball_->at, start), 1 / seconds);
        if (ball_->at.y <= floor + radius + 1e-9) ball_->speed = times(ball_->speed, std::max(1 - 1.5 * seconds, 0.0)); // rolling to a stop
    }

    void touch(const Body& body, double floor) {
        if (body.held) return;
        double lowest = 1e9;
        for (int w = body.first; w < body.first + body.weights(); ++w) lowest = std::min(lowest, now_[index(w)].y);
        if (lowest > floor + (body.soft ? 0 : length(body.size) / 2)) return;
        // All points at the same moment, because one after the other would make it turn when it lands flat.
        struct Touch {
            const Spot* spot;
            Vec3 by;
        };
        std::vector<Touch> touches;
        std::vector<Vec3> pushed(static_cast<std::size_t>(body.weights()));
        for (int tries = 0; tries < 3; ++tries) {
            touches.clear();
            for (const auto& spot : body.touching) {
                const Vec3 at = placeAt(spot, now_);
                const double deep = floor - at.y;
                if (deep <= 1e-12) continue;
                Vec3 slide = minus(at, placeAt(spot, before_));
                slide.y = 0;
                const double far_ = length(slide);
                Vec3 by{0, deep, 0};
                if (body.falls && far_ > 1e-12) by = minus(by, times(slide, std::min(grip * deep / far_, 1.0)));
                touches.push_back({&spot, by});
            }
            if (touches.empty()) return;
            std::fill(pushed.begin(), pushed.end(), Vec3{});
            for (const auto& one : touches) {
                for (std::size_t i = 0; i < 8; ++i) {
                    Vec3& to = pushed[index(one.spot->at[i] - body.first)];
                    to = plus(to, times(one.by, one.spot->share[i]));
                }
            }
            // Together they are pushed as far as fits all of them best.
            double wanted = 0, moved = 0;
            for (const auto& one : touches) {
                Vec3 goes;
                for (std::size_t i = 0; i < 8; ++i) goes = plus(goes, times(pushed[index(one.spot->at[i] - body.first)], one.spot->share[i]));
                wanted += dot(one.by, goes);
                moved += dot(goes, goes);
            }
            if (moved < 1e-30) return;
            for (std::size_t w = 0; w < pushed.size(); ++w) now_[index(body.first) + w] = plus(now_[index(body.first) + w], times(pushed[w], wanted / moved));
        }
    }

    // ---- Showing it ----

    // Where a part has taken the things that belong to it.
    [[nodiscard]] JointPlace placeOf(const Body& body, std::size_t i) const {
        Vec3 middle;
        for (int w = body.first; w < body.first + body.weights(); ++w) middle = plus(middle, times(now_[index(w)], 1.0 / body.weights()));
        Rotation turn = turned_[i];
        if (body.soft) { // about the way its middle is turned
            const Spot spot = body.spotOf(body.middle);
            Rotation ways{{}, {}, {}};
            for (std::size_t c = 0; c < 8; ++c) {
                const Vec3& at = now_[index(spot.at[c])];
                ways.x = plus(ways.x, times(at, c & 1 ? 1 : -1));
                ways.y = plus(ways.y, times(at, c & 2 ? 1 : -1));
            }
            const Vec3 x = unit(ways.x), y = unit(minus(ways.y, times(x, dot(x, ways.y))));
            const Rotation is{x, y, cross(x, y)}, back{{body.way.x.x, body.way.y.x, body.way.z.x}, {body.way.x.y, body.way.y.y, body.way.z.y}, {body.way.x.z, body.way.y.z, body.way.z.z}};
            turn = combine(is, back);
        }
        return {turn, minus(minus(middle, at_), apply(turn, body.middle))};
    }

    [[nodiscard]] LookPart drawn(const Body& body, const Skin& skin) const {
        // How far each weight's surroundings are stretched and turned, along the part's own directions.
        std::vector<Rotation> stretched;
        stretched.reserve(static_cast<std::size_t>(body.weights()));
        const auto along = [&](std::array<int, 3> at, std::size_t d) {
            std::array<int, 3> low = at, high = at;
            low[d] = std::max(at[d] - 1, 0);
            high[d] = std::min(at[d] + 1, body.count[d] - 1);
            return times(minus(now_[index(body.number(high[0], high[1], high[2]))], now_[index(body.number(low[0], low[1], low[2]))]), 1 / ((high[d] - low[d]) * part(body.apart, static_cast<int>(d))));
        };
        for (int z = 0; z < body.count[2]; ++z) {
            for (int y = 0; y < body.count[1]; ++y) {
                for (int x = 0; x < body.count[0]; ++x) {
                    const Vec3 a = along({x, y, z}, 0), b = along({x, y, z}, 1), c = along({x, y, z}, 2);
                    stretched.push_back({cross(b, c), cross(c, a), cross(a, b)}); // which is how normals turn
                }
            }
        }
        Mesh mesh = skin.shape;
        Vec3 low{1e9, 1e9, 1e9}, high{-1e9, -1e9, -1e9};
        mesh.points.reserve(skin.spots.size());
        for (const auto& spot : skin.spots) {
            const Vec3 at = placeAt(spot, now_);
            for (int d = 0; d < 3; ++d) part(low, d) = std::min(part(low, d), part(at, d)), part(high, d) = std::max(part(high, d), part(at, d));
            mesh.points.push_back(at);
        }
        const Vec3 middle = times(plus(low, high), 0.5);
        Vec3 size = minus(high, low);
        for (int d = 0; d < 3; ++d) part(size, d) = std::max(part(size, d), 1e-4);
        for (auto& at : mesh.points) at = {(at.x - middle.x) / size.x, (at.y - middle.y) / size.y, (at.z - middle.z) / size.z};
        for (std::size_t f = 0; f < mesh.faces.size(); ++f) {
            std::vector<Vec3> normals;
            for (std::size_t c = 0; c < mesh.faces[f].size(); ++c) {
                const Spot& spot = skin.spots[mesh.faces[f][c]];
                Rotation ways{{}, {}, {}};
                for (std::size_t i = 0; i < 8; ++i) {
                    const Rotation& one = stretched[index(spot.at[i] - body.first)];
                    ways.x = plus(ways.x, times(one.x, spot.share[i]));
                    ways.y = plus(ways.y, times(one.y, spot.share[i]));
                    ways.z = plus(ways.z, times(one.z, spot.share[i]));
                }
                const Vec3 normal = apply(ways, skin.normals[f][c]);
                normals.push_back(per(dot(normal, normal) > 1e-18 ? unit(normal) : Vec3{0, 1, 0}, size));
            }
            mesh.cornerNormals.push_back(std::move(normals));
        }
        LookPart look = skin.look;
        look.position = minus(middle, at_);
        look.turn = {};
        look.size = size;
        look.mesh = std::make_shared<const Mesh>(std::move(mesh));
        return plan_->rig->zIsHeight ? swapUp(look) : look;
    }

    static std::shared_ptr<const Mesh> ballShape() {
        static const auto shape = [] {
            constexpr int around = 20, rows = 10;
            Mesh mesh;
            for (int r = 0; r <= rows; ++r) {
                for (int a = 0; a < around; ++a) {
                    const double up = std::numbers::pi * r / rows, across = 2 * std::numbers::pi * a / around;
                    mesh.points.push_back({0.5 * std::sin(up) * std::cos(across), 0.5 * std::cos(up), 0.5 * std::sin(up) * std::sin(across)});
                }
            }
            const auto number = [&](int r, int a) { return static_cast<std::uint32_t>(r * around + a % around); };
            for (int r = 0; r < rows; ++r) {
                for (int a = 0; a < around; ++a) {
                    Mesh::Face face{number(r, a), number(r, a + 1), number(r + 1, a + 1), number(r + 1, a)};
                    if (r == 0) face.erase(face.begin());
                    else if (r == rows - 1) face.pop_back();
                    std::vector<Vec3> normals;
                    for (const auto p : face) normals.push_back(times(mesh.points[p], 2));
                    mesh.faces.push_back(std::move(face));
                    mesh.cornerNormals.push_back(std::move(normals));
                }
            }
            return std::make_shared<const Mesh>(std::move(mesh));
        }();
        return shape;
    }

    std::shared_ptr<const Plan> plan_;
    std::vector<JointPlace> lying_;  // the same without its pose, when something melts
    std::vector<JointPlace> places_; // where the animation wants every joint now
    Vec3 at_;
    double time_ = 0;
    std::vector<Vec3> calmAt_; // where everything was when it last moved
    double calm_ = 0;          // seconds since then
    bool backwards_ = false;
    std::vector<Ripple> ripples_;
    double lastStep_ = -rippleTime;           // when that was
    double lastHeight_ = 0, fastestDown_ = 0; // of the first part that ripples
    std::vector<Vec3> now_, before_, speed_; // of every weight
    std::vector<double> lengths_;            // of the springs, which dents change
    std::vector<Rotation> turned_;           // each hard part
    std::optional<Ball> ball_;
};

} // namespace

const std::vector<NamedSubstance>& usualSubstances() {
    static const std::vector<NamedSubstance> all{
        {"Firm, never bends", {0, 100, 40}}, {"Metal, keeps dents", {11, 10, 10}}, {"Rubber", {30, 100, 60}},
        {"Flesh", {49, 100, 30}},              {"Jelly", {70, 100, 80}},              {"Clay, keeps its new shape", {66, 0, 0}}, {"A puddle", {100, 100, 40}}};
    return all;
}

bool hasPhysics(const Rig& rig) {
    return std::any_of(rig.joints.begin(), rig.joints.end(), [](const Joint& joint) { return !joint.substance.still(); });
}

std::unique_ptr<SoftSolver> makeSoftSolver() { return std::make_unique<Solver>(); }

} // namespace accursed

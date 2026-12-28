// Made by AI
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "accursed/kernel/kernel.hpp"
#include "check.hpp"

using namespace accursed;
using Log = std::vector<std::string>;

namespace {

class FakeModule final : public Module {
public:
    FakeModule(ModuleInfo info, Log& log, bool breaks = false) : info_(std::move(info)), log_(log), breaks_(breaks) {}
    ModuleInfo info() const override { return info_; }
    void start(Kernel&) override {
        log_.push_back("start " + info_.name);
        if (breaks_) throw std::runtime_error("broken on purpose");
    }
    void update(double) override { log_.push_back("update " + info_.name); }
    void stop() noexcept override { log_.push_back("stop " + info_.name); }

private:
    ModuleInfo info_;
    Log& log_;
    bool breaks_;
};

struct Greeter {
    virtual ~Greeter() = default;
    virtual std::string greet() const = 0;
};

class GreeterModule final : public Module, public Greeter {
public:
    explicit GreeterModule(std::string name) : name_(std::move(name)) {}
    ModuleInfo info() const override { return {name_, {}, {{"greeter", {}}}, {}}; }
    void start(Kernel& kernel) override { kernel.provide<Greeter>(*this); }
    std::string greet() const override { return "hello from " + name_; }

private:
    std::string name_;
};

struct Ping {
    int value;
};

} // namespace

int main() {
    test("modules start after what they need and stop in reverse", [] {
        Log log;
        Kernel kernel;
        kernel.add(std::make_unique<FakeModule>(ModuleInfo{"game", {}, {}, {{"physics", {}}, {"world", {}}}}, log));
        kernel.add(std::make_unique<FakeModule>(ModuleInfo{"physics", {}, {{"physics", {}}}, {{"world", {}}}}, log));
        kernel.add(std::make_unique<FakeModule>(ModuleInfo{"world", {}, {{"world", {}}}, {}}, log));
        kernel.start();
        CHECK((kernel.startOrder() == Log{"world", "physics", "game"}));
        kernel.update(0.016);
        kernel.stop();
        CHECK((log == Log{"start world", "start physics", "start game", "update world", "update physics",
                          "update game", "stop game", "stop physics", "stop world"}));
    });

    test("a bad match is refused with a clear message", [] {
        Log log;
        Kernel missing;
        missing.add(std::make_unique<FakeModule>(ModuleInfo{"game", {}, {}, {{"world", {1, 0}}}}, log));
        CHECK_FAILS(missing.start(), "'game' needs 'world' 1.0, but no module provides it");

        for (const Version wanted : {Version{2, 0}, Version{1, 5}}) {
            Kernel old;
            old.add(std::make_unique<FakeModule>(ModuleInfo{"game", {}, {}, {{"world", wanted}}}, log));
            old.add(std::make_unique<FakeModule>(ModuleInfo{"w", {}, {{"world", {1, 4}}}, {}}, log));
            CHECK_FAILS(old.start(), "but 'w' provides 1.4");
        }

        Kernel circle;
        circle.add(std::make_unique<FakeModule>(ModuleInfo{"a", {}, {{"a", {}}}, {{"b", {}}}}, log));
        circle.add(std::make_unique<FakeModule>(ModuleInfo{"b", {}, {{"b", {}}}, {{"a", {}}}}, log));
        CHECK_FAILS(circle.start(), "in a circle: 'a' needs 'b' needs 'a'");
        CHECK(log.empty());
    });

    test("a newer minor version is accepted", [] {
        Log log;
        Kernel kernel;
        kernel.add(std::make_unique<FakeModule>(ModuleInfo{"game", {}, {}, {{"world", {1, 2}}}}, log));
        kernel.add(std::make_unique<FakeModule>(ModuleInfo{"w", {}, {{"world", {1, 4}}}, {}}, log));
        kernel.start();
        CHECK(kernel.running());
    });

    test("one module can be swapped for another", [] {
        Kernel undecided;
        undecided.add(std::make_unique<GreeterModule>("plain"));
        undecided.add(std::make_unique<GreeterModule>("fancy"));
        CHECK_FAILS(undecided.start(), "More than one module provides 'greeter'");

        for (const std::string name : {"plain", "fancy"}) {
            Kernel kernel;
            kernel.add(std::make_unique<GreeterModule>("plain"));
            kernel.add(std::make_unique<GreeterModule>("fancy"));
            kernel.choose("greeter", name);
            kernel.start();
            CHECK(kernel.get<Greeter>().greet() == "hello from " + name);
            CHECK(kernel.startOrder().size() == 1);
            kernel.stop();
            CHECK(kernel.find<Greeter>() == nullptr);
        }

        Kernel wrong;
        wrong.add(std::make_unique<GreeterModule>("plain"));
        wrong.choose("greeter", "missing");
        CHECK_FAILS(wrong.start(), "'missing' was chosen for 'greeter'");
    });

    test("a module that fails to start stops the ones before it", [] {
        Log log;
        Kernel kernel;
        kernel.add(std::make_unique<FakeModule>(ModuleInfo{"good", {}, {}, {}}, log));
        kernel.add(std::make_unique<FakeModule>(ModuleInfo{"bad", {}, {}, {}}, log, true));
        CHECK_FAILS(kernel.start(), "broken on purpose");
        CHECK(!kernel.running());
        CHECK((log == Log{"start good", "start bad", "stop bad", "stop good"}));
        CHECK_FAILS(kernel.update(0.016), "must be started");
    });

    test("messages reach listeners until they stop listening", [] {
        MessageBus bus;
        int total = 0;
        Subscription late;
        auto first = bus.subscribe<Ping>([&](const Ping& ping) {
            total += ping.value;
            late = bus.subscribe<Ping>([&](const Ping& inner) { total += 100 * inner.value; });
        });
        bus.publish(Ping{1});
        CHECK(total == 1);
        first.reset();
        bus.publish(Ping{2});
        CHECK(total == 201);
        late.reset();
        bus.publish(Ping{3});
        CHECK(total == 201);
    });

    return failures == 0 ? 0 : 1;
}

// Made by AI
// A mod with a C++ module, for modding_tests.cpp. It becomes test_mod.dll.

#include "accursed/commands/commands.hpp"
#include "accursed/modding/native.hpp"

namespace {

class Wave final : public accursed::Module {
public:
    accursed::ModuleInfo info() const override { return {"test-wave", {1, 0}, {}, {{"commands", {1, 0}}}}; }
    void start(accursed::Kernel& kernel) override {
        kernel.get<accursed::Commands>().addReader([](const std::string& name, const accursed::Doer&) -> std::optional<std::string> {
            return name == "wave" ? std::optional<std::string>("hello from a mod") : std::nullopt;
        });
    }
};

} // namespace

ACCURSED_MODULE { kernel.add(std::make_unique<Wave>()); }

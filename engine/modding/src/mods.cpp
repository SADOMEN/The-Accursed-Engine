// Made by AI
#include "accursed/modding/modding.hpp"

#include <algorithm>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <utility>

#include "accursed/commands/commands.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/project/assets.hpp"
#include "accursed/project/game_files.hpp"

namespace accursed {

namespace {

namespace fs = std::filesystem;

std::vector<std::string> namesIn(const std::string& text) {
    std::vector<std::string> all;
    std::istringstream pieces(text);
    for (std::string piece; std::getline(pieces, piece, ',');) {
        if (!trimmed(piece).empty()) all.push_back(trimmed(piece));
    }
    return all;
}
bool has(const std::vector<std::string>& all, const std::string& name) { return std::find(all.begin(), all.end(), name) != all.end(); }

// What the player chose, in mods/mods.txt.
struct Choices {
    std::vector<std::string> order, off;
};
Choices readChoices(const fs::path& game) {
    const fs::path file = game / "mods" / "mods.txt";
    std::error_code none;
    if (!fs::is_regular_file(file, none)) return {};
    const auto sections = parseText(readTextFile(file, "mods/mods.txt"), "mods/mods.txt");
    Fields fields(sections.front());
    Choices made{namesIn(fields.text("order", "")), namesIn(fields.text("off", ""))};
    fields.finish();
    return made;
}
void writeChoices(const fs::path& game, const Choices& choices) {
    const auto list = [](const std::vector<std::string>& names) {
        std::string text;
        for (const auto& name : names) text += (text.empty() ? "" : ", ") + name;
        return text;
    };
    std::string text = "# Which mods are used. Later ones in 'order' win when two change the same thing.\n";
    if (!choices.order.empty()) text += "order = " + list(choices.order) + "\n";
    if (!choices.off.empty()) text += "off = " + list(choices.off) + "\n";
    std::ofstream file(game / "mods" / "mods.txt", std::ios::binary | std::ios::trunc);
    file << text;
    if (!file.flush()) throw CommandError("mods/mods.txt could not be saved");
}

ModData readMod(const fs::path& folder) {
    ModData mod{.name = toText(folder.filename()), .folder = folder};
    mod.title = mod.name;
    const std::string file = "mods/" + mod.name + "/mod.txt";
    try {
        const auto sections = parseText(readTextFile(folder / "mod.txt", file), file);
        Fields fields(sections.front());
        mod.title = fields.text("title", mod.name);
        mod.version = fields.text("version", "");
        mod.by = fields.text("by", "");
        mod.text = fields.text("text", "");
        mod.needs = namesIn(fields.text("needs", ""));
        mod.after = namesIn(fields.text("after", ""));
        mod.module = fields.text("module", "");
        fields.finish();
        // Only a file of the mod itself.
        const fs::path module = toPath(mod.module);
        if (!mod.module.empty() && (module.has_parent_path() || module.has_root_path() || lowercase(toText(module.extension())) != ".dll")) throw ProjectError("'module' should be the name of a .dll file right in the folder of the mod");
#ifndef _WIN32
        // A mod for both systems has two files with the same name.
        if (!mod.module.empty()) mod.module = toText(toPath(mod.module).replace_extension(".so"));
#endif
    } catch (const std::exception& error) {
        mod.problem = error.what();
    }
    return mod;
}

} // namespace

std::vector<ModData> readMods(const fs::path& game) {
    const Choices choices = readChoices(game);
    std::map<std::string, ModData> found;
    std::error_code none;
    for (fs::directory_iterator entry(game / "mods", none), end; !none && entry != end; entry.increment(none)) {
        std::error_code gone;
        if (!entry->is_directory(gone) || !fs::exists(entry->path() / "mod.txt", gone)) continue;
        ModData mod = readMod(entry->path());
        mod.on = !has(choices.off, mod.name);
        found.emplace(mod.name, std::move(mod));
    }
    // One that needs something that cannot be used cannot be used itself, and so on.
    for (bool changed = true; changed;) {
        changed = false;
        for (auto& [name, mod] : found) {
            for (const auto& other : mod.needs) {
                const auto needed = found.find(other);
                if (!mod.active() || (needed != found.end() && needed->second.active())) continue;
                mod.problem = "It needs the mod '" + other + "'" + (needed == found.end() ? "" : ", which is off or has a problem");
                changed = true;
            }
        }
    }
    // The order of the player and then the alphabet, but never before what it needs.
    std::vector<std::string> wanted;
    for (const auto& name : choices.order) {
        if (found.contains(name) && !has(wanted, name)) wanted.push_back(name);
    }
    for (const auto& [name, mod] : found) {
        if (!has(wanted, name)) wanted.push_back(name);
    }
    std::vector<ModData> sorted;
    std::set<std::string> done, busy;
    const std::function<void(const std::string&)> place = [&](const std::string& name) {
        if (done.contains(name) || !found.contains(name)) return;
        ModData& mod = found.at(name);
        if (!busy.insert(name).second) {
            mod.problem = "It needs a mod that needs this one";
            return;
        }
        for (const auto* list : {&mod.needs, &mod.after}) {
            for (const auto& other : *list) place(other);
        }
        done.insert(name);
        sorted.push_back(mod);
    };
    for (const auto& name : wanted) place(name);
    return sorted;
}

std::vector<std::string> conflictsOf(const std::vector<ModData>& mods) {
    std::map<std::string, std::vector<std::string>> changes; // what, and the mods that change it
    for (const auto& mod : mods) {
        if (!mod.active()) continue;
        std::error_code none;
        for (fs::recursive_directory_iterator entry(mod.folder, none), end; !none && entry != end; entry.increment(none)) {
            std::error_code gone;
            const fs::path name = entry->path().lexically_relative(mod.folder);
            if (!entry->is_regular_file(gone) || !name.has_parent_path()) continue; // mod.txt, and notes next to it
            const std::string text = name.generic_string();
            if (*name.begin() != "add") {
                changes[text].push_back(mod.title);
                continue;
            }
            // Two mods can add to the same file, as long as they do not change the same setting.
            try {
                for (const auto& section : parseText(readTextFile(entry->path(), text), text)) {
                    if (!section.kind.empty() && section.name.empty()) continue;
                    for (const auto& setting : section.settings) {
                        auto& all = changes["'" + setting.key + "' of " + (section.kind.empty() ? text.substr(4) : "[" + section.kind + " " + section.name + "]")];
                        if (!has(all, mod.title)) all.push_back(mod.title);
                    }
                }
            } catch (const std::exception&) {
                // Loading the game tells about this.
            }
        }
    }
    std::vector<std::string> lines;
    for (const auto& [what, who] : changes) {
        if (who.size() < 2) continue;
        std::string line = what + " is changed by ";
        for (const auto& mod : who) line += (&mod == &who.front() ? "" : ", ") + mod;
        lines.push_back(line + ". The last one is used");
    }
    return lines;
}

namespace {

class ModsModule final : public Module, public Mods {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-mods", {0, 1}, {{"mods", {1, 0}}}, {{"assets", {1, 1}}, {"commands", {1, 0}}, {"interface", {1, 0}}}};
    }

    void start(Kernel& kernel) override {
        interface_ = &kernel.get<Interface>();
        commands_ = &kernel.get<Commands>();
        // Asked each time that the game loads.
        kernel.get<Assets>().addFolders([this](const fs::path& game) {
            game_ = game;
            mods_ = readMods(game);
            std::vector<fs::path> folders;
            for (const auto& mod : mods_) {
                if (mod.active()) folders.push_back(mod.folder);
            }
            return folders;
        });
        const auto nothing = [](const std::string& rest) {
            if (!rest.empty()) throw CommandError("'" + rest + "' does not belong here");
        };
        commands_->add({"mods", "mods: shows the mods of this game, to turn them on and off", [this](const std::string&, const Doer&) { showMenu(); }, nothing});
        commands_->add({"use mod", "use mod <name>: turns a mod on", [this](const std::string& rest, const Doer&) { setOn(rest, true); }, {}});
        commands_->add({"stop mod", "stop mod <name>: turns a mod off", [this](const std::string& rest, const Doer&) { setOn(rest, false); }, {}});
        commands_->addReader([this](const std::string& name, const Doer&) -> std::optional<std::string> {
            if (!name.starts_with("mod ")) return std::nullopt;
            for (const auto& mod : mods_) {
                if (mod.name == name.substr(4)) return mod.active() ? "on" : "off";
            }
            return "off";
        });
        kernel.provide<Mods>(*this);
    }
    void stop() noexcept override { mods_.clear(); }

    const std::vector<ModData>& all() const override { return mods_; }
    std::vector<std::string> conflicts() const override { return conflictsOf(mods_); }

    void setOn(const std::string& name, bool on) override {
        const auto mod = std::find_if(mods_.begin(), mods_.end(), [&](const ModData& one) { return one.name == name; });
        if (mod == mods_.end()) throw CommandError("There is no mod named '" + name + "'");
        Choices choices = readChoices(game_);
        std::erase(choices.off, name);
        if (!on) choices.off.push_back(name);
        writeChoices(game_, choices);
        mod->on = on; // for the menu, until the game has loaded again
        if (!on) return;
        // Turning one on turns on what it needs as well.
        for (const auto& other : std::vector(mod->needs)) {
            const auto needed = std::find_if(mods_.begin(), mods_.end(), [&](const ModData& one) { return one.name == other; });
            if (needed != mods_.end() && !needed->on) setOn(other, true);
        }
    }

private:
    void showMenu() {
        MenuData menu{.title = interface_->translate("Mods"), .text = "", .choices = {}};
        for (const auto& mod : mods_) {
            std::string line = (mod.on ? "[x] " : "[  ] ") + mod.title + (mod.version.empty() ? "" : " " + mod.version) + (mod.by.empty() ? "" : "   " + mod.by);
            if (mod.on && !mod.problem.empty()) line += "   " + mod.problem;
            menu.choices.push_back({line, [this, name = mod.name, on = !mod.on] {
                try {
                    setOn(name, on);
                } catch (const std::exception& error) {
                    interface_->say(error.what());
                }
                showMenu();
            }});
        }
        if (mods_.empty()) menu.text = interface_->translate("This game has no mods. Put them in its folder named mods");
        const auto lines = conflicts();
        for (std::size_t i = 0; i < std::min<std::size_t>(lines.size(), 5); ++i) menu.text += (menu.text.empty() ? "" : "\n") + lines[i];
        interface_->open(std::move(menu));
    }

    fs::path game_;
    std::vector<ModData> mods_;
    Interface* interface_ = nullptr;
    Commands* commands_ = nullptr;
};

} // namespace

std::unique_ptr<Module> makeMods() { return std::make_unique<ModsModule>(); }

} // namespace accursed

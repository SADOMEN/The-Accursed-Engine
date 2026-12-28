// Made by AI
#include <algorithm>
#include <fstream>
#include <iterator>

#include "accursed/project/model.hpp"
#include "accursed/saves/saves.hpp"

namespace accursed {

namespace {

namespace fs = std::filesystem;

class FileStorage final : public SaveStorage {
public:
    void open(const fs::path& game) override { folder_ = game / "saves"; }

    void write(const std::string& name, const std::string& text) override {
        std::error_code problem;
        fs::create_directories(folder_, problem);
        // In one go, so a computer that stops halfway still has the old one.
        const fs::path file = fileOf(name), unfinished = fs::path(file).concat(".saving");
        {
            std::ofstream to(unfinished, std::ios::binary);
            to << text;
            to.flush();
            if (!to) throw SaveError("Could not write " + toText(file));
        }
        fs::rename(unfinished, file, problem);
        if (problem) throw SaveError("Could not write " + toText(file));
    }

    std::optional<std::string> read(const std::string& name) override {
        std::ifstream from(fileOf(name), std::ios::binary);
        if (!from) return std::nullopt;
        return std::string{std::istreambuf_iterator<char>(from), {}};
    }

    std::vector<std::string> names() override {
        std::vector<std::string> all;
        std::error_code none;
        for (fs::directory_iterator entry(folder_, none), end; !none && entry != end; entry.increment(none)) {
            if (entry->path().extension() == ".txt") all.push_back(toText(entry->path().stem()));
        }
        std::sort(all.begin(), all.end());
        return all;
    }

    void remove(const std::string& name) override {
        std::error_code none;
        fs::remove(fileOf(name), none);
    }

private:
    [[nodiscard]] fs::path fileOf(const std::string& name) const { return folder_ / toPath(name + ".txt"); }
    fs::path folder_;
};

} // namespace

std::unique_ptr<SaveStorage> makeFileStorage() { return std::make_unique<FileStorage>(); }

} // namespace accursed

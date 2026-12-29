// Made by AI
#include "accursed/game/packing.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "accursed/game/engine_modules.hpp"
#include "accursed/project/game_files.hpp"
#include "accursed/rendering/image_file.hpp"

namespace accursed {

namespace {

namespace fs = std::filesystem;

// A name that Windows accepts for a file.
std::string fileName(const std::string& title) {
    std::string name;
    for (const char c : title) {
        if (static_cast<unsigned char>(c) >= 32 && std::string("<>:\"/\\|?*").find(c) == std::string::npos) name += c;
    }
    while (!name.empty() && (name.back() == '.' || name.back() == ' ')) name.pop_back();
    return name.empty() ? "game" : name;
}

// The part of Visual C++ that the program uses, which not every computer has.
std::vector<fs::path> libraries() {
    std::vector<fs::path> all;
#ifdef _WIN32
    for (const wchar_t* name : {L"vcruntime140.dll", L"vcruntime140_1.dll", L"msvcp140.dll", L"msvcp140_atomic_wait.dll"}) {
        const HMODULE library = GetModuleHandleW(name);
        std::vector<wchar_t> file(32768);
        if (library && GetModuleFileNameW(library, file.data(), static_cast<DWORD>(file.size())) > 0) all.emplace_back(file.data());
    }
#endif
    return all;
}

// Programs for Linux say so in their first letters.
bool forLinux(const fs::path& program) {
    char first[4]{};
    std::ifstream(program, std::ios::binary).read(first, 4);
    return std::string(first, 4) == "\x7F" "ELF";
}

std::string bytesOf(const fs::path& file) {
    std::ifstream from(file, std::ios::binary);
    std::string bytes{std::istreambuf_iterator<char>(from), {}};
    if (!from.good() && !from.eof()) throw ProjectError("Could not read " + toText(file));
    return bytes;
}

// Numbers as they are in files of Windows: the lowest byte first.
void put(std::string& to, std::uint32_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) to += static_cast<char>(value >> (8 * i) & 0xFF);
}

// ---- The icon ----

// The whole picture in a square of this size, with nothing at the sides that are left over.
Image square(const Image& picture, int size) {
    Image result{size, size, std::vector<std::uint8_t>(static_cast<std::size_t>(size) * size * 4)};
    const double scale = static_cast<double>(std::max(picture.width, picture.height)) / size;
    const double left = (size * scale - picture.width) / 2, top = (size * scale - picture.height) / 2;
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            // The average of what is under this pixel. A small picture keeps its sharp pixels.
            const int fromX = static_cast<int>(std::floor(x * scale - left)), toX = std::max(static_cast<int>(std::floor((x + 1) * scale - left)), fromX + 1);
            const int fromY = static_cast<int>(std::floor(y * scale - top)), toY = std::max(static_cast<int>(std::floor((y + 1) * scale - top)), fromY + 1);
            std::array<double, 4> sum{};
            for (int sy = fromY; sy < toY; ++sy) {
                for (int sx = fromX; sx < toX; ++sx) {
                    if (sx < 0 || sy < 0 || sx >= picture.width || sy >= picture.height) continue;
                    const std::uint8_t* pixel = &picture.pixels[(static_cast<std::size_t>(sy) * static_cast<std::size_t>(picture.width) + static_cast<std::size_t>(sx)) * 4];
                    for (std::size_t c = 0; c < 3; ++c) sum[c] += pixel[c] * pixel[3];
                    sum[3] += pixel[3];
                }
            }
            std::uint8_t* made = &result.pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(size) + static_cast<std::size_t>(x)) * 4];
            if (sum[3] <= 0) continue;
            for (std::size_t c = 0; c < 3; ++c) made[c] = static_cast<std::uint8_t>(std::lround(sum[c] / sum[3]));
            made[3] = static_cast<std::uint8_t>(std::lround(sum[3] / ((toX - fromX) * static_cast<double>(toY - fromY))));
        }
    }
    return result;
}

// ---- The zip file ----

std::uint32_t checkOf(const std::string& bytes) {
    static const std::array<std::uint32_t, 256> table = [] {
        std::array<std::uint32_t, 256> all{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t value = i;
            for (int bit = 0; bit < 8; ++bit) value = (value & 1) != 0 ? 0xEDB88320u ^ (value >> 1) : value >> 1;
            all[i] = value;
        }
        return all;
    }();
    std::uint32_t value = 0xFFFFFFFFu;
    for (const char c : bytes) value = table[(value ^ static_cast<unsigned char>(c)) & 0xFF] ^ (value >> 8);
    return ~value;
}

// ---- The console ----

// Adds or changes on = no under [console].
std::string withoutConsole(const std::string& text) {
    std::string result, line;
    bool inside = false, done = false;
    const auto add = [&](std::string given) {
        const bool returns = !given.empty() && given.back() == '\r';
        std::string plain = lowercase(given);
        std::erase_if(plain, [](char c) { return c == ' ' || c == '\t' || c == '\r'; });
        if (plain.starts_with("[")) inside = plain.starts_with("[console]");
        else if (inside && plain.starts_with("on=")) return;
        result += given + "\n";
        if (inside && plain.starts_with("[")) {
            result += returns ? "on = no\r\n" : "on = no\n";
            done = true;
        }
    };
    for (const char c : text) {
        if (c == '\n') add(std::exchange(line, {}));
        else line += c;
    }
    if (!line.empty()) add(line);
    return done ? result : result + "\n[console]\non = no\n";
}

} // namespace

#ifdef _WIN32
void setIcon(const fs::path& program, const fs::path& picture) {
    const Image image = readImage(picture);
    constexpr std::array<int, 6> sizes{256, 64, 48, 32, 24, 16};
    std::string list; // which pictures there are
    put(list, 0, 2);
    put(list, 1, 2);
    put(list, static_cast<std::uint32_t>(sizes.size()), 2);
    std::vector<std::string> files;
    fs::path passing = program;
    passing += ".icon.png";
    for (std::size_t i = 0; i < sizes.size(); ++i) {
        writeImage(square(image, sizes[i]), passing);
        files.push_back(bytesOf(passing));
        const auto side = static_cast<std::uint32_t>(sizes[i] % 256); // 0 means 256
        for (const auto& [value, bytes] : {std::pair{side, 1}, {side, 1}, {0u, 1}, {0u, 1}, {1u, 2}, {32u, 2}, {static_cast<std::uint32_t>(files.back().size()), 4}, {static_cast<std::uint32_t>(i + 1), 2}}) put(list, value, bytes);
    }
    std::error_code none;
    fs::remove(passing, none);
    // A program that was just made can still be in use for a moment, by a virus scanner for example.
    // 3 and 14 are how Windows numbers icons, and lists of icons.
    for (int tries = 0; tries < 20; ++tries) {
        const HANDLE change = BeginUpdateResourceW(program.c_str(), FALSE);
        if (change) {
            bool fine = true;
            for (std::size_t i = 0; i < files.size(); ++i) fine = fine && UpdateResourceW(change, MAKEINTRESOURCEW(3), MAKEINTRESOURCEW(i + 1), LANG_NEUTRAL, files[i].data(), static_cast<DWORD>(files[i].size()));
            fine = fine && UpdateResourceW(change, MAKEINTRESOURCEW(14), MAKEINTRESOURCEW(1), LANG_NEUTRAL, list.data(), static_cast<DWORD>(list.size()));
            if (EndUpdateResourceW(change, !fine) && fine) return;
        }
        Sleep(100);
    }
    throw ProjectError("The icon could not be put in " + toText(program));
}
#else
void setIcon(const fs::path&, const fs::path&) { throw ProjectError("The icon of a program for Windows can only be changed on Windows"); }
#endif

void zipFolder(const fs::path& folder, const fs::path& zip) {
    std::error_code none;
    if (fs::exists(zip, none)) throw ProjectError("There is already a file " + toText(zip));
    std::ofstream to(zip, std::ios::binary);
    std::string index;
    std::uint32_t count = 0;
    std::uint64_t at = 0;
    const auto write = [&](const std::string& bytes) {
        to.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        at += bytes.size();
    };
    for (const auto& entry : fs::recursive_directory_iterator(folder)) {
        if (!entry.is_regular_file()) continue;
        std::string name = toText(folder.filename() / entry.path().lexically_relative(folder));
        std::replace(name.begin(), name.end(), '\\', '/');
        const std::string bytes = bytesOf(entry.path());
        // The files are not made smaller. Pictures and programs hardly would be.
        std::string about;
        put(about, 20, 2);     // the version of zip that is needed
        put(about, 0x0800, 2); // names are in UTF-8
        put(about, 0, 2);      // not made smaller
        put(about, 0, 2);      // the time, and the first of January 1980
        put(about, 0x21, 2);
        put(about, checkOf(bytes), 4);
        put(about, static_cast<std::uint32_t>(bytes.size()), 4);
        put(about, static_cast<std::uint32_t>(bytes.size()), 4);
        put(about, static_cast<std::uint32_t>(name.size()), 2);
        put(about, 0, 2);
        if (at + bytes.size() > 0xF0000000u || count >= 65000) {
            to.close();
            fs::remove(zip, none);
            throw ProjectError("The game is too large for one zip file");
        }
        put(index, 0x02014B50, 4);
        put(index, 3 << 8 | 20, 2); // with the permissions of Linux, or a program would not start there
        index += about;
        put(index, 0, 2);
        put(index, 0, 2);
        put(index, 0, 2);
        put(index, (forLinux(entry.path()) ? 0100755u : 0100644u) << 16, 4);
        put(index, static_cast<std::uint32_t>(at), 4);
        index += name;
        std::string head;
        put(head, 0x04034B50, 4);
        write(head + about + name);
        write(bytes);
        ++count;
    }
    const auto begins = static_cast<std::uint32_t>(at);
    std::string end;
    put(end, 0x06054B50, 4);
    put(end, 0, 4);
    put(end, count, 2);
    put(end, count, 2);
    put(end, static_cast<std::uint32_t>(index.size()), 4);
    put(end, begins, 4);
    put(end, 0, 2);
    write(index + end);
    to.close();
    if (!to) throw ProjectError("Could not write " + toText(zip));
}

fs::path packGame(const fs::path& game, const fs::path& program, const fs::path& to, const PackOptions& options) {
    checkGame(game);
    const bool onLinux = forLinux(program);
    if (!options.icon.empty()) (void)readImage(options.icon); // before anything is made
    std::error_code none;
    fs::path zip = to;
    zip += ".zip";
    if (options.zip && fs::exists(zip, none)) throw ProjectError("There is already a file " + toText(zip) + ". Choose another folder, or move that file");
    if (fs::exists(to, none) && (!fs::is_directory(to, none) || !fs::is_empty(to, none))) throw ProjectError("There is already something in " + toText(to) + ". Choose a new folder");
    // Otherwise it would copy itself again and again.
    const fs::path inside = fs::weakly_canonical(to).lexically_relative(fs::weakly_canonical(game));
    if (!inside.empty() && *inside.begin() != "..") throw ProjectError("Choose a folder outside of the game itself");
    try {
        fs::create_directories(to / "game");
        for (const auto& entry : fs::directory_iterator(game)) {
            const std::string name = toText(entry.path().filename());
            if (name == "saves" || name.starts_with(".")) continue;
            fs::copy(entry.path(), to / "game" / entry.path().filename(), fs::copy_options::recursive);
        }
        const fs::path made = to / toPath(fileName(readGameInfo(game).title) + (onLinux ? "" : ".exe"));
        fs::copy_file(program, made);
        if (onLinux) fs::permissions(made, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec, fs::perm_options::add);
        else for (const auto& library : libraries()) fs::copy_file(library, to / library.filename());
        if (!options.console) {
            const std::string text = withoutConsole(bytesOf(to / "game" / "game.txt"));
            std::ofstream(to / "game" / "game.txt", std::ios::binary | std::ios::trunc) << text;
        }
        if (!options.icon.empty() && onLinux) writeImage(square(readImage(options.icon), 128), to / "icon.png");
        else if (!options.icon.empty()) setIcon(made, options.icon);
        if (options.zip) zipFolder(to, zip);
        return made;
    } catch (const fs::filesystem_error& error) {
        throw ProjectError(std::string("The game could not be copied: ") + error.what());
    }
}

fs::path packedGame(const fs::path& program) {
    const fs::path game = program.parent_path() / "game";
    std::error_code none;
    return fs::is_regular_file(game / "game.txt", none) ? game : fs::path();
}

} // namespace accursed

// Made by AI
#include "accursed/modding/native.hpp"

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

#include <array>
#include <bit>
#include <cstdint>
#include <fstream>
#include <iterator>

namespace accursed {

namespace {

// The SHA-256 of some bytes, as it is described in FIPS 180-4.
std::string printOf(std::string bytes) {
    constexpr std::array<std::uint32_t, 64> steps{
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    std::array<std::uint32_t, 8> sum{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    const std::uint64_t bits = static_cast<std::uint64_t>(bytes.size()) * 8;
    bytes += '\x80';
    while (bytes.size() % 64 != 56) bytes += '\0';
    for (int i = 7; i >= 0; --i) bytes += static_cast<char>(bits >> (8 * i) & 0xFF);
    for (std::size_t at = 0; at < bytes.size(); at += 64) {
        std::array<std::uint32_t, 64> w{};
        for (std::size_t i = 0; i < 64; ++i) w[i / 4] = w[i / 4] << 8 | static_cast<unsigned char>(bytes[at + i]);
        for (std::size_t i = 16; i < 64; ++i) {
            w[i] = w[i - 16] + (std::rotr(w[i - 15], 7) ^ std::rotr(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7] + (std::rotr(w[i - 2], 17) ^ std::rotr(w[i - 2], 19) ^ w[i - 2] >> 10);
        }
        auto [a, b, c, d, e, f, g, h] = sum;
        for (std::size_t i = 0; i < 64; ++i) {
            const std::uint32_t one = h + (std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25)) + ((e & f) ^ (~e & g)) + steps[i] + w[i];
            const std::uint32_t two = (std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            h = g;
            g = f;
            f = e;
            e = d + one;
            d = c;
            c = b;
            b = a;
            a = one + two;
        }
        const std::array<std::uint32_t, 8> more{a, b, c, d, e, f, g, h};
        for (std::size_t i = 0; i < 8; ++i) sum[i] += more[i];
    }
    std::string text;
    for (const std::uint32_t part : sum) {
        for (int i = 7; i >= 0; --i) text += "0123456789abcdef"[part >> (4 * i) & 15];
    }
    return text;
}

std::string bytesOf(const std::filesystem::path& file) {
    std::ifstream from(file, std::ios::binary);
    if (!from) throw KernelError("This file cannot be opened: " + file.filename().string());
    return {std::istreambuf_iterator<char>(from), {}};
}

using Build = const char* (*)();
using Modules = void (*)(Kernel&);
struct Found {
    Build build = nullptr;
    Modules modules = nullptr;
};

// It stays loaded until the program ends, because its modules live as long as the kernel.
#ifdef _WIN32
// Nobody can change the file while this is open.
class HeldFile {
public:
    explicit HeldFile(const std::filesystem::path& file)
        : handle_(CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)) {
        if (handle_ == INVALID_HANDLE_VALUE) throw KernelError("This file cannot be opened: " + file.filename().string());
    }
    ~HeldFile() { CloseHandle(handle_); }
    HeldFile(const HeldFile&) = delete;
    HeldFile& operator=(const HeldFile&) = delete;

private:
    HANDLE handle_;
};

Found load(const std::filesystem::path& file, const std::string& wanted) {
    const std::string name = file.filename().string();
    const HeldFile held(file);
    if (printOf(bytesOf(file)) != wanted) throw KernelError(name + " is not the file that was allowed");
    // Other libraries only come from next to it and from Windows itself.
    const HMODULE library = LoadLibraryExW(std::filesystem::absolute(file).c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) throw KernelError(name + " cannot be loaded by Windows");
    return {reinterpret_cast<Build>(reinterpret_cast<void*>(GetProcAddress(library, "accursedBuild"))), reinterpret_cast<Modules>(reinterpret_cast<void*>(GetProcAddress(library, "accursedModules")))};
}
#else
// Files can always be changed on Linux. So the bytes that were checked are copied to memory, and loaded from there.
Found load(const std::filesystem::path& file, const std::string& wanted) {
    const std::string name = file.filename().string(), bytes = bytesOf(file);
    if (printOf(bytes) != wanted) throw KernelError(name + " is not the file that was allowed");
    const int copy = memfd_create("mod", MFD_CLOEXEC);
    std::size_t done = 0;
    while (copy >= 0 && done < bytes.size()) {
        const ssize_t count = ::write(copy, bytes.data() + done, bytes.size() - done);
        if (count <= 0) break;
        done += static_cast<std::size_t>(count);
    }
    void* library = copy >= 0 && done == bytes.size() ? dlopen(("/proc/self/fd/" + std::to_string(copy)).c_str(), RTLD_NOW | RTLD_LOCAL) : nullptr;
    // The number of the copy stays in use, because Linux would take another mod with the same number for this one.
    if (!library) {
        if (copy >= 0) ::close(copy);
        throw KernelError(name + " cannot be loaded by Linux");
    }
    return {reinterpret_cast<Build>(dlsym(library, "accursedBuild")), reinterpret_cast<Modules>(dlsym(library, "accursedModules"))};
}
#endif

} // namespace

std::string fingerprint(const std::filesystem::path& file) { return printOf(bytesOf(file)); }

void addNativeModules(Kernel& kernel, const std::filesystem::path& file, const std::string& wanted) {
    const std::string name = file.filename().string();
    const Found found = load(file, wanted);
    if (!found.build || !found.modules) throw KernelError(name + " has no modules for this engine");
    if (std::string(found.build()) != ACCURSED_BUILD) throw KernelError(name + " was built for '" + found.build() + "', but this engine is '" ACCURSED_BUILD "'");
    found.modules(kernel);
}

} // namespace accursed

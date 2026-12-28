// Made by AI
#include "accursed/modding/native.hpp"

#include <windows.h>

#include <bcrypt.h>

#include <array>
#include <cstdint>
#include <vector>

namespace accursed {

namespace {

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

    [[nodiscard]] std::string print() const {
        BCRYPT_HASH_HANDLE hash = nullptr;
        if (BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &hash, nullptr, 0, nullptr, 0, 0) != 0) throw KernelError("Windows could not check a file");
        std::vector<std::uint8_t> piece(65536);
        bool good = true;
        for (DWORD count = 1; good && count > 0;) {
            good = ReadFile(handle_, piece.data(), static_cast<DWORD>(piece.size()), &count, nullptr) != 0 && BCryptHashData(hash, piece.data(), count, 0) == 0;
        }
        std::array<std::uint8_t, 32> sum{};
        good = good && BCryptFinishHash(hash, sum.data(), static_cast<ULONG>(sum.size()), 0) == 0;
        BCryptDestroyHash(hash);
        if (!good) throw KernelError("Windows could not check a file");
        std::string text;
        for (const auto byte : sum) {
            for (const int half : {byte >> 4, byte & 15}) text += "0123456789abcdef"[half];
        }
        return text;
    }

private:
    HANDLE handle_;
};

} // namespace

std::string fingerprint(const std::filesystem::path& file) { return HeldFile(file).print(); }

void addNativeModules(Kernel& kernel, const std::filesystem::path& file, const std::string& wanted) {
    const std::string name = file.filename().string();
    const HeldFile held(file);
    if (held.print() != wanted) throw KernelError(name + " is not the file that was allowed");
    // Other libraries only come from next to it and from Windows itself.
    const HMODULE library = LoadLibraryExW(std::filesystem::absolute(file).c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) throw KernelError(name + " cannot be loaded by Windows");
    // It stays loaded until the program ends, because its modules live as long as the kernel.
    const auto build = reinterpret_cast<const char* (*)()>(reinterpret_cast<void*>(GetProcAddress(library, "accursedBuild")));
    const auto modules = reinterpret_cast<void (*)(Kernel&)>(reinterpret_cast<void*>(GetProcAddress(library, "accursedModules")));
    if (!build || !modules) throw KernelError(name + " has no modules for this engine");
    if (std::string(build()) != ACCURSED_BUILD) throw KernelError(name + " was built for '" + build() + "', but this engine is '" ACCURSED_BUILD "'");
    modules(kernel);
}

} // namespace accursed

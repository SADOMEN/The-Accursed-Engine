// Made by AI
// Picture files on Linux: PNG with libpng, JPEG with libjpeg-turbo, and simple BMP files.

#include <png.h>
#include <turbojpeg.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>

#include "accursed/rendering/image_file.hpp"

namespace accursed {

namespace {

constexpr int largest = 8192; // pixels each way

[[noreturn]] void fail(const char* doing, const std::filesystem::path& path) {
    throw RenderingError(std::string("Could not ") + doing + " the picture " + path.filename().string());
}

Image emptyPicture(long long width, long long height, const std::filesystem::path& path) {
    if (width < 1 || height < 1 || width > largest || height > largest) fail("use", path);
    return {static_cast<int>(width), static_cast<int>(height), std::vector<std::uint8_t>(static_cast<std::size_t>(width * height * 4))};
}

Image readPng(const std::string& bytes, const std::filesystem::path& path) {
    png_image about{};
    about.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&about, bytes.data(), bytes.size())) fail("read", path);
    about.format = PNG_FORMAT_RGBA;
    struct Done {
        png_image* one;
        ~Done() { png_image_free(one); }
    } const done{&about};
    Image image = emptyPicture(about.width, about.height, path);
    if (!png_image_finish_read(&about, nullptr, image.pixels.data(), 0, nullptr)) fail("read", path);
    return image;
}

Image readJpeg(const std::string& bytes, const std::filesystem::path& path) {
    const std::unique_ptr<void, int (*)(void*)> reader(tjInitDecompress(), tjDestroy);
    const auto* from = reinterpret_cast<const unsigned char*>(bytes.data());
    int width = 0, height = 0, kind = 0, colors = 0;
    if (!reader || tjDecompressHeader3(reader.get(), from, bytes.size(), &width, &height, &kind, &colors) != 0) fail("read", path);
    Image image = emptyPicture(width, height, path);
    if (tjDecompress2(reader.get(), from, bytes.size(), image.pixels.data(), width, 0, height, TJPF_RGBA, 0) != 0) fail("read", path);
    return image;
}

// Only the usual kind: 24 or 32 bits for each pixel, and not made smaller.
Image readBmp(const std::string& bytes, const std::filesystem::path& path) {
    const auto number = [&](std::size_t at, std::size_t count) {
        std::uint32_t value = 0;
        if (at + count > bytes.size()) fail("read", path);
        for (std::size_t i = 0; i < count; ++i) value |= static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[at + i])) << (8 * i);
        return value;
    };
    const auto width = static_cast<std::int32_t>(number(18, 4)), height = static_cast<std::int32_t>(number(22, 4));
    const std::uint32_t bits = number(28, 2), packed = number(30, 4);
    if ((bits != 24 && bits != 32) || (packed != 0 && packed != 3)) fail("read", path);
    Image image = emptyPicture(width, height < 0 ? -static_cast<long long>(height) : height, path);
    const std::size_t start = number(10, 4), size = bits / 8, row = (static_cast<std::size_t>(width) * size + 3) / 4 * 4;
    if (start + row * static_cast<std::size_t>(image.height) > bytes.size()) fail("read", path);
    for (std::size_t y = 0; y < static_cast<std::size_t>(image.height); ++y) {
        const std::size_t line = height < 0 ? y : static_cast<std::size_t>(image.height) - 1 - y; // usually from the bottom
        for (std::size_t x = 0; x < static_cast<std::size_t>(width); ++x) {
            const char* from = &bytes[start + line * row + x * size];
            std::uint8_t* to = &image.pixels[(y * static_cast<std::size_t>(width) + x) * 4];
            for (std::size_t c = 0; c < 3; ++c) to[c] = static_cast<std::uint8_t>(from[2 - c]);
            to[3] = 255;
        }
    }
    return image;
}

} // namespace

Image readImage(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(in), {}};
    if (!in.good() && !in.eof()) fail("open", path);
    if (bytes.starts_with("\x89PNG")) return readPng(bytes, path);
    if (bytes.starts_with("\xFF\xD8")) return readJpeg(bytes, path);
    if (bytes.starts_with("BM")) return readBmp(bytes, path);
    fail("read", path);
}

void writeImage(const Image& image, const std::filesystem::path& path) {
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
    auto unfinished = path;
    unfinished += ".saving";
    png_image about{};
    about.version = PNG_IMAGE_VERSION;
    about.width = static_cast<png_uint_32>(image.width);
    about.height = static_cast<png_uint_32>(image.height);
    about.format = PNG_FORMAT_RGBA;
    if (!png_image_write_to_file(&about, unfinished.c_str(), 0, image.pixels.data(), 0, nullptr)) fail("save", path);
    std::filesystem::rename(unfinished, path);
}

} // namespace accursed

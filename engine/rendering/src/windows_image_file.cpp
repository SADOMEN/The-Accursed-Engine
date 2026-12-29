// Made by AI
// Picture files, using the reader and writer that come with Windows.

#include "accursed/rendering/image_file.hpp"

#include <windows.h>

#include <objbase.h>
#include <wincodec.h>
#include <wrl/client.h>

namespace accursed {

namespace {

using Microsoft::WRL::ComPtr;

constexpr UINT largest = 8192; // pixels each way

void check(HRESULT result, const char* doing, const std::filesystem::path& path) {
    if (SUCCEEDED(result)) return;
    const auto name = path.filename().u8string();
    throw RenderingError(std::string("Could not ") + doing + " the picture " + std::string(name.begin(), name.end()));
}

// Windows needs to be told before and after using these.
struct Session {
    const HRESULT began = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Session() = default;
    ~Session() {
        if (SUCCEEDED(began)) CoUninitialize();
    }
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
};

ComPtr<IWICImagingFactory> factory(const std::filesystem::path& path) {
    ComPtr<IWICImagingFactory> made;
    check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&made)), "open", path);
    return made;
}

} // namespace

Image readImage(const std::filesystem::path& path) {
    const Session session;
    const auto tools = factory(path);
    ComPtr<IWICBitmapDecoder> reader;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapSource> pixels;
    check(tools->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &reader), "open", path);
    check(reader->GetFrame(0, &frame), "read", path);
    check(WICConvertBitmapSource(GUID_WICPixelFormat32bppRGBA, frame.Get(), &pixels), "read", path);
    UINT width = 0, height = 0;
    check(pixels->GetSize(&width, &height), "read", path);
    check(width > largest || height > largest ? E_FAIL : S_OK, "use", path);
    Image image{static_cast<int>(width), static_cast<int>(height), std::vector<std::uint8_t>(std::size_t{width} * height * 4)};
    check(pixels->CopyPixels(nullptr, width * 4, static_cast<UINT>(image.pixels.size()), image.pixels.data()), "read", path);
    return image;
}

void writeImage(const Image& image, const std::filesystem::path& path) {
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
    auto unfinished = path;
    unfinished += ".saving";
    {
        const Session session;
        const auto tools = factory(path);
        const UINT width = static_cast<UINT>(image.width), height = static_cast<UINT>(image.height);
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapEncoder> writer;
        ComPtr<IWICBitmapFrameEncode> frame;
        ComPtr<IWICBitmap> pixels;
        std::vector<std::uint8_t> copy = image.pixels; // Windows does not promise to leave it alone
        check(tools->CreateStream(&stream), "save", path);
        check(stream->InitializeFromFilename(unfinished.c_str(), GENERIC_WRITE), "save", path);
        check(tools->CreateEncoder(GUID_ContainerFormatPng, nullptr, &writer), "save", path);
        check(writer->Initialize(stream.Get(), WICBitmapEncoderNoCache), "save", path);
        check(writer->CreateNewFrame(&frame, nullptr), "save", path);
        check(frame->Initialize(nullptr), "save", path);
        check(frame->SetSize(width, height), "save", path);
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        check(frame->SetPixelFormat(&format), "save", path);
        check(tools->CreateBitmapFromMemory(width, height, GUID_WICPixelFormat32bppRGBA, width * 4, static_cast<UINT>(copy.size()),
                                            copy.data(), &pixels), "save", path);
        check(frame->WriteSource(pixels.Get(), nullptr), "save", path);
        check(frame->Commit(), "save", path);
        check(writer->Commit(), "save", path);
    }
    std::filesystem::rename(unfinished, path);
}

} // namespace accursed

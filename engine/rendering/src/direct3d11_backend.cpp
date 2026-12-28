// Draws boxes and other shapes with Direct3D 11, which is part of Windows.

#include <windows.h>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cstdio>
#include <array>
#include <cstddef>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "accursed/rendering/backend.hpp"

namespace accursed {

namespace {

using Microsoft::WRL::ComPtr;

// Makes the 36 corners of a box by itself, so no model needs loading.
constexpr char shader[] = R"(
cbuffer BoxData : register(b0) {
    row_major float4x4 toScreen;
    row_major float4x4 turn;
    float4 color;
    float4 light; // xyz points towards the light, w is 0 for no light
    float4 skinned; // x is 1 when there is a skin
};
Texture2D skin : register(t0);
SamplerState reading : register(s0);

struct Corner {
    float4 position : SV_Position;
    float3 normal : NORMAL;
    float3 tint : COLOR;
    float2 inSkin : TEXCOORD; // less than 0 is no skin here
};

static const float3 sides[6] = {
    float3(1, 0, 0), float3(-1, 0, 0), float3(0, 1, 0), float3(0, -1, 0), float3(0, 0, 1), float3(0, 0, -1)
};
static const float2 corners[6] = {
    float2(-1, -1), float2(1, -1), float2(-1, 1), float2(-1, 1), float2(1, -1), float2(1, 1)
};

Corner vertexMain(uint id : SV_VertexID) {
    float3 side = sides[id / 6];
    float2 corner = corners[id % 6];
    float3 position = 0.5 * (side + corner.x * side.yzx + corner.y * side.zxy);
    Corner result;
    result.position = mul(toScreen, float4(position, 1));
    result.normal = mul((float3x3)turn, side);
    result.tint = 1;
    result.inSkin = -1;
    return result;
}

// The same, for a shape that was loaded.
Corner meshMain(float3 position : POSITION, float3 normal : NORMAL, float3 tint : COLOR, float2 inSkin : TEXCOORD) {
    Corner result;
    result.position = mul(toScreen, float4(position, 1));
    result.normal = mul((float3x3)turn, normal);
    result.tint = tint;
    result.inSkin = inSkin;
    return result;
}

float4 pixelMain(Corner corner) : SV_Target {
    float size = length(corner.normal); // zero for something that wants no light
    float brightness = size > 0 ? 0.4 + 0.6 * saturate(dot(corner.normal / size, light.xyz)) : 1;
    float4 painted = skin.Sample(reading, corner.inSkin);
    float amount = skinned.x > 0 && corner.inSkin.x >= 0 ? painted.a : 0;
    return float4(lerp(color.rgb * corner.tint, painted.rgb, amount) * lerp(1, brightness, light.w), 1);
}
)";

struct BoxData {
    Matrix toScreen;
    Matrix turn;
    float color[4];
    float light[4];
    float skinned[4];
};

void check(HRESULT result, const char* doing) {
    if (SUCCEEDED(result)) return;
    char code[16];
    std::snprintf(code, sizeof(code), "0x%08lX", static_cast<unsigned long>(result));
    throw RenderingError(std::string("Direct3D failed while ") + doing + " (" + code + ")");
}

ComPtr<ID3DBlob> compile(const char* entry, const char* target) {
    ComPtr<ID3DBlob> code, problems;
    const HRESULT result = D3DCompile(shader, sizeof(shader) - 1, "box", nullptr, nullptr, entry, target,
                                      D3DCOMPILE_ENABLE_STRICTNESS, 0, &code, &problems);
    if (FAILED(result) && problems) {
        throw RenderingError("The box shader has a mistake: " +
                             std::string(static_cast<const char*>(problems->GetBufferPointer())));
    }
    check(result, "compiling the box shader");
    return code;
}

class Direct3D11Backend final : public GraphicsBackend {
public:
    void start(void* nativeWindow) override {
        DXGI_SWAP_CHAIN_DESC chain{};
        chain.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        chain.SampleDesc.Count = 1;
        chain.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        chain.BufferCount = 2;
        chain.OutputWindow = static_cast<HWND>(nativeWindow);
        chain.Windowed = TRUE;
        chain.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;

        // The graphics card first, then Windows' own slower drawing if there is no usable card.
        HRESULT result = E_FAIL;
        for (const auto driver : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
            const D3D_FEATURE_LEVEL wanted = D3D_FEATURE_LEVEL_11_0;
            result = D3D11CreateDeviceAndSwapChain(nullptr, driver, nullptr, 0, &wanted, 1, D3D11_SDK_VERSION, &chain,
                                                   &swapChain_, &device_, nullptr, &context_);
            if (SUCCEEDED(result)) break;
        }
        check(result, "starting");

        const auto vertexCode = compile("vertexMain", "vs_5_0");
        const auto pixelCode = compile("pixelMain", "ps_5_0");
        check(device_->CreateVertexShader(vertexCode->GetBufferPointer(), vertexCode->GetBufferSize(), nullptr,
                                          &vertexShader_), "loading the vertex shader");
        check(device_->CreatePixelShader(pixelCode->GetBufferPointer(), pixelCode->GetBufferSize(), nullptr,
                                         &pixelShader_), "loading the pixel shader");

        const auto meshCode = compile("meshMain", "vs_5_0");
        check(device_->CreateVertexShader(meshCode->GetBufferPointer(), meshCode->GetBufferSize(), nullptr, &meshShader_),
              "loading the shape shader");
        const D3D11_INPUT_ELEMENT_DESC inputs[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"COLOR", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 36, D3D11_INPUT_PER_VERTEX_DATA, 0}};
        check(device_->CreateInputLayout(inputs, 4, meshCode->GetBufferPointer(), meshCode->GetBufferSize(), &meshLayout_),
              "describing shapes");

        const CD3D11_BUFFER_DESC data(sizeof(BoxData), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC,
                                      D3D11_CPU_ACCESS_WRITE);
        check(device_->CreateBuffer(&data, nullptr, &boxData_), "making the box buffer");

        CD3D11_SAMPLER_DESC reading{CD3D11_DEFAULT{}};
        reading.Filter = D3D11_FILTER_MIN_MAG_POINT_MIP_LINEAR; // sharp squares up close
        check(device_->CreateSamplerState(&reading, &sharp_), "setting up skins");
        reading.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        check(device_->CreateSamplerState(&reading, &smooth_), "setting up skins");

        CD3D11_RASTERIZER_DESC sides{CD3D11_DEFAULT{}};
        sides.CullMode = D3D11_CULL_NONE; // cameras may mirror the world, which would hide the wrong sides
        check(device_->CreateRasterizerState(&sides, &rasterizer_), "setting up drawing");

        CD3D11_DEPTH_STENCIL_DESC depth{CD3D11_DEFAULT{}};
        check(device_->CreateDepthStencilState(&depth, &nearerWins_), "setting up depth");
        depth.DepthEnable = FALSE;
        check(device_->CreateDepthStencilState(&depth, &laterWins_), "setting up layers");
    }

    Image draw(const Frame& frame, bool capture) override {
        resize(frame.width, frame.height);

        const float background[4] = {frame.background.red, frame.background.green, frame.background.blue, 1};
        context_->ClearRenderTargetView(target_.Get(), background);
        context_->ClearDepthStencilView(depth_.Get(), D3D11_CLEAR_DEPTH, 1, 0);
        // Showing a picture detaches the target, so it is attached again every time.
        context_->OMSetRenderTargets(1, target_.GetAddressOf(), depth_.Get());
        context_->OMSetDepthStencilState(frame.flat ? laterWins_.Get() : nearerWins_.Get(), 0);
        const CD3D11_VIEWPORT area(0.0f, 0.0f, static_cast<float>(frame.width), static_cast<float>(frame.height));
        context_->RSSetViewports(1, &area);
        context_->RSSetState(rasterizer_.Get());
        context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context_->PSSetShader(pixelShader_.Get(), nullptr, 0);
        context_->VSSetConstantBuffers(0, 1, boxData_.GetAddressOf());
        context_->PSSetConstantBuffers(0, 1, boxData_.GetAddressOf());

        std::erase_if(loaded_, [](const auto& entry) { return entry.second.mesh.expired(); });
        std::erase_if(skins_, [](const auto& entry) { return entry.second.image.expired(); });
        const Image* skinNow = nullptr;
        bool onTop = false, first = true, wasMesh = false;
        for (const auto& box : frame.boxes) {
            if (box.onTop && !onTop) {
                context_->OMSetDepthStencilState(laterWins_.Get(), 0);
                onTop = true;
            }
            const Loaded* shape = box.mesh ? &load(box.mesh) : nullptr;
            if (first || wasMesh != (shape != nullptr)) {
                context_->IASetInputLayout(shape ? meshLayout_.Get() : nullptr);
                context_->VSSetShader(shape ? meshShader_.Get() : vertexShader_.Get(), nullptr, 0);
                wasMesh = shape != nullptr;
                first = false;
            }
            const BoxData data{box.toScreen, box.turn, {box.color.red, box.color.green, box.color.blue, 1},
                               {frame.towardsLight[0], frame.towardsLight[1], frame.towardsLight[2],
                                frame.flat ? 0.0f : 1.0f},
                               {box.skin ? 1.0f : 0.0f}};
            if (box.skin && box.skin.get() != skinNow) {
                skinNow = box.skin.get();
                context_->PSSetShaderResources(0, 1, loadSkin(box.skin).GetAddressOf());
                context_->PSSetSamplers(0, 1, (skinNow->smooth ? smooth_ : sharp_).GetAddressOf());
            }
            D3D11_MAPPED_SUBRESOURCE mapped{};
            check(context_->Map(boxData_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped), "sending a box");
            std::memcpy(mapped.pData, &data, sizeof(data));
            context_->Unmap(boxData_.Get(), 0);
            if (shape) {
                if (shape->corners == 0) continue;
                const UINT stride = sizeof(MeshCorner), offset = 0;
                context_->IASetVertexBuffers(0, 1, shape->buffer.GetAddressOf(), &stride, &offset);
            }
            context_->Draw(shape ? shape->corners : 36, 0);
        }

        Image image = capture ? read(frame.width, frame.height) : Image{};
        check(swapChain_->Present(1, 0), "showing the picture"); // waits for the screen, so games do not run too fast
        return image;
    }

private:
    using MeshCorner = std::array<float, 11>; // position, normal, color and place in the skin
    struct Loaded {
        std::weak_ptr<const Mesh> mesh;
        ComPtr<ID3D11Buffer> buffer;
        UINT corners = 0;
    };
    struct LoadedSkin {
        std::weak_ptr<const Image> image;
        ComPtr<ID3D11ShaderResourceView> view;
    };

    // Half as wide and high. Clear pixels do not darken the ones next to them.
    static Image smaller(const Image& image) {
        Image half{image.width / 2, image.height / 2, {}};
        half.pixels.resize(static_cast<std::size_t>(half.width) * static_cast<std::size_t>(half.height) * 4);
        for (int y = 0; y < half.height; ++y) {
            for (int x = 0; x < half.width; ++x) {
                unsigned sum[3]{}, alpha = 0;
                for (int i = 0; i < 4; ++i) {
                    const auto* from = &image.pixels[(static_cast<std::size_t>(y * 2 + i / 2) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(x * 2 + i % 2)) * 4];
                    for (int c = 0; c < 3; ++c) sum[c] += from[c] * from[3];
                    alpha += from[3];
                }
                auto* to = &half.pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(half.width) + static_cast<std::size_t>(x)) * 4];
                for (int c = 0; c < 3; ++c) to[c] = static_cast<std::uint8_t>(alpha ? sum[c] / alpha : 0);
                to[3] = static_cast<std::uint8_t>(alpha / 4);
            }
        }
        return half;
    }

    const ComPtr<ID3D11ShaderResourceView>& loadSkin(const std::shared_ptr<const Image>& image) {
        const auto found = skins_.find(image.get());
        if (found != skins_.end()) return found->second.view;
        std::vector<Image> sizes; // each half as large as the one before
        for (int square = image->square; square >= 2 && square % 2 == 0; square /= 2) {
            sizes.push_back(smaller(sizes.empty() ? *image : sizes.back()));
        }
        std::vector<D3D11_SUBRESOURCE_DATA> contents{{image->pixels.data(), static_cast<UINT>(image->width) * 4, 0}};
        for (const auto& size : sizes) contents.push_back({size.pixels.data(), static_cast<UINT>(size.width) * 4, 0});
        const CD3D11_TEXTURE2D_DESC description(DXGI_FORMAT_R8G8B8A8_UNORM, static_cast<UINT>(image->width),
                                                static_cast<UINT>(image->height), 1, static_cast<UINT>(contents.size()),
                                                D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_IMMUTABLE);
        ComPtr<ID3D11Texture2D> texture;
        LoadedSkin made{image, nullptr};
        check(device_->CreateTexture2D(&description, contents.data(), &texture), "loading a skin");
        check(device_->CreateShaderResourceView(texture.Get(), nullptr, &made.view), "loading a skin");
        return (skins_[image.get()] = std::move(made)).view;
    }

    // Sends a shape to the graphics card the first time it is drawn.
    const Loaded& load(const std::shared_ptr<const Mesh>& mesh) {
        const auto found = loaded_.find(mesh.get());
        if (found != loaded_.end()) return found->second;
        std::vector<MeshCorner> corners;
        for (std::size_t f = 0; f < mesh->faces.size(); ++f) {
            const auto& face = mesh->faces[f];
            const Color tint = mesh->faceColors.empty() ? Color{} : mesh->faceColors.at(f);
            const Vec3 normal = faceNormal(*mesh, face);
            const auto add = [&](std::size_t i) {
                const PicturePoint at = mesh->facePicture.empty() ? PicturePoint{} : mesh->facePicture.at(f).at(i);
                const Vec3& p = mesh->points.at(face[i]);
                corners.push_back({static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z),
                                   static_cast<float>(normal.x), static_cast<float>(normal.y), static_cast<float>(normal.z),
                                   tint.red, tint.green, tint.blue, at.x, at.y});
            };
            for (std::size_t i = 2; i < face.size(); ++i) {
                add(0);
                add(i - 1);
                add(i);
            }
        }
        Loaded made{mesh, nullptr, static_cast<UINT>(corners.size())};
        if (!corners.empty()) {
            const CD3D11_BUFFER_DESC description(static_cast<UINT>(corners.size() * sizeof(MeshCorner)),
                                                 D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_IMMUTABLE);
            const D3D11_SUBRESOURCE_DATA contents{corners.data(), 0, 0};
            check(device_->CreateBuffer(&description, &contents, &made.buffer), "loading a shape");
        }
        return loaded_[mesh.get()] = std::move(made);
    }

    void resize(int width, int height) {
        if (target_ && width == width_ && height == height_) return;
        context_->OMSetRenderTargets(0, nullptr, nullptr);
        target_.Reset();
        depth_.Reset();
        check(swapChain_->ResizeBuffers(0, static_cast<UINT>(width), static_cast<UINT>(height), DXGI_FORMAT_UNKNOWN, 0),
              "resizing");
        ComPtr<ID3D11Texture2D> picture, depth;
        check(swapChain_->GetBuffer(0, IID_PPV_ARGS(&picture)), "resizing");
        check(device_->CreateRenderTargetView(picture.Get(), nullptr, &target_), "resizing");
        const CD3D11_TEXTURE2D_DESC description(DXGI_FORMAT_D32_FLOAT, static_cast<UINT>(width),
                                                static_cast<UINT>(height), 1, 1, D3D11_BIND_DEPTH_STENCIL);
        check(device_->CreateTexture2D(&description, nullptr, &depth), "resizing");
        check(device_->CreateDepthStencilView(depth.Get(), nullptr, &depth_), "resizing");
        width_ = width;
        height_ = height;
    }

    Image read(int width, int height) {
        ComPtr<ID3D11Texture2D> picture, copy;
        check(swapChain_->GetBuffer(0, IID_PPV_ARGS(&picture)), "copying the picture");
        const CD3D11_TEXTURE2D_DESC description(DXGI_FORMAT_R8G8B8A8_UNORM, static_cast<UINT>(width),
                                                static_cast<UINT>(height), 1, 1, 0, D3D11_USAGE_STAGING,
                                                D3D11_CPU_ACCESS_READ);
        check(device_->CreateTexture2D(&description, nullptr, &copy), "copying the picture");
        context_->CopyResource(copy.Get(), picture.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check(context_->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped), "copying the picture");
        const std::size_t row = static_cast<std::size_t>(width) * 4;
        Image image{width, height, std::vector<std::uint8_t>(row * static_cast<std::size_t>(height))};
        for (std::size_t y = 0; y < static_cast<std::size_t>(height); ++y) {
            std::memcpy(image.pixels.data() + y * row,
                        static_cast<const std::uint8_t*>(mapped.pData) + y * mapped.RowPitch, row);
        }
        context_->Unmap(copy.Get(), 0);
        return image;
    }

    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> context_;
    ComPtr<IDXGISwapChain> swapChain_;
    ComPtr<ID3D11RenderTargetView> target_;
    ComPtr<ID3D11DepthStencilView> depth_;
    ComPtr<ID3D11VertexShader> vertexShader_, meshShader_;
    ComPtr<ID3D11InputLayout> meshLayout_;
    std::map<const Mesh*, Loaded> loaded_;
    std::map<const Image*, LoadedSkin> skins_;
    ComPtr<ID3D11SamplerState> sharp_, smooth_;
    ComPtr<ID3D11PixelShader> pixelShader_;
    ComPtr<ID3D11Buffer> boxData_;
    ComPtr<ID3D11RasterizerState> rasterizer_;
    ComPtr<ID3D11DepthStencilState> nearerWins_, laterWins_;
    int width_ = 0, height_ = 0;
};

} // namespace

std::unique_ptr<GraphicsBackend> makeDirect3D11Backend() { return std::make_unique<Direct3D11Backend>(); }

} // namespace accursed

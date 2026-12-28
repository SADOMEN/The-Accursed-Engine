// Draws boxes with Direct3D 11, which is part of Windows.

#include <windows.h>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cstdio>
#include <cstring>
#include <string>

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
};

struct Corner {
    float4 position : SV_Position;
    float3 normal : NORMAL;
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
    return result;
}

float4 pixelMain(Corner corner) : SV_Target {
    float brightness = 0.4 + 0.6 * saturate(dot(normalize(corner.normal), light.xyz));
    return float4(color.rgb * lerp(1, brightness, light.w), 1);
}
)";

struct BoxData {
    Matrix toScreen;
    Matrix turn;
    float color[4];
    float light[4];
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

        const CD3D11_BUFFER_DESC data(sizeof(BoxData), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC,
                                      D3D11_CPU_ACCESS_WRITE);
        check(device_->CreateBuffer(&data, nullptr, &boxData_), "making the box buffer");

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
        context_->VSSetShader(vertexShader_.Get(), nullptr, 0);
        context_->PSSetShader(pixelShader_.Get(), nullptr, 0);
        context_->VSSetConstantBuffers(0, 1, boxData_.GetAddressOf());
        context_->PSSetConstantBuffers(0, 1, boxData_.GetAddressOf());

        for (const auto& box : frame.boxes) {
            const BoxData data{box.toScreen, box.turn, {box.color.red, box.color.green, box.color.blue, 1},
                               {frame.towardsLight[0], frame.towardsLight[1], frame.towardsLight[2],
                                frame.flat ? 0.0f : 1.0f}};
            D3D11_MAPPED_SUBRESOURCE mapped{};
            check(context_->Map(boxData_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped), "sending a box");
            std::memcpy(mapped.pData, &data, sizeof(data));
            context_->Unmap(boxData_.Get(), 0);
            context_->Draw(36, 0);
        }

        Image image = capture ? read(frame.width, frame.height) : Image{};
        check(swapChain_->Present(1, 0), "showing the picture"); // waits for the screen, so games do not run too fast
        return image;
    }

private:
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
    ComPtr<ID3D11VertexShader> vertexShader_;
    ComPtr<ID3D11PixelShader> pixelShader_;
    ComPtr<ID3D11Buffer> boxData_;
    ComPtr<ID3D11RasterizerState> rasterizer_;
    ComPtr<ID3D11DepthStencilState> nearerWins_, laterWins_;
    int width_ = 0, height_ = 0;
};

} // namespace

std::unique_ptr<GraphicsBackend> makeDirect3D11Backend() { return std::make_unique<Direct3D11Backend>(); }

} // namespace accursed

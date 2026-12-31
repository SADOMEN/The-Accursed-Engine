// Made by AI
// Draws boxes and other shapes with Direct3D 11, which is part of Windows.

#include <windows.h>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdio>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "accursed/rendering/backend.hpp"
#include "draw_order.hpp"

namespace accursed {

namespace {

using Microsoft::WRL::ComPtr;

// Makes the 36 corners of a box by itself, so no model needs loading.
constexpr char shader[] = R"(
cbuffer BoxData : register(b0) {
    row_major float4x4 toScreen;
    row_major float4x4 turn;
    row_major float4x4 place; // measured from the camera's eye
    float4 color;
    uint4 use;          // x is 1 when there is a skin and 2 when it has holes, y is how many lights reach it, z is 1 when some of the skin glows plus 2 when it has materials plus 4 when it is smooth, w is 1 to be always bright
    uint4 which[16];    // those lights, by number
    float4 finish;      // mixed with everything. w is how shiny it is
};
struct Lamp {
    float3 place;
    float reach;
    float4 color;   // w is how close to it nothing blocks it
    float4 towards; // w is where its beam ends, or -2 for all around
};
cbuffer FrameData : register(b1) {
    float4 towardsLight; // where the daylight comes from. w is 1 for a flat picture
    float4 daylight;
    float4 forward;
    float4 shading; // the shade, whether there are shadows, and how many lamps cast them
    row_major float4x4 toDaylight;
    Lamp lamps[256];
};
Texture2D<float> daylightSees : register(t1); // how far the daylight gets
TextureCubeArray<float> lampSees : register(t2);
SamplerComparisonState nearer : register(s1);
Texture2D skin : register(t0);
Texture2D<float> glow : register(t3); // which pixels of the skin are always bright
Texture2D<float4> surfaces : register(t4); // shine, metal and height of each pixel of the skin
SamplerState reading : register(s0);

struct Corner {
    float4 position : SV_Position;
    float3 normal : NORMAL;
    float3 tint : COLOR;
    float2 inSkin : TEXCOORD0; // less than 0 is no skin here
    float3 place : TEXCOORD1;
    float open : TEXCOORD2; // how much daylight reaches it, or 2 for a face that is always bright
    float clear : TEXCOORD3; // how much one sees through it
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
    result.open = 1;
    result.clear = 0;
    result.place = mul(place, float4(position, 1)).xyz;
    return result;
}

// The same, for a shape that was loaded.
Corner meshMain(float3 position : POSITION, float3 normal : NORMAL, float3 tint : COLOR, float2 inSkin : TEXCOORD, float open : DAYLIGHT, float clear : CLEAR) {
    Corner result;
    result.position = mul(toScreen, float4(position, 1));
    result.normal = mul((float3x3)turn, normal);
    result.tint = tint;
    result.inSkin = inSkin;
    result.open = open;
    result.clear = clear;
    result.place = mul(place, float4(position, 1)).xyz;
    return result;
}

// From 0 in the shadow to 1 in the daylight.
float daylightReaches(float3 place, float3 normal) {
    // Starts a little off the surface, so that it does not cast a shadow on itself.
    float3 at = mul(toDaylight, float4(place + normal * 0.07, 1)).xyz;
    float edge = max(max(abs(at.x), abs(at.y)), abs(at.z * 2 - 1));
    if (edge >= 1) return 1;
    float2 pixel = float2(at.x, -at.y) * 0.5 + 0.5;
    float seen = 0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) seen += daylightSees.SampleCmpLevelZero(nearer, pixel, at.z - 0.0001, int2(x, y));
    }
    return lerp(seen / 9, 1, saturate(edge * 10 - 9)); // fades out where the shadows end
}

float lampReaches(uint which, Lamp lamp, float3 place, float3 normal) {
    float3 from = place - lamp.place;
    from += normal * (0.02 + 0.015 * length(from));
    float far = max(max(abs(from.x), abs(from.y)), abs(from.z));
    float clear = lamp.color.w;
    float deep = lamp.reach / (lamp.reach - clear) * (1 - clear / max(far, clear));
    return lampSees.SampleCmpLevelZero(nearer, float4(from, which), deep - 0.0002);
}

// How much light falls on a place, in each color.
float3 lightAt(float3 place, float3 normal, float open, float shine, inout float3 mirrored) {
    bool flat = towardsLight.w > 0;
    float direct = flat ? 1 : saturate(dot(normal, towardsLight.xyz));
    if (shading.y > 0 && direct > 0) direct *= daylightReaches(place, normal);
    float3 light = daylight.rgb * lerp(shading.x, 1, direct * open);
    // Shiny things show a small bright spot where a light would be in a mirror.
    bool shiny = shine > 0 && !flat;
    float3 toEye = normalize(-place);
    float sharp = lerp(8, 160, shine);
    if (shiny) mirrored += daylight.rgb * direct * open * pow(saturate(dot(normal, normalize(towardsLight.xyz + toEye))), sharp);
    for (uint i = 0; i < use.y; ++i) {
        Lamp lamp = lamps[which[i / 4][i % 4]];
        float3 away = lamp.place - place;
        if (flat) away -= forward.xyz * dot(away, forward.xyz);
        float far = length(away);
        float left = saturate(1 - (far * far) / (lamp.reach * lamp.reach));
        float3 way = away / max(far, 0.0001);
        float facing = flat ? 1 : saturate(dot(normal, way));
        float edge = lamp.towards.w;
        if (edge > -1.5) facing *= smoothstep(edge, lerp(edge, 1, 0.4), dot(-way, lamp.towards.xyz));
        if (which[i / 4][i % 4] < (uint)shading.z && left * facing > 0) facing *= lampReaches(which[i / 4][i % 4], lamp, place, normal);
        light += lamp.color.rgb * left * left * facing;
        if (shiny && facing > 0) mirrored += lamp.color.rgb * left * left * pow(saturate(dot(normal, normalize(way + toEye))), sharp);
    }
    return light;
}

float heightAt(float2 at) { return (surfaces.Sample(reading, at).b * 255 - 128) / 127; }

// Raised and sunken pixels of a skin catch the light at their edges.
float3 withHeight(float3 normal, float3 place, float2 at) {
    float2 size;
    surfaces.GetDimensions(size.x, size.y);
    float3 placeX = ddx(place), placeY = ddy(place);
    float2 pixelX = ddx(at * size), pixelY = ddy(at * size);
    float turned = pixelX.x * pixelY.y - pixelX.y * pixelY.x;
    if (abs(turned) < 1e-9) return normal;
    float3 across = normalize((placeX * pixelY.y - placeY * pixelX.y) / turned), down = normalize((placeY * pixelX.x - placeX * pixelY.x) / turned);
    float2 reach = ((use.z & 4) ? 1 : 0.15) / size;
    float overX = heightAt(at + float2(reach.x, 0)) - heightAt(at - float2(reach.x, 0));
    float overY = heightAt(at + float2(0, reach.y)) - heightAt(at - float2(0, reach.y));
    float near = saturate(2 - 2 * max(length(pixelX), length(pixelY))); // too small to see from far away
    return normalize(normal - (across * overX + down * overY) * near * 1.5);
}

float4 pixelMain(Corner corner, bool inFront : SV_IsFrontFace) : SV_Target {
    float size = length(corner.normal);
    // Flat pictures have no depth, so a side that faces away would cover the one in front of it. On a round
    // shape the light says nothing about that, but the order of the corners does. Some cameras mirror them.
    if (towardsLight.w > 0 && size > 0 && ((use.z & 8) ? inFront == determinant((float3x3)toScreen) > 0 : dot(corner.normal, forward.xyz) > -0.001 * size)) discard;
    bool bright = size == 0 || use.w > 0 || corner.open > 1.5;
    float3 mirrored = 0;
    float shine = finish.w, metal = 0;
    float3 normal = size > 0 ? corner.normal / size : 0;
    if ((use.z & 2) && corner.inSkin.x >= 0) {
        float4 surface = surfaces.Sample(reading, corner.inSkin);
        shine = max(shine, surface.r);
        metal = surface.g;
        if (!bright && towardsLight.w == 0) normal = withHeight(normal, corner.place, corner.inSkin);
    }
    float3 light = bright ? 1 : lightAt(corner.place, normal, corner.open, shine, mirrored);
    float4 painted = skin.Sample(reading, corner.inSkin);
    if (use.x > 1 && painted.a < 0.5) discard;
    float amount = use.x > 0 && corner.inSkin.x >= 0 ? painted.a : 0;
    float glowing = glow.Sample(reading, corner.inSkin);
    if ((use.z & 1) && corner.inSkin.x >= 0) light = max(light, glowing);
    float3 own = lerp(color.rgb * corner.tint, painted.rgb, amount) * finish.rgb;
    float solid = color.a * (1 - corner.clear);
    if (metal > 0 && !bright && towardsLight.w == 0) {
        // Metal shows the sky and the ground around it, in its own color.
        float up = reflect(normalize(corner.place), normal).y;
        float around = lerp(0.65, 1.7, smoothstep(-0.4, 0.8, up));
        return float4(own * light * lerp(1, lerp(0.7, around, shine), metal) + mirrored * shine * lerp(1, own * 2, metal), solid);
    }
    return float4(own * light + mirrored * shine, solid);
}
)";

// Draws what a light can see. Only how far away things are is kept.
constexpr char shadowShader[] = R"(
cbuffer ShadowData : register(b0) {
    row_major float4x4 toLight;
};
static const float3 sides[6] = {
    float3(1, 0, 0), float3(-1, 0, 0), float3(0, 1, 0), float3(0, -1, 0), float3(0, 0, 1), float3(0, 0, -1)
};
static const float2 corners[6] = {
    float2(-1, -1), float2(1, -1), float2(-1, 1), float2(-1, 1), float2(1, -1), float2(1, 1)
};
float4 vertexShadow(uint id : SV_VertexID) : SV_Position {
    float3 side = sides[id / 6];
    float2 corner = corners[id % 6];
    return mul(toLight, float4(0.5 * (side + corner.x * side.yzx + corner.y * side.zxy), 1));
}
float4 meshShadow(float3 position : POSITION, float3 normal : NORMAL, float3 tint : COLOR, float2 inSkin : TEXCOORD, float open : DAYLIGHT) : SV_Position {
    // Nothing is drawn for faces that are always bright, because all their corners go to one place.
    return open < 1.5 && dot(normal, normal) > 0 ? mul(toLight, float4(position, 1)) : float4(0, 0, -1, 1);
}
)";

// Draws a picture as it is, over everything else.
constexpr char pictureShader[] = R"(
cbuffer PictureData : register(b0) {
    float4 area; // left, top, right and bottom on the screen
};
Texture2D picture : register(t0);
SamplerState reading : register(s0);
struct Corner {
    float4 position : SV_Position;
    float2 inPicture : TEXCOORD;
};
static const float2 corners[6] = {float2(0, 0), float2(1, 0), float2(0, 1), float2(0, 1), float2(1, 0), float2(1, 1)};
Corner vertexPicture(uint id : SV_VertexID) {
    Corner result;
    result.inPicture = corners[id];
    result.position = float4(lerp(area.xy, area.zw, corners[id]), 0, 1);
    return result;
}
float4 pixelPicture(Corner corner) : SV_Target { return picture.Sample(reading, corner.inPicture); }

// Changes the finished picture.
cbuffer ScreenData : register(b1) {
    float4 look; // brightness, contrast, how colorful, and how dark the edges are
    float4 tint;
    float4 cover; // laid over it. w is how much
};
float4 pixelScreen(Corner corner) : SV_Target {
    float3 color = picture.Load(int3(corner.position.xy, 0)).rgb * tint.rgb * look.x;
    color = (color - 0.5) * look.y + 0.5;
    color = lerp(dot(color, float3(0.3, 0.59, 0.11)), color, look.z);
    float2 away = corner.inPicture * 2 - 1;
    color *= 1 - look.w * smoothstep(0.3, 1.8, dot(away, away));
    return float4(lerp(saturate(color), cover.rgb, cover.w), 1);
}
)";

Matrix multiply(const Matrix& a, const Matrix& b) {
    Matrix result{};
    for (std::size_t row = 0; row < 4; ++row) {
        for (std::size_t column = 0; column < 4; ++column) {
            for (std::size_t i = 0; i < 4; ++i) result[row * 4 + column] += a[row * 4 + i] * b[i * 4 + column];
        }
    }
    return result;
}

// What a lamp sees in one of six directions, in the order that Direct3D wants for a cube.
Matrix seenByLamp(const FrameLight& lamp, std::size_t direction) {
    using Three = std::array<float, 3>;
    constexpr std::array<Three, 6> forwards{{{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}};
    constexpr std::array<Three, 6> rights{{{0, 0, -1}, {0, 0, 1}, {1, 0, 0}, {1, 0, 0}, {1, 0, 0}, {-1, 0, 0}}};
    constexpr std::array<Three, 6> ups{{{0, 1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}, {0, 1, 0}, {0, 1, 0}}};
    const Three &f = forwards.at(direction), &r = rights.at(direction), &u = ups.at(direction), &p = lamp.place;
    const auto back = [&](const Three& way) { return -(way[0] * p[0] + way[1] * p[1] + way[2] * p[2]); };
    const float stretch = lamp.reach / (lamp.reach - lamp.clear);
    return {r[0], r[1], r[2], back(r), u[0], u[1], u[2], back(u), f[0] * stretch, f[1] * stretch, f[2] * stretch,
            back(f) * stretch - lamp.clear * stretch, f[0], f[1], f[2], back(f)};
}

struct ShadowData {
    Matrix toLight;
};

struct BoxData {
    Matrix toScreen;
    Matrix turn;
    Matrix place;
    float color[4];
    std::uint32_t use[4];
    std::uint32_t which[Frame::mostLightsOnBox];
    float finish[4];
};
struct ScreenData {
    float look[4], tint[4], cover[4];
};
struct FrameData {
    float towardsLight[4];
    float daylight[4];
    float forward[4];
    float shading[4];
    Matrix toDaylight;
    struct Lamp {
        float place[3], reach, color[4], towards[4];
    } lamps[Frame::mostLights];
};
static_assert(Frame::mostLightsOnBox == 16 * 4 && Frame::mostLights == 256, "The shader above counts on these numbers");

void check(HRESULT result, const char* doing) {
    if (SUCCEEDED(result)) return;
    char code[16];
    std::snprintf(code, sizeof(code), "0x%08lX", static_cast<unsigned long>(result));
    throw RenderingError(std::string("Direct3D failed while ") + doing + " (" + code + ")");
}

ComPtr<ID3DBlob> compile(const char* entry, const char* target, const std::string& source = shader) {
    ComPtr<ID3DBlob> code, problems;
    const HRESULT result = D3DCompile(source.data(), source.size(), "box", nullptr, nullptr, entry, target,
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
    // Direct3D puts off closing the window's picture until it is told to finish. Without this, the next
    // window can start while the last one is still being closed.
    ~Direct3D11Backend() override {
        target_.Reset();
        depth_.Reset();
        screenCopy_.Reset();
        screenSees_.Reset();
        swapChain_.Reset();
        if (!context_) return;
        context_->ClearState();
        context_->Flush();
    }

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
        // Alt and Enter would take the whole screen for itself. The window does full screen without that.
        ComPtr<IDXGIFactory> factory;
        if (SUCCEEDED(swapChain_->GetParent(IID_PPV_ARGS(&factory)))) factory->MakeWindowAssociation(chain.OutputWindow, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);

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
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 36, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"DAYLIGHT", 0, DXGI_FORMAT_R32_FLOAT, 0, 44, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"CLEAR", 0, DXGI_FORMAT_R32_FLOAT, 0, 48, D3D11_INPUT_PER_VERTEX_DATA, 0}};
        check(device_->CreateInputLayout(inputs, 6, meshCode->GetBufferPointer(), meshCode->GetBufferSize(), &meshLayout_),
              "describing shapes");

        const CD3D11_BUFFER_DESC data(sizeof(BoxData), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC,
                                      D3D11_CPU_ACCESS_WRITE);
        check(device_->CreateBuffer(&data, nullptr, &boxData_), "making the box buffer");
        const CD3D11_BUFFER_DESC frameData(sizeof(FrameData), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC,
                                           D3D11_CPU_ACCESS_WRITE);
        check(device_->CreateBuffer(&frameData, nullptr, &frameData_), "making the light buffer");

        CD3D11_SAMPLER_DESC reading{CD3D11_DEFAULT{}};
        reading.Filter = D3D11_FILTER_MIN_MAG_POINT_MIP_LINEAR; // sharp squares up close
        check(device_->CreateSamplerState(&reading, &sharp_), "setting up skins");
        reading.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        check(device_->CreateSamplerState(&reading, &smooth_), "setting up skins");

        CD3D11_BLEND_DESC mixing{CD3D11_DEFAULT{}};
        auto& mix = mixing.RenderTarget[0];
        mix.BlendEnable = TRUE;
        mix.SrcBlend = D3D11_BLEND_SRC_ALPHA;
        mix.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        mix.SrcBlendAlpha = D3D11_BLEND_ONE;
        mix.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        check(device_->CreateBlendState(&mixing, &mixed_), "setting up mixing");

        CD3D11_RASTERIZER_DESC sides{CD3D11_DEFAULT{}};
        sides.CullMode = D3D11_CULL_NONE; // cameras may mirror the world, which would hide the wrong sides
        check(device_->CreateRasterizerState(&sides, &rasterizer_), "setting up drawing");

        CD3D11_DEPTH_STENCIL_DESC depth{CD3D11_DEFAULT{}};
        check(device_->CreateDepthStencilState(&depth, &nearerWins_), "setting up depth");
        depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        check(device_->CreateDepthStencilState(&depth, &hidesNothing_), "setting up depth");
        depth.DepthEnable = FALSE;
        check(device_->CreateDepthStencilState(&depth, &laterWins_), "setting up layers");
    }

    Image draw(const Frame& frame, bool capture) override {
        resize(frame.width, frame.height);
        std::erase_if(loaded_, [](const auto& entry) { return entry.second.mesh.expired(); });
        if (frame.shadows) drawShadows(frame);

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
        ID3D11Buffer* const buffers[] = {boxData_.Get(), frameData_.Get()};
        context_->VSSetConstantBuffers(0, 2, buffers);
        context_->PSSetConstantBuffers(0, 2, buffers);
        sendLights(frame);
        if (frame.shadows) {
            ID3D11ShaderResourceView* const seen[] = {daylightSees_.Get(), lampSees_.Get()};
            context_->PSSetShaderResources(1, 2, seen);
            context_->PSSetSamplers(1, 1, nearer_.GetAddressOf());
        }

        std::erase_if(skins_, [](const auto& entry) { return entry.second.image.expired(); });
        const Image* skinNow = nullptr;
        bool onTop = false, first = true, wasMesh = false, mixes = false;
        for (const auto& box : frame.boxes) {
            if (box.hidden) continue;
            if (box.onTop && !onTop) {
                context_->OMSetDepthStencilState(laterWins_.Get(), 0);
                onTop = true;
            }
            if (mixes != box.seeThrough()) {
                mixes = !mixes;
                context_->OMSetBlendState(mixes ? mixed_.Get() : nullptr, nullptr, 0xFFFFFFFF);
                if (!frame.flat && !onTop) context_->OMSetDepthStencilState(mixes ? hidesNothing_.Get() : nearerWins_.Get(), 0);
            }
            Loaded* shape = box.mesh ? &load(box.mesh) : nullptr;
            if (first || wasMesh != (shape != nullptr)) {
                context_->IASetInputLayout(shape ? meshLayout_.Get() : nullptr);
                context_->VSSetShader(shape ? meshShader_.Get() : vertexShader_.Get(), nullptr, 0);
                wasMesh = shape != nullptr;
                first = false;
            }
            const std::size_t lights = std::min(box.lights.size(), Frame::mostLightsOnBox);
            BoxData data{box.toScreen, box.turn, box.place, {box.color.red, box.color.green, box.color.blue, 1 - box.clear},
                         {box.skin ? (box.cutout ? 2u : 1u) : 0u, static_cast<std::uint32_t>(lights), box.skin ? (box.skin->glow.empty() ? 0u : 1u) + (box.skin->surface.empty() ? 0u : 2u) + (box.skin->smooth ? 4u : 0u) + (shape && shape->round ? 8u : 0u) : shape && shape->round ? 8u : 0u, box.bright ? 1u : 0u}, {},
                         {box.tint.red, box.tint.green, box.tint.blue, box.shine}};
            std::copy_n(box.lights.begin(), lights, data.which);
            if (box.skin && box.skin.get() != skinNow) {
                skinNow = box.skin.get();
                const LoadedSkin& skin = loadSkin(box.skin);
                context_->PSSetShaderResources(0, 1, skin.view.GetAddressOf());
                if (skin.glow) context_->PSSetShaderResources(3, 1, skin.glow.GetAddressOf());
                if (skin.surface) context_->PSSetShaderResources(4, 1, skin.surface.GetAddressOf());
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
                if (shape->order && mixes) {
                    putInOrder(*shape, box.place);
                    context_->IASetIndexBuffer(shape->inOrder.Get(), DXGI_FORMAT_R32_UINT, 0);
                    context_->DrawIndexed(shape->corners, 0, 0);
                    continue;
                }
            }
            context_->Draw(shape ? shape->corners : 36, 0);
        }

        context_->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
        if (!frame.screen.plain()) changeScreen(frame);
        if (!frame.pictures.empty()) drawPictures(frame);

        Image image = capture ? read(frame.width, frame.height) : Image{};
        check(swapChain_->Present(1, 0), "showing the picture"); // waits for the screen, so games do not run too fast
        return image;
    }

private:
    using MeshCorner = std::array<float, 13>; // position, normal, color, place in the skin, daylight, and how clear it is
    struct Loaded {
        std::weak_ptr<const Mesh> mesh;
        ComPtr<ID3D11Buffer> buffer;
        UINT corners = 0;
        bool round = false; // has directions of its own at its corners
        std::optional<DrawOrder> order; // when one can see through it
        ComPtr<ID3D11Buffer> inOrder;
    };
    struct LoadedSkin {
        std::weak_ptr<const Image> image;
        ComPtr<ID3D11ShaderResourceView> view, glow, surface; // the last two are empty when the skin has none
    };

    // Made the first time there is a picture.
    void preparePictures() {
        if (pictureData_) return;
        const auto code = compile("vertexPicture", "vs_5_0", pictureShader), pixels = compile("pixelPicture", "ps_5_0", pictureShader);
        check(device_->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &pictureVertices_), "loading the picture shader");
        check(device_->CreatePixelShader(pixels->GetBufferPointer(), pixels->GetBufferSize(), nullptr, &picturePixels_), "loading the picture shader");
        const CD3D11_BUFFER_DESC data(4 * sizeof(float), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
        check(device_->CreateBuffer(&data, nullptr, &pictureData_), "making the picture buffer");
    }

    // Copies what is there so far, and draws it again the way the screen should look.
    void changeScreen(const Frame& frame) {
        preparePictures();
        if (!screenPixels_) {
            const auto pixels = compile("pixelScreen", "ps_5_0", pictureShader);
            check(device_->CreatePixelShader(pixels->GetBufferPointer(), pixels->GetBufferSize(), nullptr, &screenPixels_), "loading the screen shader");
            const CD3D11_BUFFER_DESC data(sizeof(ScreenData), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
            check(device_->CreateBuffer(&data, nullptr, &screenData_), "making the screen buffer");
        }
        ComPtr<ID3D11Texture2D> picture;
        check(swapChain_->GetBuffer(0, IID_PPV_ARGS(&picture)), "copying the screen");
        if (!screenCopy_) {
            const CD3D11_TEXTURE2D_DESC description(DXGI_FORMAT_R8G8B8A8_UNORM, static_cast<UINT>(frame.width), static_cast<UINT>(frame.height), 1, 1);
            check(device_->CreateTexture2D(&description, nullptr, &screenCopy_), "copying the screen");
            check(device_->CreateShaderResourceView(screenCopy_.Get(), nullptr, &screenSees_), "copying the screen");
        }
        context_->CopyResource(screenCopy_.Get(), picture.Get());

        const auto narrow = [](double number) { return static_cast<float>(number); };
        const ScreenLook& look = frame.screen;
        const ScreenData data{{narrow(look.brightness), narrow(look.contrast), narrow(look.colorful), narrow(look.darkEdges)},
                              {look.tint.red, look.tint.green, look.tint.blue, 1}, {look.cover.red, look.cover.green, look.cover.blue, narrow(look.covered)}};
        const std::array<float, 4> area{-1, 1, 1, -1};
        const auto send = [&](ID3D11Buffer* buffer, const void* from, std::size_t size) {
            D3D11_MAPPED_SUBRESOURCE mapped{};
            check(context_->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped), "changing the screen");
            std::memcpy(mapped.pData, from, size);
            context_->Unmap(buffer, 0);
        };
        send(screenData_.Get(), &data, sizeof(data));
        send(pictureData_.Get(), area.data(), sizeof(area));
        context_->OMSetDepthStencilState(laterWins_.Get(), 0);
        context_->IASetInputLayout(nullptr);
        context_->VSSetShader(pictureVertices_.Get(), nullptr, 0);
        context_->PSSetShader(screenPixels_.Get(), nullptr, 0);
        context_->VSSetConstantBuffers(0, 1, pictureData_.GetAddressOf());
        context_->PSSetConstantBuffers(1, 1, screenData_.GetAddressOf());
        context_->PSSetShaderResources(0, 1, screenSees_.GetAddressOf());
        context_->PSSetSamplers(0, 1, sharp_.GetAddressOf());
        context_->Draw(6, 0);
    }

    void drawPictures(const Frame& frame) {
        preparePictures();
        context_->OMSetDepthStencilState(laterWins_.Get(), 0);
        context_->OMSetBlendState(mixed_.Get(), nullptr, 0xFFFFFFFF);
        context_->IASetInputLayout(nullptr);
        context_->VSSetShader(pictureVertices_.Get(), nullptr, 0);
        context_->PSSetShader(picturePixels_.Get(), nullptr, 0);
        context_->VSSetConstantBuffers(0, 1, pictureData_.GetAddressOf());
        context_->PSSetSamplers(0, 1, sharp_.GetAddressOf());
        for (const auto& [image, left, top] : frame.pictures) {
            const auto across = [&](int x) { return 2.0f * static_cast<float>(x) / static_cast<float>(frame.width) - 1; };
            const auto down = [&](int y) { return 1 - 2.0f * static_cast<float>(y) / static_cast<float>(frame.height); };
            const std::array<float, 4> area{across(left), down(top), across(left + image->width), down(top + image->height)};
            D3D11_MAPPED_SUBRESOURCE mapped{};
            check(context_->Map(pictureData_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped), "sending a picture");
            std::memcpy(mapped.pData, area.data(), sizeof(area));
            context_->Unmap(pictureData_.Get(), 0);
            context_->PSSetShaderResources(0, 1, loadSkin(image).view.GetAddressOf());
            context_->Draw(6, 0);
        }
        context_->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    }

    static std::size_t lampsWithShadows(const Frame& frame) {
        return frame.shadows ? std::min(frame.lights.size(), Frame::lightsWithShadows) : 0;
    }

    // Made the first time something has a shadow.
    void prepareShadows() {
        if (daylightSees_) return;
        const auto code = compile("vertexShadow", "vs_5_0", shadowShader), meshCode = compile("meshShadow", "vs_5_0", shadowShader);
        check(device_->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shadowVertices_), "loading the shadow shader");
        check(device_->CreateVertexShader(meshCode->GetBufferPointer(), meshCode->GetBufferSize(), nullptr, &shadowMesh_), "loading the shadow shader");
        const CD3D11_BUFFER_DESC data(sizeof(ShadowData), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
        check(device_->CreateBuffer(&data, nullptr, &shadowData_), "making the shadow buffer");

        constexpr UINT both = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE, lamps = Frame::lightsWithShadows;
        ComPtr<ID3D11Texture2D> picture, cubes;
        const CD3D11_TEXTURE2D_DESC large(DXGI_FORMAT_R32_TYPELESS, Frame::daylightPixels, Frame::daylightPixels, 1, 1, both);
        check(device_->CreateTexture2D(&large, nullptr, &picture), "making shadows");
        const CD3D11_DEPTH_STENCIL_VIEW_DESC drawing(D3D11_DSV_DIMENSION_TEXTURE2D, DXGI_FORMAT_D32_FLOAT);
        check(device_->CreateDepthStencilView(picture.Get(), &drawing, &daylightDepth_), "making shadows");
        const CD3D11_TEXTURE2D_DESC manySides(DXGI_FORMAT_R32_TYPELESS, Frame::lightPixels, Frame::lightPixels, lamps * 6, 1, both,
                                          D3D11_USAGE_DEFAULT, 0, 1, 0, D3D11_RESOURCE_MISC_TEXTURECUBE);
        check(device_->CreateTexture2D(&manySides, nullptr, &cubes), "making shadows");
        for (UINT i = 0; i < lamps * 6; ++i) {
            const CD3D11_DEPTH_STENCIL_VIEW_DESC side(D3D11_DSV_DIMENSION_TEXTURE2DARRAY, DXGI_FORMAT_D32_FLOAT, 0, i, 1);
            check(device_->CreateDepthStencilView(cubes.Get(), &side, &lampDepth_[i]), "making shadows");
        }
        const CD3D11_SHADER_RESOURCE_VIEW_DESC lampView(D3D11_SRV_DIMENSION_TEXTURECUBEARRAY, DXGI_FORMAT_R32_FLOAT, 0, 1, 0, lamps);
        check(device_->CreateShaderResourceView(cubes.Get(), &lampView, &lampSees_), "making shadows");

        CD3D11_SAMPLER_DESC nearer{CD3D11_DEFAULT{}};
        nearer.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
        nearer.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
        check(device_->CreateSamplerState(&nearer, &nearer_), "setting up shadows");
        const CD3D11_SHADER_RESOURCE_VIEW_DESC view(D3D11_SRV_DIMENSION_TEXTURE2D, DXGI_FORMAT_R32_FLOAT, 0, 1);
        check(device_->CreateShaderResourceView(picture.Get(), &view, &daylightSees_), "making shadows");
    }

    // Draws the scene once for the daylight, and six times for each lamp that casts shadows.
    void drawShadows(const Frame& frame) {
        prepareShadows();
        ID3D11ShaderResourceView* const none[] = {nullptr, nullptr};
        context_->PSSetShaderResources(1, 2, none); // cannot be read and drawn at the same time
        context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context_->PSSetShader(nullptr, nullptr, 0);
        context_->RSSetState(rasterizer_.Get());
        context_->OMSetDepthStencilState(nearerWins_.Get(), 0);
        context_->VSSetConstantBuffers(0, 1, shadowData_.GetAddressOf());

        // What can cast a shadow, with its middle and how far it reaches from there.
        struct Caster {
            const Box* box;
            std::array<float, 3> middle;
            float reach;
        };
        std::vector<Caster> casters;
        for (const auto& box : frame.boxes) {
            const auto& m = box.place;
            if (box.onTop || box.bright || box.cutout || box.seeThrough()) continue;
            float size = 0;
            for (std::size_t i = 0; i < 12; ++i) size += i % 4 == 3 ? 0 : m[i] * m[i];
            casters.push_back({&box, {m[3], m[7], m[11]}, std::sqrt(size) / 2});
        }

        const auto draw = [&](ID3D11DepthStencilView* depth, int pixels, const Matrix& toLight, const auto& wanted) {
            context_->OMSetRenderTargets(0, nullptr, depth);
            context_->ClearDepthStencilView(depth, D3D11_CLEAR_DEPTH, 1, 0);
            const CD3D11_VIEWPORT area(0.0f, 0.0f, static_cast<float>(pixels), static_cast<float>(pixels));
            context_->RSSetViewports(1, &area);
            for (const auto& caster : casters) {
                if (wanted(caster)) drawShadow(*caster.box, toLight);
            }
        };

        const auto& d = frame.toDaylight;
        draw(daylightDepth_.Get(), Frame::daylightPixels, frame.toDaylight, [&](const Caster& c) {
            const auto place = [&](std::size_t row) { return d[row] * c.middle[0] + d[row + 1] * c.middle[1] + d[row + 2] * c.middle[2] + d[row + 3]; };
            const float reach = 1 + c.reach * std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            return std::abs(place(0)) < reach && std::abs(place(4)) < reach;
        });
        for (std::size_t i = 0; i < lampsWithShadows(frame); ++i) {
            const FrameLight& lamp = frame.lights[i];
            for (std::size_t side = 0; side < 6; ++side) {
                const Matrix toLight = seenByLamp(lamp, side);
                draw(lampDepth_[i * 6 + side].Get(), Frame::lightPixels, toLight, [&](const Caster& c) {
                    if (lamp.inside != 0 && c.box->owner == lamp.inside) return false;
                    const auto place = [&](std::size_t row) { return toLight[row] * c.middle[0] + toLight[row + 1] * c.middle[1] + toLight[row + 2] * c.middle[2] + toLight[row + 3]; };
                    const float ahead = place(12), spare = ahead + c.reach * 1.42f;
                    return ahead + c.reach > 0 && ahead - c.reach < lamp.reach && std::abs(place(0)) < spare && std::abs(place(4)) < spare;
                });
            }
        }
    }

    void drawShadow(const Box& box, const Matrix& toLight) {
        const Loaded* shape = box.mesh ? &load(box.mesh) : nullptr;
        if (shape && shape->corners == 0) return;
        const ShadowData data{multiply(toLight, box.place)};
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check(context_->Map(shadowData_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped), "sending a shadow");
        std::memcpy(mapped.pData, &data, sizeof(data));
        context_->Unmap(shadowData_.Get(), 0);
        context_->IASetInputLayout(shape ? meshLayout_.Get() : nullptr);
        context_->VSSetShader(shape ? shadowMesh_.Get() : shadowVertices_.Get(), nullptr, 0);
        if (shape) {
            const UINT stride = sizeof(MeshCorner), offset = 0;
            context_->IASetVertexBuffers(0, 1, shape->buffer.GetAddressOf(), &stride, &offset);
        }
        context_->Draw(shape ? shape->corners : 36, 0);
    }

    void sendLights(const Frame& frame) {
        FrameData data{{frame.towardsLight[0], frame.towardsLight[1], frame.towardsLight[2], frame.flat ? 1.0f : 0.0f},
                       {frame.daylight[0], frame.daylight[1], frame.daylight[2], 1},
                       {frame.forward[0], frame.forward[1], frame.forward[2], 0},
                       {frame.shade, frame.shadows ? 1.0f : 0.0f, static_cast<float>(lampsWithShadows(frame)), 0},
                       frame.toDaylight, {}};
        for (std::size_t i = 0; i < std::min(frame.lights.size(), Frame::mostLights); ++i) {
            const FrameLight& light = frame.lights[i];
            data.lamps[i] = {{light.place[0], light.place[1], light.place[2]}, light.reach, {light.color[0], light.color[1], light.color[2], light.clear},
                             {light.towards[0], light.towards[1], light.towards[2], light.edge}};
        }
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check(context_->Map(frameData_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped), "sending the lights");
        std::memcpy(mapped.pData, &data, sizeof(data));
        context_->Unmap(frameData_.Get(), 0);
    }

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

    const LoadedSkin& loadSkin(const std::shared_ptr<const Image>& image) {
        const auto found = skins_.find(image.get());
        if (found != skins_.end()) return found->second;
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
        LoadedSkin made{image, nullptr, nullptr, nullptr};
        check(device_->CreateTexture2D(&description, contents.data(), &texture), "loading a skin");
        check(device_->CreateShaderResourceView(texture.Get(), nullptr, &made.view), "loading a skin");
        if (!image->glow.empty()) {
            std::vector<std::uint8_t> bright;
            for (const Glow glow : image->glow) bright.push_back(glow == Glow::none ? 0 : 255);
            const CD3D11_TEXTURE2D_DESC one(DXGI_FORMAT_R8_UNORM, static_cast<UINT>(image->width), static_cast<UINT>(image->height), 1, 1,
                                            D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_IMMUTABLE);
            const D3D11_SUBRESOURCE_DATA glows{bright.data(), static_cast<UINT>(image->width), 0};
            ComPtr<ID3D11Texture2D> glowing;
            check(device_->CreateTexture2D(&one, &glows, &glowing), "loading a glowing skin");
            check(device_->CreateShaderResourceView(glowing.Get(), nullptr, &made.glow), "loading a glowing skin");
        }
        if (!image->surface.empty()) {
            std::vector<std::uint8_t> each;
            each.reserve(image->surface.size() * 4);
            for (const Surface& one : image->surface) each.insert(each.end(), {one.shine, one.metal, static_cast<std::uint8_t>(128 + one.raised), 255});
            const CD3D11_TEXTURE2D_DESC four(DXGI_FORMAT_R8G8B8A8_UNORM, static_cast<UINT>(image->width), static_cast<UINT>(image->height), 1, 1,
                                             D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_IMMUTABLE);
            const D3D11_SUBRESOURCE_DATA surfaces{each.data(), static_cast<UINT>(image->width) * 4, 0};
            ComPtr<ID3D11Texture2D> loaded;
            check(device_->CreateTexture2D(&four, &surfaces, &loaded), "loading the materials of a skin");
            check(device_->CreateShaderResourceView(loaded.Get(), nullptr, &made.surface), "loading the materials of a skin");
        }
        return skins_[image.get()] = std::move(made);
    }

    // Sends a shape to the graphics card the first time it is drawn.
    Loaded& load(const std::shared_ptr<const Mesh>& mesh) {
        const auto found = loaded_.find(mesh.get());
        if (found != loaded_.end()) return found->second;
        std::vector<MeshCorner> corners;
        for (std::size_t f = 0; f < mesh->faces.size(); ++f) {
            const auto& face = mesh->faces[f];
            const Color tint = mesh->faceColors.empty() ? Color{} : mesh->faceColors.at(f);
            const bool glows = !mesh->faceGlows.empty() && mesh->faceGlows.at(f);
            const Vec3 flat = faceNormal(*mesh, face);
            const bool round = f < mesh->cornerNormals.size() && !mesh->cornerNormals[f].empty();
            const auto add = [&](std::size_t i) {
                const PicturePoint at = mesh->facePicture.empty() ? PicturePoint{} : mesh->facePicture.at(f).at(i);
                const Vec3& p = mesh->points.at(face[i]);
                const Vec3& normal = round ? mesh->cornerNormals[f].at(i) : flat;
                corners.push_back({static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z),
                                   static_cast<float>(normal.x), static_cast<float>(normal.y), static_cast<float>(normal.z),
                                   tint.red, tint.green, tint.blue, at.x, at.y,
                                   glows ? 2.0f : mesh->pointDaylight.empty() ? 1.0f : mesh->pointDaylight.at(face[i]),
                                   mesh->faceClear.empty() ? 0.0f : mesh->faceClear.at(f)});
            };
            for (std::size_t i = 2; i < face.size(); ++i) {
                add(0);
                add(i - 1);
                add(i);
            }
        }
        Loaded made{mesh, nullptr, static_cast<UINT>(corners.size()), !mesh->cornerNormals.empty(), std::nullopt, nullptr};
        if (!corners.empty() && !mesh->faceClear.empty()) {
            made.order.emplace(*mesh);
            const CD3D11_BUFFER_DESC inOrder(static_cast<UINT>(corners.size() * sizeof(std::uint32_t)), D3D11_BIND_INDEX_BUFFER, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
            check(device_->CreateBuffer(&inOrder, nullptr, &made.inOrder), "loading a shape");
        }
        if (!corners.empty()) {
            const CD3D11_BUFFER_DESC description(static_cast<UINT>(corners.size() * sizeof(MeshCorner)),
                                                 D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_IMMUTABLE);
            const D3D11_SUBRESOURCE_DATA contents{corners.data(), 0, 0};
            check(device_->CreateBuffer(&description, &contents, &made.buffer), "loading a shape");
        }
        return loaded_[mesh.get()] = std::move(made);
    }

    void putInOrder(Loaded& shape, const Matrix& place) {
        if (!shape.order->look(place)) return;
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check(context_->Map(shape.inOrder.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped), "sending the order of a shape");
        std::memcpy(mapped.pData, shape.order->corners().data(), shape.order->corners().size() * sizeof(std::uint32_t));
        context_->Unmap(shape.inOrder.Get(), 0);
    }

    void resize(int width, int height) {
        if (target_ && width == width_ && height == height_) return;
        context_->OMSetRenderTargets(0, nullptr, nullptr);
        target_.Reset();
        depth_.Reset();
        screenCopy_.Reset();
        screenSees_.Reset();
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
    ComPtr<ID3D11VertexShader> vertexShader_, meshShader_, shadowVertices_, shadowMesh_;
    ComPtr<ID3D11VertexShader> pictureVertices_;
    ComPtr<ID3D11PixelShader> picturePixels_;
    ComPtr<ID3D11Buffer> pictureData_;
    ComPtr<ID3D11PixelShader> screenPixels_;
    ComPtr<ID3D11Buffer> screenData_;
    ComPtr<ID3D11Texture2D> screenCopy_;
    ComPtr<ID3D11ShaderResourceView> screenSees_;
    ComPtr<ID3D11BlendState> mixed_;
    ComPtr<ID3D11Buffer> shadowData_;
    ComPtr<ID3D11DepthStencilView> daylightDepth_;
    std::array<ComPtr<ID3D11DepthStencilView>, Frame::lightsWithShadows * 6> lampDepth_;
    ComPtr<ID3D11ShaderResourceView> daylightSees_, lampSees_;
    ComPtr<ID3D11SamplerState> nearer_;
    ComPtr<ID3D11InputLayout> meshLayout_;
    std::map<const Mesh*, Loaded> loaded_;
    std::map<const Image*, LoadedSkin> skins_;
    ComPtr<ID3D11SamplerState> sharp_, smooth_;
    ComPtr<ID3D11PixelShader> pixelShader_;
    ComPtr<ID3D11Buffer> boxData_, frameData_;
    ComPtr<ID3D11RasterizerState> rasterizer_;
    ComPtr<ID3D11DepthStencilState> hidesNothing_, nearerWins_, laterWins_;
    int width_ = 0, height_ = 0;
};

} // namespace

std::unique_ptr<GraphicsBackend> makeGraphics() { return std::make_unique<Direct3D11Backend>(); }

} // namespace accursed

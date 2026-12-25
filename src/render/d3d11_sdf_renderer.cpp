#include "guik/render/sdf_renderer.hpp"
#include "guik/render/offscreen_renderer.hpp"
#include "sdf_batch_encoder.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

#if defined(_WIN32)
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi.h>

namespace {
// Minimal portable COM smart pointer (compiles identically on MSVC, Clang/LLVM-MinGW, and GCC)
template <typename T>
class ComPtr {
public:
    ComPtr() = default;
    ~ComPtr() { Reset(); }
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;
    ComPtr(ComPtr&& o) noexcept : ptr_(o.ptr_) { o.ptr_ = nullptr; }
    ComPtr& operator=(ComPtr&& o) noexcept {
        if (this != std::addressof(o)) { Reset(); ptr_ = o.ptr_; o.ptr_ = nullptr; }
        return *this;
    }
    T* Get() const noexcept { return ptr_; }
    T* operator->() const noexcept { return ptr_; }
    explicit operator bool() const noexcept { return ptr_ != nullptr; }
    T** operator&() noexcept { Reset(); return &ptr_; }
    void Reset() noexcept { if (ptr_) { ptr_->Release(); ptr_ = nullptr; } }
    template <typename U>
    HRESULT As(ComPtr<U>& out) const noexcept {
        if (!ptr_) return E_POINTER;
        out.Reset();
        return ptr_->QueryInterface(__uuidof(U), reinterpret_cast<void**>(&out));
    }
private:
    T* ptr_{nullptr};
};
} // namespace
#endif

namespace gauderio::ui {

#if defined(_WIN32)

namespace {

// Unified HLSL 4.0 GPU Shader for Gauderio UI Kit:
// Renders analytical SDF RoundedBoxes, Shadows (erf), Arcs, HatchBoxes, ColorPicker planes,
// Procedural 6-pattern SplashWindow animated shapes, AND Grayscale AA GlyphAtlas / Image quads!
static constexpr const char* kGuikHlslSource = R"HLSL(
cbuffer FrameCB : register(b0) {
    float2 u_viewport;
    float2 u_pad;
};

struct VSIn {
    float2 pos      : POSITION;   // physical px
    float2 uv       : TEXCOORD0;
    float4 rect     : TEXCOORD1;  // x, y, w, h (physical px)
    float4 radii    : TEXCOORD2;  // tl, tr, br, bl
    float4 fill_col : COLOR0;     // sRGB/Linear RGBA
    float4 bdr_col  : COLOR1;
    float4 sec_col  : COLOR2;
    float4 params   : TEXCOORD3;  // x=kind, y=border_w, z=param_a, w=param_b
};

struct PSIn {
    float4 sv_pos   : SV_POSITION;
    float2 pos      : TEXCOORD0;
    float2 uv       : TEXCOORD1;
    float4 rect     : TEXCOORD2;
    float4 radii    : TEXCOORD3;
    float4 fill_col : COLOR0;
    float4 bdr_col  : COLOR1;
    float4 sec_col  : COLOR2;
    float4 params   : TEXCOORD4;
};

Texture2D    u_tex     : register(t0);
SamplerState u_sampler : register(s0);

PSIn VSMain(VSIn i) {
    PSIn o;
    float2 ndc = (i.pos / max(u_viewport, float2(1.0, 1.0))) * 2.0 - 1.0;
    o.sv_pos   = float4(ndc.x, -ndc.y, 0.0, 1.0);
    o.pos      = i.pos;
    o.uv       = i.uv;
    o.rect     = i.rect;
    o.radii    = i.radii;
    o.fill_col = i.fill_col;
    o.bdr_col  = i.bdr_col;
    o.sec_col  = i.sec_col;
    o.params   = i.params;
    return o;
}

float sdRoundedBox(float2 p, float2 b, float4 r) {
    float rx = (p.x > 0.0) ? ((p.y > 0.0) ? r.z : r.y) : ((p.y > 0.0) ? r.w : r.x);
    rx = clamp(rx, 0.0, min(b.x, b.y));
    float2 q = abs(p) - b + rx;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - rx;
}

float erfApprox(float x) {
    float s = sign(x);
    float a = abs(x);
    float t = 1.0 + (0.278393 + (0.230389 + 0.078108 * (a * a)) * a) * a;
    t *= t;
    return s - s / (t * t);
}

float3 hsvToSrgb(float3 c) {
    float4 K = float4(1.0, 2.0 / 3.0, 1.0 / 3.0, 3.0);
    float3 p = abs(frac(c.xxx + K.xyz) * 6.0 - K.www);
    return c.z * lerp(K.xxx, saturate(p - K.xxx), c.y);
}

float4 PSMain(PSIn i) : SV_TARGET {
    float kind = i.params.x;

    // Kind 5: Grayscale AA GlyphAtlas Text
    if (kind > 4.5 && kind < 5.5) {
        float cov = u_tex.SampleLevel(u_sampler, i.uv, 0.0).r;
        return float4(i.fill_col.rgb, i.fill_col.a * cov);
    }
    // Kind 6: RGBA Textured Quad (Image / SVG Icon) with optional analytical SDF rounded-corner clip!
    if (kind > 5.5 && kind < 6.5) {
        float4 tcol = u_tex.SampleLevel(u_sampler, i.uv, 0.0) * i.fill_col;
        if (max(max(i.radii.x, i.radii.y), max(i.radii.z, i.radii.w)) > 0.01) {
            float2 hsz = i.rect.zw * 0.5;
            float2 ctr = i.rect.xy + hsz;
            float dist = sdRoundedBox(i.pos - ctr, hsz, i.radii);
            tcol.a *= (1.0 - smoothstep(-0.65, 0.65, dist));
        }
        return tcol;
    }

    // Kind 8: Analytical Anti-Aliased SDF Line Segment (Capsule) — ZERO serrilhado at any angle!
    // i.rect.xy = A (px), i.rect.zw = B (px), i.params.y = half_width (px)
    if (kind > 7.5 && kind < 8.5) {
        float2 a = i.rect.xy;
        float2 b = i.rect.zw;
        float2 pa = i.pos - a;
        float2 ba = b - a;
        float h = saturate(dot(pa, ba) / max(dot(ba, ba), 1e-6));
        float dist = length(pa - ba * h) - i.params.y;
        float cov = 1.0 - smoothstep(-0.75, 0.75, dist);
        return float4(i.fill_col.rgb, i.fill_col.a * cov);
    }

    float2 half_sz = i.rect.zw * 0.5;
    float2 center  = i.rect.xy + half_sz;
    float2 p       = i.pos - center;
    float  bw      = i.params.y;
    float  d       = sdRoundedBox(p, half_sz, i.radii);

    // Kind 0 / 3: Analytical RoundedBox (+ optional SDF-clipped bottom/top accent bar or diagonal hatch)
    if (kind < 0.5 || (kind > 2.5 && kind < 3.5)) {
        float fill_a = 1.0 - smoothstep(-0.65, 0.65, d);
        float4 base_col = i.fill_col;
        if (kind > 2.5) {
            float stripe = fmod(floor(i.pos.x + i.pos.y), 6.0);
            if (stripe < 2.0) base_col = lerp(base_col, i.sec_col, 0.78);
        } else if (i.sec_col.a > 0.0) {
            if (i.params.z > 0.0) {
                float bar_top = (i.rect.y + i.rect.w) - i.params.z;
                float bar_mix = smoothstep(bar_top - 0.5, bar_top + 0.5, i.pos.y);
                base_col = lerp(base_col, i.sec_col, bar_mix);
            }
            if (i.params.w > 0.0) {
                float bar_bot = i.rect.y + i.params.w;
                float bar_mix = 1.0 - smoothstep(bar_bot - 0.5, bar_bot + 0.5, i.pos.y);
                base_col = lerp(base_col, i.sec_col, bar_mix);
            }
        }
        if (bw > 0.0 && i.bdr_col.a > 0.0) {
            float inner_a = 1.0 - smoothstep(-bw - 0.65, -bw + 0.65, d);
            float border_mix = 1.0 - inner_a;
            float3 rgb = (base_col.a > 0.001) ? lerp(base_col.rgb, i.bdr_col.rgb, border_mix) : i.bdr_col.rgb;
            float alpha = lerp(base_col.a, i.bdr_col.a, border_mix) * fill_a;
            return float4(rgb, alpha);
        }
        return float4(base_col.rgb, base_col.a * fill_a);
    }
    // Kind 1: Analytical Gaussian Shadow (erf)
    if (kind < 1.5) {
        float sigma = max(1.0, i.params.z);
        float a = 0.5 * (1.0 - erfApprox(d / (sigma * 1.41421356)));
        return float4(i.fill_col.rgb, i.fill_col.a * a);
    }
    // Kind 2: Analytical SDF Arc (Knob / ProgressIndicator) with smooth AA ends
    if (kind < 2.5) {
        float rad = min(half_sz.x, half_sz.y);
        float dist = abs(length(p) - rad) - bw * 0.5;
        float cov = 1.0 - smoothstep(-0.70, 0.70, dist);
        float ang = degrees(atan2(p.y, p.x));
        if (ang < 0.0) ang += 360.0;
        float start_a = fmod(fmod(i.params.z, 360.0) + 360.0, 360.0);
        float sweep = max(0.0, i.params.w);
        float rel = fmod(ang - start_a + 360.0, 360.0);
        float px_per_deg = max(0.01, rad * 0.01745329);
        float aa_deg = 0.85 / px_per_deg;
        float in_arc = (sweep >= 359.9) ? 1.0 :
                       (smoothstep(-aa_deg, aa_deg, rel) * (1.0 - smoothstep(sweep - aa_deg, sweep + aa_deg, rel)));
        return float4(i.fill_col.rgb, i.fill_col.a * cov * in_arc);
    }
    // Kind 4: ColorPicker SV / Hue / Alpha Plane (with smooth SDF rounded-corner mask!)
    if (kind < 4.5) {
        float mask_a = 1.0 - smoothstep(-0.65, 0.65, d);
        int mode = (int)(i.params.w + 0.5);
        if (mode == 0) return float4(hsvToSrgb(float3(i.params.z / 360.0, i.uv.x, 1.0 - i.uv.y)), mask_a);
        if (mode == 1) return float4(hsvToSrgb(float3(i.uv.x, 1.0, 1.0)), mask_a);
        float2 cell = floor(i.pos / 6.0);
        float3 bg = lerp(float3(0.18, 0.18, 0.20), float3(0.28, 0.28, 0.31), fmod(cell.x + cell.y, 2.0));
        return float4(lerp(bg, i.fill_col.rgb, i.uv.x), mask_a);
    }
    // Kind 7: Procedural SplashWindow Animated Backdrop (6 OKLCH hue patterns!)
    {
        float card_mask = 1.0 - smoothstep(-0.6, 0.6, d);
        float right_mask = smoothstep(0.42, 0.86, i.uv.x) * (1.0 - smoothstep(0.50, 0.68, i.uv.y)) * 0.62;
        float2 sp = float2((i.uv.x - 0.76) * 2.4, (i.uv.y - 0.36) * 2.0);
        float t = i.params.z * 0.45;
        int pat = (int)(i.params.w + 0.5);
        float3 c1 = i.fill_col.rgb;
        float3 c2 = i.bdr_col.rgb;
        float3 c3 = i.sec_col.rgb;
        float3 col = float3(0.0, 0.0, 0.0);
        float alpha = 0.0;

        if (pat <= 0) {
            float w1 = sin(sp.y * 2.4 + t) * 0.28 + cos(sp.y * 1.3 - t * 0.7) * 0.14;
            float w2 = cos(sp.y * 2.0 - t * 0.85) * 0.30 + sin(sp.y * 2.9 + t * 0.5) * 0.11;
            float d1 = abs(sp.x - w1);
            float d2 = abs(sp.x - w2 - 0.24);
            float f1 = exp(-d1 * 3.4);
            float f2 = exp(-d2 * 3.8);
            float cr = exp(-d1 * 22.0) * 0.72 + exp(-d2 * 20.0) * 0.50;
            col = c1 * f1 * 0.58 + c2 * f2 * 0.52 + lerp(c3, float3(1.0, 1.0, 1.0), 0.35) * cr;
            alpha = saturate((f1 * 0.44 + f2 * 0.40 + cr * 0.48) * right_mask);
        } else if (pat == 1) {
            float a1 = sin(sp.x * 2.8 + sp.y * 1.4 + t) * 0.25;
            float a2 = cos(sp.x * 2.1 - sp.y * 1.9 - t * 0.8) * 0.25;
            float d1 = abs(sp.x + a1);
            float d2 = abs(sp.x - 0.26 + a2);
            float b1 = exp(-d1 * 3.0);
            float b2 = exp(-d2 * 3.5);
            float rd = exp(-d1 * 18.0) * 0.65;
            col = c1 * b1 * 0.54 + c2 * b2 * 0.50 + c3 * rd;
            alpha = saturate((b1 * 0.40 + b2 * 0.38 + rd * 0.45) * right_mask);
        } else if (pat == 2) { // HarmonicWaves
            float acc = 0.0;
            for (int k = 0; k < 4; ++k) {
                float fi = (float)k;
                float y = sin(sp.x * (2.2 + fi * 0.6) + t * (0.8 + fi * 0.2) + fi) * 0.26;
                acc += exp(-abs(sp.y - y + (fi - 1.5) * 0.16) * 14.0) * (0.45 - fi * 0.06);
            }
            col = lerp(c1, c2, saturate(i.uv.y)) * acc * 1.3;
            alpha = saturate(acc * right_mask);
        } else if (pat == 3) { // NebulaContours
            float2 np = float2(sp.x * 0.85, sp.y * 1.15);
            float d0 = length(np) + 0.18 * sin(sp.x * 3.0 + t) * cos(sp.y * 2.6 - t * 0.7);
            float rings = pow(0.5 + 0.5 * cos(d0 * 18.0 - t * 2.0), 6.0);
            float glow = exp(-d0 * 1.4);
            col = lerp(c1, c2, rings) * (glow * 0.5 + rings * 0.75);
            alpha = saturate((glow * 0.35 + rings * 0.45) * right_mask);
        } else if (pat == 4) { // AcousticRings
            float dist = length(float2(sp.x - 0.35, sp.y));
            float wave = pow(0.5 + 0.5 * sin(dist * 22.0 - t * 3.0), 8.0) * exp(-dist * 1.1);
            float bloom = exp(-dist * 1.6) * 0.42;
            col = c1 * (bloom + wave * 0.9) + c3 * wave * 0.4;
            alpha = saturate((bloom + wave * 0.6) * right_mask);
        } else { // 5: SolarCaustics
            float va = sin(sp.x * 4.0 + t) + cos(sp.y * 3.5 - t * 0.8);
            float vb = sin((sp.x + sp.y) * 3.2 - t * 0.6);
            float caust = pow(saturate(1.0 - abs(va + vb) * 0.38), 4.0);
            col = lerp(c1, c2, caust) * (0.35 + caust * 0.95);
            alpha = saturate(caust * 0.72 * right_mask);
        }
        return float4(saturate(col), alpha * card_mask * i.fill_col.a);
    }
}
)HLSL";

using detail::SdfBatch;
using detail::SdfFrameCB;
using detail::SdfVertex;

} // namespace

struct GpuSdfRenderer::Impl {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<IDXGIFactory> dxgi_factory;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11Buffer> vb;
    ComPtr<ID3D11Buffer> cb;
    ComPtr<ID3D11BlendState> blend;
    ComPtr<ID3D11RasterizerState> raster;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11Texture2D> glyph_tex;
    ComPtr<ID3D11ShaderResourceView> glyph_srv;
    uint64_t uploaded_atlas_ver{0};
    size_t vb_capacity{16384};
    bool is_hardware{false};
    std::string adapter_name{"Unknown"};

    FontManager fonts;
    SvgAssetCache svgs;

    struct WinSurface {
        HWND hwnd{nullptr};
        int32_t width{1};
        int32_t height{1};
        bool offscreen_rt{false};
        ComPtr<IDXGISwapChain> swapchain;
        ComPtr<ID3D11Texture2D> offscreen_tex;
        ComPtr<ID3D11RenderTargetView> rtv;
    };

    struct GpuTexture {
        int32_t width{0};
        int32_t height{0};
        ComPtr<ID3D11Texture2D> tex;
        ComPtr<ID3D11ShaderResourceView> srv;
    };

    std::unordered_map<SurfaceHandle, WinSurface> surfaces;
    std::unordered_map<TextureHandle, GpuTexture> textures;
    std::unordered_map<std::string, GpuTexture> icon_textures;
    std::vector<SdfVertex> scratch_verts;
    std::vector<SdfBatch> scratch_batches;
    SurfaceHandle next_surface{1};
    TextureHandle next_texture{1};

    void ensureGlyphAtlasUploaded() {
        if (!glyph_tex || uploaded_atlas_ver == fonts.atlasVersion()) return;
        int32_t y0 = 0;
        int32_t y1 = FontManager::kAtlasSize;
        if (uploaded_atlas_ver != 0 && fonts.takeAtlasDirtyRows(y0, y1) &&
            (y0 > 0 || y1 < FontManager::kAtlasSize)) {
            y0 = std::clamp(y0, 0, FontManager::kAtlasSize - 1);
            y1 = std::clamp(y1, y0 + 1, FontManager::kAtlasSize);
            const D3D11_BOX box{0u, static_cast<UINT>(y0), 0u,
                                static_cast<UINT>(FontManager::kAtlasSize), static_cast<UINT>(y1), 1u};
            const uint8_t* row_ptr = fonts.atlasPixels().data() +
                                     static_cast<size_t>(y0) * static_cast<size_t>(FontManager::kAtlasSize);
            ctx->UpdateSubresource(glyph_tex.Get(), 0, &box, row_ptr,
                                   static_cast<UINT>(FontManager::kAtlasSize), 0);
        } else {
            (void)fonts.takeAtlasDirtyRows(y0, y1);
            ctx->UpdateSubresource(glyph_tex.Get(), 0, nullptr, fonts.atlasPixels().data(),
                                   static_cast<UINT>(FontManager::kAtlasSize), 0);
        }
        uploaded_atlas_ver = fonts.atlasVersion();
    }

    void ensureVbCapacity(size_t count) {
        if (count <= vb_capacity && vb) return;
        vb_capacity = std::max(count * 2, size_t{16384});
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = static_cast<UINT>(vb_capacity * sizeof(SdfVertex));
        bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        vb.Reset();
        device->CreateBuffer(&bd, nullptr, &vb);
    }
};

GpuSdfRenderer::GpuSdfRenderer() : impl_(std::make_unique<Impl>()) {}
GpuSdfRenderer::~GpuSdfRenderer() { shutdown(); }

std::string GpuSdfRenderer::backendName() const {
    return std::string("Direct3D 11 Native SDF RHI (") + impl_->adapter_name + ")";
}

bool GpuSdfRenderer::isUsingHardwareAdapter() const noexcept { return impl_->is_hardware; }
std::string GpuSdfRenderer::adapterDescription() const { return impl_->adapter_name; }

bool GpuSdfRenderer::initialize() {
    if (impl_->device) return true;
    impl_->fonts.initialize(GUIK_ASSETS_DIR);

    const D3D_FEATURE_LEVEL levels[] = {
        D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0
    };
    D3D_FEATURE_LEVEL achieved{};

    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                   levels, 4, D3D11_SDK_VERSION,
                                   &impl_->device, &achieved, &impl_->ctx);
    if (SUCCEEDED(hr)) {
        impl_->is_hardware = true;
    } else {
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0,
                               levels, 4, D3D11_SDK_VERSION,
                               &impl_->device, &achieved, &impl_->ctx);
        impl_->is_hardware = false;
    }
    if (FAILED(hr)) return false;

    ComPtr<IDXGIDevice> dxgi_dev;
    ComPtr<IDXGIAdapter> adapter;
    if (SUCCEEDED(impl_->device.As(dxgi_dev)) && SUCCEEDED(dxgi_dev->GetAdapter(&adapter))) {
        DXGI_ADAPTER_DESC desc{};
        if (SUCCEEDED(adapter->GetDesc(&desc))) {
            char buf[256]{};
            WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, buf, sizeof(buf), nullptr, nullptr);
            impl_->adapter_name = buf;
        }
        adapter->GetParent(__uuidof(IDXGIFactory), reinterpret_cast<void**>(&impl_->dxgi_factory));
    }

    ComPtr<ID3DBlob> vs_blob, ps_blob, err_blob;
    if (FAILED(D3DCompile(kGuikHlslSource, std::strlen(kGuikHlslSource), "guik_sdf.hlsl",
                          nullptr, nullptr, "VSMain", "vs_4_0", 0, 0, &vs_blob, &err_blob))) {
        return false;
    }
    if (FAILED(D3DCompile(kGuikHlslSource, std::strlen(kGuikHlslSource), "guik_sdf.hlsl",
                          nullptr, nullptr, "PSMain", "ps_4_0", 0, 0, &ps_blob, &err_blob))) {
        return false;
    }

    if (FAILED(impl_->device->CreateVertexShader(vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(), nullptr, &impl_->vs))) return false;
    if (FAILED(impl_->device->CreatePixelShader(ps_blob->GetBufferPointer(), ps_blob->GetBufferSize(), nullptr, &impl_->ps))) return false;

    const D3D11_INPUT_ELEMENT_DESC elems[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT,       0, offsetof(SdfVertex, x),   D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, offsetof(SdfVertex, u),   D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(SdfVertex, rx),  D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(SdfVertex, rtl), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(SdfVertex, fr),  D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR",    1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(SdfVertex, br),  D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR",    2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(SdfVertex, sr),  D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(SdfVertex, p0),  D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    if (FAILED(impl_->device->CreateInputLayout(elems, 8, vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(), &impl_->layout))) return false;

    D3D11_BUFFER_DESC cbd{};
    cbd.ByteWidth = sizeof(SdfFrameCB);
    cbd.Usage = D3D11_USAGE_DYNAMIC;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(impl_->device->CreateBuffer(&cbd, nullptr, &impl_->cb))) return false;
    impl_->ensureVbCapacity(16384);
    if (!impl_->vb) return false;

    D3D11_BLEND_DESC bld{};
    bld.RenderTarget[0].BlendEnable = TRUE;
    bld.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bld.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bld.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bld.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bld.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bld.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bld.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    impl_->device->CreateBlendState(&bld, &impl_->blend);

    D3D11_RASTERIZER_DESC rsd{};
    rsd.FillMode = D3D11_FILL_SOLID;
    rsd.CullMode = D3D11_CULL_NONE;
    rsd.ScissorEnable = TRUE;
    impl_->device->CreateRasterizerState(&rsd, &impl_->raster);

    D3D11_SAMPLER_DESC smd{};
    smd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    smd.AddressU = smd.AddressV = smd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    impl_->device->CreateSamplerState(&smd, &impl_->sampler);

    D3D11_TEXTURE2D_DESC td{};
    td.Width = FontManager::kAtlasSize;
    td.Height = FontManager::kAtlasSize;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (SUCCEEDED(impl_->device->CreateTexture2D(&td, nullptr, &impl_->glyph_tex))) {
        impl_->device->CreateShaderResourceView(impl_->glyph_tex.Get(), nullptr, &impl_->glyph_srv);
    }

    return true;
}

void GpuSdfRenderer::shutdown() {
    if (!impl_) return;
    impl_->surfaces.clear();
    impl_->textures.clear();
    impl_->icon_textures.clear();
    impl_->glyph_srv.Reset();
    impl_->glyph_tex.Reset();
    impl_->sampler.Reset();
    impl_->raster.Reset();
    impl_->blend.Reset();
    impl_->vb.Reset();
    impl_->cb.Reset();
    impl_->layout.Reset();
    impl_->ps.Reset();
    impl_->vs.Reset();
    impl_->dxgi_factory.Reset();
    impl_->ctx.Reset();
    impl_->device.Reset();
    impl_->fonts.shutdown();
}

SurfaceHandle GpuSdfRenderer::createSurface(void* native_window_handle, int32_t w, int32_t h, bool transparent) {
    return createWindowSurface(nullptr, native_window_handle, w, h, transparent);
}

SurfaceHandle GpuSdfRenderer::createWindowSurface(SDL_Window* /*sdl_window*/, void* native_window_handle,
                                                  int32_t w, int32_t h, bool /*transparent*/) {
    if (!impl_->device) initialize();
    const SurfaceHandle id = impl_->next_surface++;
    Impl::WinSurface surf{};
    surf.hwnd = static_cast<HWND>(native_window_handle);
    surf.width = std::max(1, w);
    surf.height = std::max(1, h);

    if (surf.hwnd && impl_->dxgi_factory) {
        DXGI_SWAP_CHAIN_DESC scd{};
        scd.BufferCount = 2;
        scd.BufferDesc.Width = static_cast<UINT>(surf.width);
        scd.BufferDesc.Height = static_cast<UINT>(surf.height);
        scd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        scd.OutputWindow = surf.hwnd;
        scd.SampleDesc.Count = 1;
        scd.Windowed = TRUE;
        scd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

        if (SUCCEEDED(impl_->dxgi_factory->CreateSwapChain(impl_->device.Get(), &scd, &surf.swapchain))) {
            ComPtr<ID3D11Texture2D> bb;
            if (SUCCEEDED(surf.swapchain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&bb)))) {
                impl_->device->CreateRenderTargetView(bb.Get(), nullptr, &surf.rtv);
            }
        }
    }

    // Headless GPU offscreen RenderTarget (used in Phase 0 GPU benchmarks & multi-window tests!)
    if (!surf.rtv) {
        surf.offscreen_rt = true;
        D3D11_TEXTURE2D_DESC td{};
        td.Width = static_cast<UINT>(surf.width);
        td.Height = static_cast<UINT>(surf.height);
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (SUCCEEDED(impl_->device->CreateTexture2D(&td, nullptr, &surf.offscreen_tex))) {
            impl_->device->CreateRenderTargetView(surf.offscreen_tex.Get(), nullptr, &surf.rtv);
        }
    }

    impl_->surfaces[id] = std::move(surf);
    return id;
}

void GpuSdfRenderer::resizeSurface(SurfaceHandle surface, int32_t w, int32_t h) {
    auto it = impl_->surfaces.find(surface);
    if (it == impl_->surfaces.end()) return;
    auto& surf = it->second;
    surf.width = std::max(1, w);
    surf.height = std::max(1, h);
    surf.rtv.Reset();
    if (surf.swapchain) {
        surf.swapchain->ResizeBuffers(0, static_cast<UINT>(surf.width), static_cast<UINT>(surf.height),
                                      DXGI_FORMAT_UNKNOWN, 0);
        ComPtr<ID3D11Texture2D> bb;
        if (SUCCEEDED(surf.swapchain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&bb)))) {
            impl_->device->CreateRenderTargetView(bb.Get(), nullptr, &surf.rtv);
        }
    } else if (surf.offscreen_rt) {
        surf.offscreen_tex.Reset();
        D3D11_TEXTURE2D_DESC td{};
        td.Width = static_cast<UINT>(surf.width);
        td.Height = static_cast<UINT>(surf.height);
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (SUCCEEDED(impl_->device->CreateTexture2D(&td, nullptr, &surf.offscreen_tex))) {
            impl_->device->CreateRenderTargetView(surf.offscreen_tex.Get(), nullptr, &surf.rtv);
        }
    }
}

void GpuSdfRenderer::destroySurface(SurfaceHandle surface) {
    impl_->surfaces.erase(surface);
}

TextureHandle GpuSdfRenderer::createTextureRgba8(int32_t w, int32_t h, std::span<const uint8_t> rgba) {
    if (!impl_->device) initialize();
    const int32_t cw = std::max(1, w);
    const int32_t ch = std::max(1, h);
    const size_t expected = static_cast<size_t>(cw) * static_cast<size_t>(ch) * 4u;
    if (!rgba.empty() && rgba.size() < expected) return 0;

    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(cw);
    td.Height = static_cast<UINT>(ch);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA init{};
    init.pSysMem = rgba.data();
    init.SysMemPitch = static_cast<UINT>(cw * 4);

    Impl::GpuTexture gt{cw, ch, {}, {}};
    if (FAILED(impl_->device->CreateTexture2D(&td, rgba.empty() ? nullptr : &init, &gt.tex))) {
        return 0;
    }
    impl_->device->CreateShaderResourceView(gt.tex.Get(), nullptr, &gt.srv);
    const TextureHandle id = impl_->next_texture++;
    impl_->textures[id] = std::move(gt);
    return id;
}

void GpuSdfRenderer::updateTextureRgba8(TextureHandle handle, int32_t x, int32_t y, int32_t w, int32_t h,
                                        std::span<const uint8_t> rgba) {
    auto it = impl_->textures.find(handle);
    if (it == impl_->textures.end() || !it->second.tex || w <= 0 || h <= 0) return;
    if (x < 0 || y < 0 || x + w > it->second.width || y + h > it->second.height) return;
    const size_t expected = static_cast<size_t>(w) * static_cast<size_t>(h) * 4u;
    if (rgba.size() < expected) return;
    D3D11_BOX box{static_cast<UINT>(x), static_cast<UINT>(y), 0,
                  static_cast<UINT>(x + w), static_cast<UINT>(y + h), 1};
    impl_->ctx->UpdateSubresource(it->second.tex.Get(), 0, &box, rgba.data(), static_cast<UINT>(w * 4), 0);
}

void GpuSdfRenderer::destroyTexture(TextureHandle handle) {
    impl_->textures.erase(handle);
}

Vec2F GpuSdfRenderer::measureText(std::string_view text, FontFamilyKind family,
                                  float font_size_dp, int weight) {
    return impl_->fonts.measureText(text, family, font_size_dp, weight);
}

FrameStats GpuSdfRenderer::renderFrame(SurfaceHandle surface, const DrawList& draw_list,
                                       Color clear_color, float dpi_scale) {
    FrameStats stats{};
    auto it = impl_->surfaces.find(surface);
    if (it == impl_->surfaces.end() || !it->second.rtv) return stats;

    auto& surf = it->second;
    struct D3D11TextureBinder final : detail::ISdfTextureBinder {
        Impl& impl;
        explicit D3D11TextureBinder(Impl& i) : impl(i) {}
        uint64_t glyphAtlasKey() const override {
            return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(impl.glyph_srv.Get()));
        }
        uint64_t resolveSvgIconKey(std::string_view asset, int32_t sz) override {
            const std::string key = std::string(asset) + "@" + std::to_string(sz);
            auto iit = impl.icon_textures.find(key);
            if (iit == impl.icon_textures.end()) {
                if (impl.icon_textures.size() >= 256) {
                    impl.icon_textures.clear();
                }
                const auto& icon = impl.svgs.getOrRasterize(asset, sz);
                D3D11_TEXTURE2D_DESC td{};
                td.Width = static_cast<UINT>(icon.width);
                td.Height = static_cast<UINT>(icon.height);
                td.MipLevels = 1;
                td.ArraySize = 1;
                td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                td.SampleDesc.Count = 1;
                td.Usage = D3D11_USAGE_DEFAULT;
                td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                D3D11_SUBRESOURCE_DATA init{icon.rgba.data(), static_cast<UINT>(icon.width * 4), 0};
                Impl::GpuTexture gt{icon.width, icon.height, {}, {}};
                if (SUCCEEDED(impl.device->CreateTexture2D(&td, &init, &gt.tex))) {
                    impl.device->CreateShaderResourceView(gt.tex.Get(), nullptr, &gt.srv);
                }
                iit = impl.icon_textures.emplace(key, std::move(gt)).first;
            }
            return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(iit->second.srv.Get()));
        }
        uint64_t resolveUserTextureKey(TextureHandle handle) const override {
            auto tit = impl.textures.find(handle);
            if (tit == impl.textures.end()) return 0;
            return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(tit->second.srv.Get()));
        }
    } binder(*impl_);

    detail::encodeSdfDrawList(draw_list, surf.width, surf.height, dpi_scale,
                              impl_->fonts, binder, impl_->scratch_verts, impl_->scratch_batches, stats);
    const auto& verts = impl_->scratch_verts;
    const auto& batches = impl_->scratch_batches;

    const auto t_enc = std::chrono::steady_clock::now();

    impl_->ensureGlyphAtlasUploaded();
    impl_->ensureVbCapacity(verts.size());

    if (!verts.empty()) {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(impl_->ctx->Map(impl_->vb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            std::memcpy(mapped.pData, verts.data(), verts.size() * sizeof(SdfVertex));
            impl_->ctx->Unmap(impl_->vb.Get(), 0);
        }
    }

    D3D11_MAPPED_SUBRESOURCE cb_map{};
    if (SUCCEEDED(impl_->ctx->Map(impl_->cb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &cb_map))) {
        SdfFrameCB fcb{static_cast<float>(surf.width), static_cast<float>(surf.height), 0.0f, 0.0f};
        std::memcpy(cb_map.pData, &fcb, sizeof(fcb));
        impl_->ctx->Unmap(impl_->cb.Get(), 0);
    }

    const float clear_rgba[4] = {clear_color.r, clear_color.g, clear_color.b, clear_color.a};
    ID3D11RenderTargetView* rtv = surf.rtv.Get();
    impl_->ctx->OMSetRenderTargets(1, &rtv, nullptr);
    impl_->ctx->ClearRenderTargetView(rtv, clear_rgba);

    D3D11_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(surf.width), static_cast<float>(surf.height), 0.0f, 1.0f};
    impl_->ctx->RSSetViewports(1, &vp);
    impl_->ctx->RSSetState(impl_->raster.Get());
    const float blend_f[4] = {0, 0, 0, 0};
    impl_->ctx->OMSetBlendState(impl_->blend.Get(), blend_f, 0xFFFFFFFFu);

    const UINT stride = sizeof(SdfVertex);
    const UINT offset = 0;
    ID3D11Buffer* vb_ptr = impl_->vb.Get();
    ID3D11Buffer* cb_ptr = impl_->cb.Get();
    ID3D11SamplerState* sm_ptr = impl_->sampler.Get();
    impl_->ctx->IASetInputLayout(impl_->layout.Get());
    impl_->ctx->IASetVertexBuffers(0, 1, &vb_ptr, &stride, &offset);
    impl_->ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    impl_->ctx->VSSetShader(impl_->vs.Get(), nullptr, 0);
    impl_->ctx->VSSetConstantBuffers(0, 1, &cb_ptr);
    impl_->ctx->PSSetShader(impl_->ps.Get(), nullptr, 0);
    impl_->ctx->PSSetSamplers(0, 1, &sm_ptr);

    for (const auto& b : batches) {
        const D3D11_RECT sc_rect{
            static_cast<LONG>(b.scissor.left),
            static_cast<LONG>(b.scissor.top),
            static_cast<LONG>(b.scissor.right),
            static_cast<LONG>(b.scissor.bottom),
        };
        impl_->ctx->RSSetScissorRects(1, &sc_rect);
        ID3D11ShaderResourceView* srv =
            reinterpret_cast<ID3D11ShaderResourceView*>(static_cast<uintptr_t>(b.tex_key));
        impl_->ctx->PSSetShaderResources(0, 1, &srv);
        impl_->ctx->Draw(b.vertex_count, b.start_vertex);
        ++stats.draw_calls;
    }

    if (surf.swapchain) {
        surf.swapchain->Present(1, 0); // VSync
    } else {
        impl_->ctx->Flush();
    }

    const auto t1 = std::chrono::steady_clock::now();
    stats.gpu_time_ms = std::chrono::duration<double, std::milli>(t1 - t_enc).count();
    return stats;
}

bool GpuSdfRenderer::readbackOffscreenRgba(SurfaceHandle surface, std::vector<uint8_t>& out_rgba,
                                           int32_t& out_w, int32_t& out_h) const {
    auto it = impl_->surfaces.find(surface);
    if (it == impl_->surfaces.end() || !it->second.offscreen_tex || !impl_->device || !impl_->ctx) {
        return false;
    }
    const auto& surf = it->second;
    D3D11_TEXTURE2D_DESC sd{};
    sd.Width = static_cast<UINT>(surf.width);
    sd.Height = static_cast<UINT>(surf.height);
    sd.MipLevels = 1;
    sd.ArraySize = 1;
    sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.Usage = D3D11_USAGE_STAGING;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(impl_->device->CreateTexture2D(&sd, nullptr, &staging))) return false;
    impl_->ctx->CopyResource(staging.Get(), surf.offscreen_tex.Get());

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(impl_->ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;

    out_w = surf.width;
    out_h = surf.height;
    out_rgba.resize(static_cast<size_t>(out_w) * static_cast<size_t>(out_h) * 4u);
    const auto* src = static_cast<const uint8_t*>(mapped.pData);
    for (int32_t y = 0; y < out_h; ++y) {
        std::memcpy(out_rgba.data() + static_cast<size_t>(y) * out_w * 4u,
                    src + static_cast<size_t>(y) * mapped.RowPitch,
                    static_cast<size_t>(out_w) * 4u);
    }
    impl_->ctx->Unmap(staging.Get(), 0);
    return true;
}

bool GpuSdfRenderer::saveOffscreenPng(SurfaceHandle surface, std::string_view output_path) const {
    std::vector<uint8_t> rgba;
    int32_t w = 0, h = 0;
    if (!readbackOffscreenRgba(surface, rgba, w, h)) return false;
    return OffscreenSdfRenderer::writePngFile(output_path, w, h, rgba);
}

#endif // _WIN32

} // namespace gauderio::ui

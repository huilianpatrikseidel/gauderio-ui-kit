#if defined(__APPLE__)

#include "guik/render/sdf_renderer.hpp"
#include "guik/render/offscreen_renderer.hpp"
#include "sdf_batch_encoder.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_metal.h>

#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <dispatch/dispatch.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace gauderio::ui {

namespace {

#if __has_feature(objc_arc)
#define GUIK_OBJC_RETAIN(obj) (obj)
#define GUIK_OBJC_RELEASE(obj) do { (obj) = nil; } while (0)
#define GUIK_OBJC_BRIDGE(type, ptr) ((__bridge type)(ptr))
#else
#define GUIK_OBJC_RETAIN(obj) [(obj) retain]
#define GUIK_OBJC_RELEASE(obj) do { [(obj) release]; (obj) = nil; } while (0)
#define GUIK_OBJC_BRIDGE(type, ptr) ((type)(ptr))
#endif

constexpr uint32_t kMaxFramesInFlight = 3;

// Unified Metal Shading Language (MSL) GPU Shader for Gauderio UI Kit
// (exact parity with kGuikHlslSource and kGuikGlslVert/Frag).
static constexpr const char* kGuikMslSource = R"MSL(
#include <metal_stdlib>
using namespace metal;

struct FrameCB {
    float2 u_viewport;
    float2 u_pad;
};

struct VSIn {
    float2 pos      [[attribute(0)]];
    float2 uv       [[attribute(1)]];
    float4 rect     [[attribute(2)]];
    float4 radii    [[attribute(3)]];
    float4 fill_col [[attribute(4)]];
    float4 bdr_col  [[attribute(5)]];
    float4 sec_col  [[attribute(6)]];
    float4 params   [[attribute(7)]];
};

struct PSIn {
    float4 sv_pos   [[position]];
    float2 pos;
    float2 uv;
    float4 rect;
    float4 radii;
    float4 fill_col;
    float4 bdr_col;
    float4 sec_col;
    float4 params;
};

vertex PSIn VSMain(VSIn i [[stage_in]], constant FrameCB& cb [[buffer(1)]]) {
    PSIn o;
    float2 ndc = (i.pos / max(cb.u_viewport, float2(1.0, 1.0))) * 2.0 - 1.0;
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

static float sdRoundedBox(float2 p, float2 b, float4 r) {
    float rx = (p.x > 0.0) ? ((p.y > 0.0) ? r.z : r.y) : ((p.y > 0.0) ? r.w : r.x);
    rx = clamp(rx, 0.0, min(b.x, b.y));
    float2 q = abs(p) - b + rx;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - rx;
}

static float erfApprox(float x) {
    float s = sign(x);
    float a = abs(x);
    float t = 1.0 + (0.278393 + (0.230389 + 0.078108 * (a * a)) * a) * a;
    t *= t;
    return s - s / (t * t);
}

static float3 hsvToSrgb(float3 c) {
    float4 K = float4(1.0, 2.0 / 3.0, 1.0 / 3.0, 3.0);
    float3 p = abs(fract(c.xxx + K.xyz) * 6.0 - K.www);
    return c.z * mix(K.xxx, clamp(p - K.xxx, 0.0, 1.0), c.y);
}

fragment float4 PSMain(PSIn i [[stage_in]],
                       texture2d<float> u_tex [[texture(0)]],
                       sampler u_sampler [[sampler(0)]]) {
    float kind = i.params.x;

    // Kind 5: Grayscale AA GlyphAtlas Text
    if (kind > 4.5 && kind < 5.5) {
        float cov = u_tex.sample(u_sampler, i.uv, level(0.0)).r;
        return float4(i.fill_col.rgb, i.fill_col.a * cov);
    }
    // Kind 6: RGBA Textured Quad (Image / SVG Icon) with optional analytical SDF rounded-corner clip
    if (kind > 5.5 && kind < 6.5) {
        float4 tcol = u_tex.sample(u_sampler, i.uv, level(0.0)) * i.fill_col;
        if (max(max(i.radii.x, i.radii.y), max(i.radii.z, i.radii.w)) > 0.01) {
            float2 hsz = i.rect.zw * 0.5;
            float2 ctr = i.rect.xy + hsz;
            float dist = sdRoundedBox(i.pos - ctr, hsz, i.radii);
            tcol.a *= (1.0 - smoothstep(-0.65, 0.65, dist));
        }
        return tcol;
    }
    // Kind 8: Analytical Anti-Aliased SDF Line Segment (Capsule)
    if (kind > 7.5 && kind < 8.5) {
        float2 a = i.rect.xy;
        float2 b = i.rect.zw;
        float2 pa = i.pos - a;
        float2 ba = b - a;
        float h = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-6), 0.0, 1.0);
        float dist = length(pa - ba * h) - i.params.y;
        float cov = 1.0 - smoothstep(-0.75, 0.75, dist);
        return float4(i.fill_col.rgb, i.fill_col.a * cov);
    }

    float2 half_sz = i.rect.zw * 0.5;
    float2 center  = i.rect.xy + half_sz;
    float2 p       = i.pos - center;
    float bw       = i.params.y;
    float d        = sdRoundedBox(p, half_sz, i.radii);

    // Kind 0 / 3: Analytical RoundedBox (+ accent bar or diagonal hatch)
    if (kind < 0.5 || (kind > 2.5 && kind < 3.5)) {
        float fill_a = 1.0 - smoothstep(-0.65, 0.65, d);
        float4 base_col = i.fill_col;
        if (kind > 2.5) {
            float stripe = fmod(floor(i.pos.x + i.pos.y), 6.0);
            if (stripe < 2.0) base_col = mix(base_col, i.sec_col, 0.78);
        } else if (i.sec_col.a > 0.0) {
            if (i.params.z > 0.0) {
                float bar_top = (i.rect.y + i.rect.w) - i.params.z;
                float bar_mix = smoothstep(bar_top - 0.5, bar_top + 0.5, i.pos.y);
                base_col = mix(base_col, i.sec_col, bar_mix);
            }
            if (i.params.w > 0.0) {
                float bar_bot = i.rect.y + i.params.w;
                float bar_mix = 1.0 - smoothstep(bar_bot - 0.5, bar_bot + 0.5, i.pos.y);
                base_col = mix(base_col, i.sec_col, bar_mix);
            }
        }
        if (bw > 0.0 && i.bdr_col.a > 0.0) {
            float inner_a = 1.0 - smoothstep(-bw - 0.65, -bw + 0.65, d);
            float border_mix = 1.0 - inner_a;
            float3 rgb = (base_col.a > 0.001) ? mix(base_col.rgb, i.bdr_col.rgb, border_mix) : i.bdr_col.rgb;
            float alpha = mix(base_col.a, i.bdr_col.a, border_mix) * fill_a;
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
    // Kind 2: Analytical SDF Arc
    if (kind < 2.5) {
        float rad = min(half_sz.x, half_sz.y);
        float dist = abs(length(p) - rad) - bw * 0.5;
        float cov = 1.0 - smoothstep(-0.70, 0.70, dist);
        float ang = atan2(p.y, p.x) * 57.2957795;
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
    // Kind 4: ColorPicker SV / Hue / Alpha Plane
    if (kind < 4.5) {
        float mask_a = 1.0 - smoothstep(-0.65, 0.65, d);
        int mode = int(i.params.w + 0.5);
        if (mode == 0) return float4(hsvToSrgb(float3(i.params.z / 360.0, i.uv.x, 1.0 - i.uv.y)), mask_a);
        if (mode == 1) return float4(hsvToSrgb(float3(i.uv.x, 1.0, 1.0)), mask_a);
        float2 cell = floor(i.pos / 6.0);
        float3 bg = mix(float3(0.18, 0.18, 0.20), float3(0.28, 0.28, 0.31), fmod(cell.x + cell.y, 2.0));
        return float4(mix(bg, i.fill_col.rgb, i.uv.x), mask_a);
    }
    // Kind 7: Procedural SplashWindow Animated Backdrop
    {
        float card_mask = 1.0 - smoothstep(-0.6, 0.6, d);
        float right_mask = smoothstep(0.42, 0.86, i.uv.x) * (1.0 - smoothstep(0.50, 0.68, i.uv.y)) * 0.62;
        float2 sp = float2((i.uv.x - 0.76) * 2.4, (i.uv.y - 0.36) * 2.0);
        float t = i.params.z * 0.45;
        int pat = int(i.params.w + 0.5);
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
            col = c1 * f1 * 0.58 + c2 * f2 * 0.52 + mix(c3, float3(1.0, 1.0, 1.0), 0.35) * cr;
            alpha = clamp(f1 * 0.44 + f2 * 0.40 + cr * 0.48, 0.0, 1.0) * right_mask;
        } else if (pat == 1) {
            float a1 = sin(sp.x * 2.8 + sp.y * 1.4 + t) * 0.25;
            float a2 = cos(sp.x * 2.1 - sp.y * 1.9 - t * 0.8) * 0.25;
            float d1 = abs(sp.x + a1);
            float d2 = abs(sp.x - 0.26 + a2);
            float b1 = exp(-d1 * 3.0);
            float b2 = exp(-d2 * 3.5);
            float rd = exp(-d1 * 18.0) * 0.65;
            col = c1 * b1 * 0.54 + c2 * b2 * 0.50 + c3 * rd;
            alpha = clamp(b1 * 0.40 + b2 * 0.38 + rd * 0.45, 0.0, 1.0) * right_mask;
        } else if (pat == 2) { // HarmonicWaves
            float acc = 0.0;
            for (int k = 0; k < 4; ++k) {
                float fi = float(k);
                float y = sin(sp.x * (2.2 + fi * 0.6) + t * (0.8 + fi * 0.2) + fi) * 0.26;
                acc += exp(-abs(sp.y - y + (fi - 1.5) * 0.16) * 14.0) * (0.45 - fi * 0.06);
            }
            col = mix(c1, c2, clamp(i.uv.y, 0.0, 1.0)) * acc * 1.3;
            alpha = clamp(acc, 0.0, 1.0) * right_mask;
        } else if (pat == 3) { // NebulaContours
            float2 np = float2(sp.x * 0.85, sp.y * 1.15);
            float d0 = length(np) + 0.18 * sin(sp.x * 3.0 + t) * cos(sp.y * 2.6 - t * 0.7);
            float rings = pow(0.5 + 0.5 * cos(d0 * 18.0 - t * 2.0), 6.0);
            float glow = exp(-d0 * 1.4);
            col = mix(c1, c2, rings) * (glow * 0.5 + rings * 0.75);
            alpha = clamp(glow * 0.35 + rings * 0.45, 0.0, 1.0) * right_mask;
        } else if (pat == 4) { // AcousticRings
            float dist = length(float2(sp.x - 0.35, sp.y));
            float wave = pow(0.5 + 0.5 * sin(dist * 22.0 - t * 3.0), 8.0) * exp(-dist * 1.1);
            float bloom = exp(-dist * 1.6) * 0.42;
            col = c1 * (bloom + wave * 0.9) + c3 * wave * 0.4;
            alpha = clamp(bloom + wave * 0.6, 0.0, 1.0) * right_mask;
        } else { // 5: SolarCaustics
            float va = sin(sp.x * 4.0 + t) + cos(sp.y * 3.5 - t * 0.8);
            float vb = sin((sp.x + sp.y) * 3.2 - t * 0.6);
            float caust = pow(clamp(1.0 - abs(va + vb) * 0.38, 0.0, 1.0), 4.0);
            col = mix(c1, c2, caust) * (0.35 + caust * 0.95);
            alpha = clamp(caust * 0.72, 0.0, 1.0) * right_mask;
        }
        return float4(clamp(col, 0.0, 1.0), alpha * card_mask * i.fill_col.a);
    }
}
)MSL";

using detail::SdfBatch;
using detail::SdfFrameCB;
using detail::SdfVertex;

} // namespace

struct GpuSdfRenderer::Impl {
    id<MTLDevice> device{nil};
    id<MTLCommandQueue> queue{nil};
    id<MTLRenderPipelineState> window_pipeline{nil};
    id<MTLRenderPipelineState> offscreen_pipeline{nil};
    id<MTLSamplerState> sampler{nil};
    id<MTLTexture> glyph_tex{nil};
    id<MTLTexture> dummy_tex{nil};

    id<MTLBuffer> vb_ring[kMaxFramesInFlight]{nil, nil, nil};
    size_t vb_cap[kMaxFramesInFlight]{0, 0, 0};
    uint32_t frame_slot{0};
    dispatch_semaphore_t frame_sema{nullptr};

    uint64_t uploaded_atlas_ver{0};
    bool initialized{false};
    bool is_hardware{false};
    std::string adapter_name{"Unknown"};

    FontManager fonts;
    SvgAssetCache svgs;

    struct WinSurface {
        SDL_MetalView metal_view{nullptr};
        CAMetalLayer* layer{nil};
        id<MTLTexture> offscreen_tex{nil};
        int32_t width{1};
        int32_t height{1};
        bool offscreen_rt{false};
        bool transparent{false};
    };

    struct GpuTexture {
        int32_t width{0};
        int32_t height{0};
        id<MTLTexture> tex{nil};
    };

    std::unordered_map<SurfaceHandle, WinSurface> surfaces;
    std::unordered_map<TextureHandle, GpuTexture> textures;
    std::unordered_map<std::string, GpuTexture> icon_textures;
    std::vector<SdfVertex> scratch_verts;
    std::vector<SdfBatch> scratch_batches;
    SurfaceHandle next_surface{1};
    TextureHandle next_texture{1};

    id<MTLRenderPipelineState> buildPipeline(id<MTLFunction> vs_fn, id<MTLFunction> fs_fn,
                                             MTLVertexDescriptor* vdesc, MTLPixelFormat fmt) {
        MTLRenderPipelineDescriptor* pdesc = [[MTLRenderPipelineDescriptor alloc] init];
        pdesc.vertexFunction = vs_fn;
        pdesc.fragmentFunction = fs_fn;
        pdesc.vertexDescriptor = vdesc;
        pdesc.colorAttachments[0].pixelFormat = fmt;
        pdesc.colorAttachments[0].blendingEnabled = YES;
        pdesc.colorAttachments[0].rgbBlendOperation = MTLBlendOperationAdd;
        pdesc.colorAttachments[0].alphaBlendOperation = MTLBlendOperationAdd;
        pdesc.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        pdesc.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        pdesc.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorOne;
        pdesc.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        NSError* err = nil;
        id<MTLRenderPipelineState> pso = [device newRenderPipelineStateWithDescriptor:pdesc error:&err];
        GUIK_OBJC_RELEASE(pdesc);
        return pso;
    }

    id<MTLTexture> createRgbaTexture(int32_t w, int32_t h, const uint8_t* pixels, bool render_target) {
        MTLTextureDescriptor* td = [MTLTextureDescriptor
            texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                         width:static_cast<NSUInteger>(std::max(1, w))
                                        height:static_cast<NSUInteger>(std::max(1, h))
                                     mipmapped:NO];
        td.usage = render_target ? (MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead)
                                 : MTLTextureUsageShaderRead;
#if TARGET_OS_OSX
        td.storageMode = render_target ? MTLStorageModePrivate : MTLStorageModeManaged;
        if ([device hasUnifiedMemory]) {
            td.storageMode = MTLStorageModeShared;
        }
#endif
        id<MTLTexture> tex = [device newTextureWithDescriptor:td];
        if (tex && pixels && !render_target) {
            [tex replaceRegion:MTLRegionMake2D(0, 0, static_cast<NSUInteger>(w), static_cast<NSUInteger>(h))
                   mipmapLevel:0
                     withBytes:pixels
                   bytesPerRow:static_cast<NSUInteger>(w * 4)];
        }
        return tex;
    }

    void ensureGlyphAtlasUploaded() {
        if (!glyph_tex || uploaded_atlas_ver == fonts.atlasVersion()) return;
        int32_t y0 = 0;
        int32_t y1 = FontManager::kAtlasSize;
        if (uploaded_atlas_ver != 0 && fonts.takeAtlasDirtyRows(y0, y1) &&
            (y0 > 0 || y1 < FontManager::kAtlasSize)) {
            y0 = std::clamp(y0, 0, FontManager::kAtlasSize - 1);
            y1 = std::clamp(y1, y0 + 1, FontManager::kAtlasSize);
            const uint8_t* row_ptr = fonts.atlasPixels().data() +
                                     static_cast<size_t>(y0) * static_cast<size_t>(FontManager::kAtlasSize);
            [glyph_tex replaceRegion:MTLRegionMake2D(0, static_cast<NSUInteger>(y0),
                                                     FontManager::kAtlasSize, static_cast<NSUInteger>(y1 - y0))
                         mipmapLevel:0
                           withBytes:row_ptr
                         bytesPerRow:static_cast<NSUInteger>(FontManager::kAtlasSize)];
        } else {
            (void)fonts.takeAtlasDirtyRows(y0, y1);
            [glyph_tex replaceRegion:MTLRegionMake2D(0, 0, FontManager::kAtlasSize, FontManager::kAtlasSize)
                         mipmapLevel:0
                           withBytes:fonts.atlasPixels().data()
                         bytesPerRow:static_cast<NSUInteger>(FontManager::kAtlasSize)];
        }
        uploaded_atlas_ver = fonts.atlasVersion();
    }

    id<MTLBuffer> acquireFrameVb(uint32_t slot, size_t vert_count) {
        const size_t needed = std::max(vert_count, size_t{16384});
        if (!vb_ring[slot] || vb_cap[slot] < needed) {
            if (vb_ring[slot]) GUIK_OBJC_RELEASE(vb_ring[slot]);
            vb_cap[slot] = std::max(needed * 2, size_t{16384});
            vb_ring[slot] = [device newBufferWithLength:vb_cap[slot] * sizeof(SdfVertex)
                                                options:MTLResourceStorageModeShared];
        }
        return vb_ring[slot];
    }
};

GpuSdfRenderer::GpuSdfRenderer() : impl_(std::make_unique<Impl>()) {}
GpuSdfRenderer::~GpuSdfRenderer() { shutdown(); }

std::string GpuSdfRenderer::backendName() const {
    return std::string("Metal Native SDF RHI (") + impl_->adapter_name + ")";
}

bool GpuSdfRenderer::isUsingHardwareAdapter() const noexcept { return impl_->is_hardware; }
std::string GpuSdfRenderer::adapterDescription() const { return impl_->adapter_name; }

bool GpuSdfRenderer::initialize() {
    if (impl_->initialized) return true;
    impl_->fonts.initialize(GUIK_ASSETS_DIR);

    @autoreleasepool {
        impl_->device = MTLCreateSystemDefaultDevice();
        if (!impl_->device) return false;

        impl_->adapter_name = impl_->device.name ? std::string(impl_->device.name.UTF8String) : "Apple Metal GPU";
        impl_->is_hardware = true;
        impl_->queue = [impl_->device newCommandQueue];
        if (!impl_->queue) {
            shutdown();
            return false;
        }

        NSString* src = [NSString stringWithUTF8String:kGuikMslSource];
        NSError* err = nil;
        id<MTLLibrary> lib = [impl_->device newLibraryWithSource:src options:nil error:&err];
        if (!lib) {
            shutdown();
            return false;
        }

        id<MTLFunction> vs_fn = [lib newFunctionWithName:@"VSMain"];
        id<MTLFunction> fs_fn = [lib newFunctionWithName:@"PSMain"];

        MTLVertexDescriptor* vdesc = [[MTLVertexDescriptor alloc] init];
        auto setAttr = [&](NSUInteger idx, MTLVertexFormat fmt, size_t off) {
            vdesc.attributes[idx].format = fmt;
            vdesc.attributes[idx].offset = off;
            vdesc.attributes[idx].bufferIndex = 0;
        };
        setAttr(0, MTLVertexFormatFloat2, offsetof(SdfVertex, x));
        setAttr(1, MTLVertexFormatFloat2, offsetof(SdfVertex, u));
        setAttr(2, MTLVertexFormatFloat4, offsetof(SdfVertex, rx));
        setAttr(3, MTLVertexFormatFloat4, offsetof(SdfVertex, rtl));
        setAttr(4, MTLVertexFormatFloat4, offsetof(SdfVertex, fr));
        setAttr(5, MTLVertexFormatFloat4, offsetof(SdfVertex, br));
        setAttr(6, MTLVertexFormatFloat4, offsetof(SdfVertex, sr));
        setAttr(7, MTLVertexFormatFloat4, offsetof(SdfVertex, p0));
        vdesc.layouts[0].stride = sizeof(SdfVertex);
        vdesc.layouts[0].stepFunction = MTLVertexStepFunctionPerVertex;

        impl_->window_pipeline = impl_->buildPipeline(vs_fn, fs_fn, vdesc, MTLPixelFormatBGRA8Unorm);
        impl_->offscreen_pipeline = impl_->buildPipeline(vs_fn, fs_fn, vdesc, MTLPixelFormatRGBA8Unorm);

        GUIK_OBJC_RELEASE(vdesc);
        GUIK_OBJC_RELEASE(vs_fn);
        GUIK_OBJC_RELEASE(fs_fn);
        GUIK_OBJC_RELEASE(lib);

        if (!impl_->window_pipeline || !impl_->offscreen_pipeline) {
            shutdown();
            return false;
        }

        MTLSamplerDescriptor* sdesc = [[MTLSamplerDescriptor alloc] init];
        sdesc.minFilter = MTLSamplerMinMagFilterLinear;
        sdesc.magFilter = MTLSamplerMinMagFilterLinear;
        sdesc.sAddressMode = MTLSamplerAddressModeClampToEdge;
        sdesc.tAddressMode = MTLSamplerAddressModeClampToEdge;
        impl_->sampler = [impl_->device newSamplerStateWithDescriptor:sdesc];
        GUIK_OBJC_RELEASE(sdesc);

        MTLTextureDescriptor* gtd = [MTLTextureDescriptor
            texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                         width:FontManager::kAtlasSize
                                        height:FontManager::kAtlasSize
                                     mipmapped:NO];
        gtd.usage = MTLTextureUsageShaderRead;
        impl_->glyph_tex = [impl_->device newTextureWithDescriptor:gtd];

        const uint8_t white[4] = {255, 255, 255, 255};
        impl_->dummy_tex = impl_->createRgbaTexture(1, 1, white, false);
        impl_->frame_sema = dispatch_semaphore_create(kMaxFramesInFlight);

        impl_->initialized = true;
    }
    return true;
}

void GpuSdfRenderer::shutdown() {
    if (!impl_) return;
    @autoreleasepool {
        // Wait for any in-flight command buffers before releasing GPU resources
        if (impl_->frame_sema) {
            for (uint32_t i = 0; i < kMaxFramesInFlight; ++i) {
                dispatch_semaphore_wait(impl_->frame_sema, DISPATCH_TIME_FOREVER);
            }
            for (uint32_t i = 0; i < kMaxFramesInFlight; ++i) {
                dispatch_semaphore_signal(impl_->frame_sema);
            }
#if !__has_feature(objc_arc)
            dispatch_release(impl_->frame_sema);
#endif
            impl_->frame_sema = nullptr;
        }

        for (auto& [id, surf] : impl_->surfaces) {
            if (surf.offscreen_tex) GUIK_OBJC_RELEASE(surf.offscreen_tex);
            if (surf.layer) GUIK_OBJC_RELEASE(surf.layer);
            if (surf.metal_view) {
                SDL_Metal_DestroyView(surf.metal_view);
                surf.metal_view = nullptr;
            }
        }
        impl_->surfaces.clear();

        for (auto& [id, tex] : impl_->textures) {
            if (tex.tex) GUIK_OBJC_RELEASE(tex.tex);
        }
        impl_->textures.clear();

        for (auto& [key, tex] : impl_->icon_textures) {
            if (tex.tex) GUIK_OBJC_RELEASE(tex.tex);
        }
        impl_->icon_textures.clear();

        for (uint32_t i = 0; i < kMaxFramesInFlight; ++i) {
            if (impl_->vb_ring[i]) GUIK_OBJC_RELEASE(impl_->vb_ring[i]);
            impl_->vb_cap[i] = 0;
        }
        if (impl_->dummy_tex) GUIK_OBJC_RELEASE(impl_->dummy_tex);
        if (impl_->glyph_tex) GUIK_OBJC_RELEASE(impl_->glyph_tex);
        if (impl_->sampler) GUIK_OBJC_RELEASE(impl_->sampler);
        if (impl_->window_pipeline) GUIK_OBJC_RELEASE(impl_->window_pipeline);
        if (impl_->offscreen_pipeline) GUIK_OBJC_RELEASE(impl_->offscreen_pipeline);
        if (impl_->queue) GUIK_OBJC_RELEASE(impl_->queue);
        if (impl_->device) GUIK_OBJC_RELEASE(impl_->device);
    }
    impl_->initialized = false;
    impl_->fonts.shutdown();
}

SurfaceHandle GpuSdfRenderer::createSurface(void* native_window_handle, int32_t w, int32_t h, bool transparent) {
    return createWindowSurface(nullptr, native_window_handle, w, h, transparent);
}

SurfaceHandle GpuSdfRenderer::createWindowSurface(SDL_Window* sdl_window, void* native_window_handle,
                                                  int32_t w, int32_t h, bool transparent) {
    if (!impl_->initialized && !initialize()) return 0;
    const SurfaceHandle id = impl_->next_surface++;
    Impl::WinSurface surf{};
    surf.width = std::max(1, w);
    surf.height = std::max(1, h);
    surf.transparent = transparent;

    @autoreleasepool {
        if (sdl_window) {
            surf.metal_view = SDL_Metal_CreateView(sdl_window);
            if (surf.metal_view) {
                CAMetalLayer* raw_layer = GUIK_OBJC_BRIDGE(CAMetalLayer*, SDL_Metal_GetLayer(surf.metal_view));
                if (raw_layer) {
                    raw_layer.device = impl_->device;
                    raw_layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
                    raw_layer.drawableSize = CGSizeMake(surf.width, surf.height);
                    raw_layer.opaque = !transparent;
                    surf.layer = GUIK_OBJC_RETAIN(raw_layer);
                }
            }
        } else if (native_window_handle) {
            NSView* host_view = GUIK_OBJC_BRIDGE(NSView*, native_window_handle);
            if (host_view) {
                host_view.wantsLayer = YES;
                CAMetalLayer* layer = [CAMetalLayer layer];
                layer.device = impl_->device;
                layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
                layer.drawableSize = CGSizeMake(surf.width, surf.height);
                layer.opaque = !transparent;
                host_view.layer = layer;
                surf.layer = GUIK_OBJC_RETAIN(layer);
            }
        }

        if (!surf.layer) {
            surf.offscreen_rt = true;
            surf.offscreen_tex = impl_->createRgbaTexture(surf.width, surf.height, nullptr, true);
        }
    }

    impl_->surfaces[id] = surf;
    return id;
}

void GpuSdfRenderer::resizeSurface(SurfaceHandle surface, int32_t w, int32_t h) {
    auto it = impl_->surfaces.find(surface);
    if (it == impl_->surfaces.end()) return;
    auto& surf = it->second;
    surf.width = std::max(1, w);
    surf.height = std::max(1, h);
    @autoreleasepool {
        if (surf.layer) {
            surf.layer.drawableSize = CGSizeMake(surf.width, surf.height);
        } else if (surf.offscreen_rt) {
            if (surf.offscreen_tex) GUIK_OBJC_RELEASE(surf.offscreen_tex);
            surf.offscreen_tex = impl_->createRgbaTexture(surf.width, surf.height, nullptr, true);
        }
    }
}

void GpuSdfRenderer::destroySurface(SurfaceHandle surface) {
    auto it = impl_->surfaces.find(surface);
    if (it == impl_->surfaces.end()) return;
    @autoreleasepool {
        if (it->second.offscreen_tex) GUIK_OBJC_RELEASE(it->second.offscreen_tex);
        if (it->second.layer) GUIK_OBJC_RELEASE(it->second.layer);
        if (it->second.metal_view) {
            SDL_Metal_DestroyView(it->second.metal_view);
            it->second.metal_view = nullptr;
        }
    }
    impl_->surfaces.erase(it);
}

TextureHandle GpuSdfRenderer::createTextureRgba8(int32_t w, int32_t h, std::span<const uint8_t> rgba) {
    if (!impl_->initialized && !initialize()) return 0;
    const TextureHandle id = impl_->next_texture++;
    @autoreleasepool {
        id<MTLTexture> tex = impl_->createRgbaTexture(w, h, rgba.empty() ? nullptr : rgba.data(), false);
        impl_->textures[id] = Impl::GpuTexture{w, h, tex};
    }
    return id;
}

void GpuSdfRenderer::updateTextureRgba8(TextureHandle handle, int32_t x, int32_t y, int32_t w, int32_t h,
                                        std::span<const uint8_t> rgba) {
    auto it = impl_->textures.find(handle);
    if (it == impl_->textures.end() || !it->second.tex || rgba.empty()) return;
    @autoreleasepool {
        [it->second.tex replaceRegion:MTLRegionMake2D(static_cast<NSUInteger>(x), static_cast<NSUInteger>(y),
                                                      static_cast<NSUInteger>(w), static_cast<NSUInteger>(h))
                          mipmapLevel:0
                            withBytes:rgba.data()
                          bytesPerRow:static_cast<NSUInteger>(w * 4)];
    }
}

void GpuSdfRenderer::destroyTexture(TextureHandle handle) {
    auto it = impl_->textures.find(handle);
    if (it == impl_->textures.end()) return;
    @autoreleasepool {
        if (it->second.tex) GUIK_OBJC_RELEASE(it->second.tex);
    }
    impl_->textures.erase(it);
}

Vec2F GpuSdfRenderer::measureText(std::string_view text, FontFamilyKind family,
                                  float font_size_dp, int weight) {
    return impl_->fonts.measureText(text, family, font_size_dp, weight);
}

FrameStats GpuSdfRenderer::renderFrame(SurfaceHandle surface, const DrawList& draw_list,
                                       Color clear_color, float dpi_scale) {
    FrameStats stats{};
    auto it = impl_->surfaces.find(surface);
    if (it == impl_->surfaces.end() || !impl_->initialized) return stats;

    auto& surf = it->second;
    struct MetalTextureBinder final : detail::ISdfTextureBinder {
        Impl& impl;
        explicit MetalTextureBinder(Impl& i) : impl(i) {}
        uint64_t glyphAtlasKey() const override {
            return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(GUIK_OBJC_BRIDGE(void*, impl.glyph_tex)));
        }
        uint64_t resolveSvgIconKey(std::string_view asset, int32_t sz) override {
            const std::string key = std::string(asset) + "@" + std::to_string(sz);
            auto iit = impl.icon_textures.find(key);
            if (iit == impl.icon_textures.end()) {
                if (impl.icon_textures.size() >= 256) {
                    impl.icon_textures.clear();
                }
                const auto& icon = impl.svgs.getOrRasterize(asset, sz);
                id<MTLTexture> tex = impl.createRgbaTexture(icon.width, icon.height, icon.rgba.data(), false);
                iit = impl.icon_textures.emplace(key, Impl::GpuTexture{icon.width, icon.height, tex}).first;
            }
            return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(GUIK_OBJC_BRIDGE(void*, iit->second.tex)));
        }
        uint64_t resolveUserTextureKey(TextureHandle handle) const override {
            auto tit = impl.textures.find(handle);
            if (tit == impl.textures.end()) return 0;
            return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(GUIK_OBJC_BRIDGE(void*, tit->second.tex)));
        }
    } binder(*impl_);

    detail::encodeSdfDrawList(draw_list, surf.width, surf.height, dpi_scale,
                              impl_->fonts, binder, impl_->scratch_verts, impl_->scratch_batches, stats);
    const auto& verts = impl_->scratch_verts;
    const auto& batches = impl_->scratch_batches;

    const auto t_enc = std::chrono::steady_clock::now();

    @autoreleasepool {
        dispatch_semaphore_wait(impl_->frame_sema, DISPATCH_TIME_FOREVER);
        const uint32_t slot = impl_->frame_slot;
        impl_->frame_slot = (impl_->frame_slot + 1) % kMaxFramesInFlight;

        id<CAMetalDrawable> drawable = nil;
        id<MTLTexture> target_tex = nil;
        if (surf.offscreen_rt) {
            target_tex = surf.offscreen_tex;
        } else if (surf.layer) {
            drawable = [surf.layer nextDrawable];
            if (drawable) target_tex = drawable.texture;
        }

        if (!target_tex) {
            dispatch_semaphore_signal(impl_->frame_sema);
            return stats;
        }

        impl_->ensureGlyphAtlasUploaded();
        id<MTLBuffer> vb = impl_->acquireFrameVb(slot, verts.size());
        if (!verts.empty() && vb) {
            std::memcpy([vb contents], verts.data(), verts.size() * sizeof(SdfVertex));
        }

        MTLRenderPassDescriptor* rpd = [MTLRenderPassDescriptor renderPassDescriptor];
        rpd.colorAttachments[0].texture = target_tex;
        rpd.colorAttachments[0].loadAction = MTLLoadActionClear;
        rpd.colorAttachments[0].storeAction = MTLStoreActionStore;
        rpd.colorAttachments[0].clearColor = MTLClearColorMake(
            clear_color.r, clear_color.g, clear_color.b, clear_color.a);

        id<MTLCommandBuffer> cmd = [impl_->queue commandBuffer];
        dispatch_semaphore_t sema = impl_->frame_sema;
        [cmd addCompletedHandler:^(id<MTLCommandBuffer>) {
            dispatch_semaphore_signal(sema);
        }];

        id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:rpd];
        [enc setRenderPipelineState:surf.offscreen_rt ? impl_->offscreen_pipeline : impl_->window_pipeline];

        MTLViewport vp{0.0, 0.0, static_cast<double>(surf.width), static_cast<double>(surf.height), 0.0, 1.0};
        [enc setViewport:vp];

        const SdfFrameCB fcb{static_cast<float>(surf.width), static_cast<float>(surf.height), 0.0f, 0.0f};
        [enc setVertexBuffer:vb offset:0 atIndex:0];
        [enc setVertexBytes:&fcb length:sizeof(fcb) atIndex:1];
        [enc setFragmentSamplerState:impl_->sampler atIndex:0];

        for (const auto& b : batches) {
            const NSUInteger sx = static_cast<NSUInteger>(std::clamp(b.scissor.left, 0, surf.width));
            const NSUInteger sy = static_cast<NSUInteger>(std::clamp(b.scissor.top, 0, surf.height));
            const NSUInteger sr = static_cast<NSUInteger>(std::clamp(b.scissor.right, 0, surf.width));
            const NSUInteger sb = static_cast<NSUInteger>(std::clamp(b.scissor.bottom, 0, surf.height));
            MTLScissorRect sc_rect{sx, sy, (sr > sx) ? (sr - sx) : 0, (sb > sy) ? (sb - sy) : 0};
            [enc setScissorRect:sc_rect];

            id<MTLTexture> tex = (b.tex_key != 0)
                ? GUIK_OBJC_BRIDGE(id<MTLTexture>, reinterpret_cast<void*>(static_cast<uintptr_t>(b.tex_key)))
                : impl_->dummy_tex;
            [enc setFragmentTexture:tex atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle
                    vertexStart:static_cast<NSUInteger>(b.start_vertex)
                    vertexCount:static_cast<NSUInteger>(b.vertex_count)];
            ++stats.draw_calls;
        }

        [enc endEncoding];
        if (drawable) {
            [cmd presentDrawable:drawable];
        }
        [cmd commit];
        if (surf.offscreen_rt) {
            [cmd waitUntilCompleted];
        }
    }

    const auto t1 = std::chrono::steady_clock::now();
    stats.gpu_time_ms = std::chrono::duration<double, std::milli>(t1 - t_enc).count();
    return stats;
}

bool GpuSdfRenderer::readbackOffscreenRgba(SurfaceHandle surface, std::vector<uint8_t>& out_rgba,
                                           int32_t& out_w, int32_t& out_h) const {
    auto it = impl_->surfaces.find(surface);
    if (it == impl_->surfaces.end() || !it->second.offscreen_tex || !impl_->initialized) {
        return false;
    }
    const auto& surf = it->second;
    out_w = surf.width;
    out_h = surf.height;
    const NSUInteger row_bytes = static_cast<NSUInteger>(out_w) * 4u;
    const NSUInteger total_bytes = row_bytes * static_cast<NSUInteger>(out_h);
    out_rgba.resize(total_bytes);

    @autoreleasepool {
        id<MTLBuffer> staging = [impl_->device newBufferWithLength:total_bytes
                                                           options:MTLResourceStorageModeShared];
        if (!staging) return false;
        id<MTLCommandBuffer> cmd = [impl_->queue commandBuffer];
        id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
        [blit copyFromTexture:surf.offscreen_tex
                  sourceSlice:0
                  sourceLevel:0
                 sourceOrigin:MTLOriginMake(0, 0, 0)
                   sourceSize:MTLSizeMake(static_cast<NSUInteger>(out_w), static_cast<NSUInteger>(out_h), 1)
                     toBuffer:staging
            destinationOffset:0
       destinationBytesPerRow:row_bytes
     destinationBytesPerImage:total_bytes];
        [blit endEncoding];
        [cmd commit];
        [cmd waitUntilCompleted];
        std::memcpy(out_rgba.data(), [staging contents], total_bytes);
        GUIK_OBJC_RELEASE(staging);
    }
    return true;
}

bool GpuSdfRenderer::saveOffscreenPng(SurfaceHandle surface, std::string_view output_path) const {
    std::vector<uint8_t> rgba;
    int32_t w = 0, h = 0;
    if (!readbackOffscreenRgba(surface, rgba, w, h)) return false;
    return OffscreenSdfRenderer::writePngFile(output_path, w, h, rgba);
}

} // namespace gauderio::ui

#endif // defined(__APPLE__)

// gpu:: shader-cache glue for Android: the functions backend.h declares and only the SDK's
// d3d12.cpp defines (excluded from this build). The Android backend is Vulkan through
// vkshader::Compile (native/vk_shader.h), so these re-express the same contract on it:
//  - the key is the SHA-256 hex digest of (source, entry, profile, compiler identity), the same
//    64-hex shape the Windows build's keys have, so the preparation stamp format is unchanged;
//  - the compiler identity is a fixed tag for the pinned glslang (CMakeLists pins 16.0.0) and the
//    vkshader cache version: bump the tag if either changes, which invalidates every key;
//  - the compiled SPIR-V lands in the same on-disk cache the renderer uses (ExeDir()/shadercache),
//    keyed by the first 8 bytes of the digest, so a prepared shader is found again by WarmStamp;
//  - the geometry-shader backend source (PointHlsl, gs_5_0) has no Vulkan stage: the renderer draws
//    points without a geometry shader (native/vulkan.cpp, kPointsSalt), so its job is satisfied with
//    a marker file instead of a module nobody loads;
//  - MsaaSamples is the settings value (the SDK kept it in a backend atomic instead).
//  - the 7 XeGTAO sources come from here, not from sdk/runtime/gpu/gtao.cpp: that file is Windows-only
//    (gtao.h includes <d3d12.h>) and is excluded from this build. GtaoShaderSources() below replicates
//    Gtao::ShaderSources() (gtao.cpp:290) verbatim — same HLSL constants and .inl files — so the
//    preparation stamp still covers the same 7 shaders; only the stamp uses them (the Vulkan backend
//    never runs GTAO, see render_thread.cpp §5.1 and the AmbientOcclusion default no-op).
// The blit/depth HLSL below is copied verbatim from sdk/runtime/gpu/d3d12.cpp: the renderer keeps its
// own copies in native/vulkan.cpp (which have drifted slightly, e.g. no blur fields in its blit), and
// these copies only feed the preparation stamp, never the renderer.
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

#include "app/app.h"
#include "common/darkwatch_sha256.h"
#include "core/log.h"
#include "gpu/backend.h"
#include "gpu/shaders.h"
#include "vk_shader.h"

namespace gpu {

namespace {

// The on-disk cache the renderer uses (native/vulkan.cpp: vkshader::Init(ExeDir()/"shadercache")).
// kCacheVersion must track vkshader's private kCacheVersion in native/vk_shader.cpp (2 today);
// the compiler-identity tag below carries the same version so a bump invalidates every key.
constexpr uint32_t kVkShaderCacheVersion = 2;
std::filesystem::path CacheDir() { return app::ExeDir() / "shadercache"; }
std::once_flag g_init_once;
void EnsureInit() {
    std::call_once(g_init_once, [] { vkshader::Init(CacheDir()); });
}

std::string CompilerIdentity() {
    // Pinned compiler, not the machine: same tag on every phone, new tag on every compiler change.
    static const std::string identity = darkwatch::Sha256Hex("vkshader glslang-16.0.0 cache-v2");
    return identity;
}

// 64-hex key for (source, entry, profile, compiler identity); the first 16 hex digits are the
// uint64 the vkshader disk cache is keyed by.
std::string CacheKey(const std::string& source, const char* entry, const char* profile, uint64_t& hash) {
    std::string material = source;
    material.push_back('\0');
    material += entry;
    material.push_back('\0');
    material += profile;
    material.push_back('\0');
    material += CompilerIdentity();
    const std::string key = darkwatch::Sha256Hex(material);
    hash = 0;
    for (int i = 0; i < 16; ++i) {
        const char c = key[size_t(i)];
        unsigned n = c >= '0' && c <= '9' ? unsigned(c - '0') : unsigned(c - 'a' + 10);
        hash = (hash << 4) | n;
    }
    return key;
}

std::filesystem::path CachePath(uint64_t hash) {
    char name[40];
    std::snprintf(name, sizeof(name), "%016llx_%u.spv", (unsigned long long)hash, kVkShaderCacheVersion);
    return CacheDir() / name;
}

std::filesystem::path MarkerPath(uint64_t hash) {
    char name[40];
    std::snprintf(name, sizeof(name), "%016llx_%u.gs", (unsigned long long)hash, kVkShaderCacheVersion);
    return CacheDir() / name;
}

bool HexKey(const std::string& key, uint64_t& hash) {
    if (key.size() != 64) return false;
    hash = 0;
    for (size_t i = 0; i < key.size(); ++i) {
        const char c = key[i];
        unsigned n = c >= '0' && c <= '9' ? unsigned(c - '0') : c >= 'a' && c <= 'f' ? unsigned(c - 'a' + 10) : 16;
        if (n == 16) return false;
        if (i < 16) hash = (hash << 4) | n;
    }
    return true;
}

// Backend HLSL, verbatim from sdk/runtime/gpu/d3d12.cpp (see the header comment).
const char kBlitHlsl[] = R"HLSL(
cbuffer B : register(b1) { float4 uvrect; float4 opts; float4 blur; float4 blurrect; };
Texture2D img : register(t0);
Texture2D lut : register(t1);
SamplerState ls : register(s0);
SamplerState ps : register(s1);
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o;
    float2 t = float2((id << 1) & 2, id & 2);
    o.p = float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
    o.uv = uvrect.xy + t * uvrect.zw;
    return o;
}
float4 psmain(O i) : SV_Target {
    float4 c = 0;
    bool effect = blur.x > 1 && all(i.uv >= blurrect.xy) && all(i.uv <= blurrect.xy + blurrect.zw);
    int n = blur.x > 1 && !effect ? 1 : max((int)opts.z, 1);
    float2 px = fwidth(i.uv) * (effect ? blur.x : 1);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            float2 uv = i.uv + px * ((float2(x, y) + 0.5) / n - 0.5);
            if (effect) uv = clamp(uv, blurrect.xy, blurrect.xy + blurrect.zw);
            c += img.SampleLevel(ls, uv, 0);
        }
    c /= n * n;
    c.rgb *= opts.w;
    if (opts.x > 0) c.rgb = float3(lut.Sample(ps, float2(c.r, 0.5)).r, lut.Sample(ps, float2(c.g, 0.5)).g, lut.Sample(ps, float2(c.b, 0.5)).b);
    return float4(c.rgb, opts.y > 0 ? c.a : 1);
}
)HLSL";
const char kDepthHlsl[] = R"HLSL(
Texture2D<float> img : register(t0);
SamplerState ps : register(s1);
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.p = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
float psmain(O i) : SV_Depth { return img.SampleLevel(ps, i.uv, 0); }
)HLSL";
const char kDepthMsHlsl[] = R"HLSL(
Texture2DMS<float> img : register(t0);
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.p = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
float psmain(O i, uint sample : SV_SampleIndex) : SV_Depth {
    uint w, h, n; img.GetDimensions(w, h, n);
    return img.Load(min(uint2(i.uv * float2(w, h)), uint2(w-1, h-1)), sample);
}
float resolve(O i) : SV_Target {
    uint w, h, n; img.GetDimensions(w, h, n);
    float d = 1;
    for (uint s = 0; s < n; ++s) d = min(d, img.Load(uint2(i.p.xy), s));
    return d;
}
)HLSL";

// The 7 XeGTAO sources, verbatim from sdk/runtime/gpu/gtao.cpp (Gtao::ShaderSources): that file is
// Windows-only, so the constants live here for the stamp. Only the source text is replicated —
// nothing here touches D3D12.
const char* kGtaoTypes =
#include "gpu/xegtao/types.inl"
;
const char* kGtaoCore =
#include "gpu/xegtao/core.inl"
;
constexpr char kGtaoDeclarations[] = R"(
#define VA_SATURATE saturate
#define XE_GTAO_USE_HALF_FLOAT_PRECISION 0
#define XE_GTAO_FP32_DEPTHS
#define XE_GTAO_GENERATE_NORMALS_INPLACE
)";
constexpr char kGtaoConstants[] = R"(
cbuffer Constants : register(b0) { GTAOConstants gtao; }
cbuffer Region : register(b1) { uint2 origin; uint2 extent; float strength; float3 padding; }
SamplerState pointClamp : register(s0);
)";
constexpr char kGtaoCrop[] = R"(
Texture2D<float> source : register(t0);
RWTexture2D<float> cropped : register(u0);
[numthreads(8,8,1)] void crop(uint2 p : SV_DispatchThreadID) {
    if (all(p < extent)) cropped[p] = source.Load(int3(origin + p, 0));
}
)";
constexpr char kGtaoPrefilter[] = R"(
Texture2D<float> source : register(t0);
RWTexture2D<lpfloat> mip0 : register(u0);
RWTexture2D<lpfloat> mip1 : register(u1);
RWTexture2D<lpfloat> mip2 : register(u2);
RWTexture2D<lpfloat> mip3 : register(u3);
RWTexture2D<lpfloat> mip4 : register(u4);
[numthreads(8,8,1)] void prefilter(uint2 p : SV_DispatchThreadID, uint2 g : SV_GroupThreadID) {
    XeGTAO_PrefilterDepths16x16(p, g, gtao, source, pointClamp, mip0, mip1, mip2, mip3, mip4);
}
)";
constexpr char kGtaoMain[] = R"(
Texture2D<lpfloat> source : register(t0);
RWTexture2D<uint> ao : register(u0);
RWTexture2D<unorm float> edges : register(u1);
[numthreads(8,8,1)] void mainAO(uint2 p : SV_DispatchThreadID) {
    if (any(p >= extent)) return;
    uint index = HilbertIndex(p.x, p.y);
    float2 noise = frac(0.5 + index * float2(0.75487766624669276005, 0.5698402909980532659114));
    XeGTAO_MainPass(p, 4, 4, noise, float3(0,0,0), gtao, source, pointClamp, ao, edges);
}
)";
constexpr char kGtaoDenoise[] = R"(
Texture2D<uint> ao : register(t0);
Texture2D<lpfloat> edges : register(t1);
RWTexture2D<uint> outputAO : register(u0);
[numthreads(8,8,1)] void denoise(uint2 p : SV_DispatchThreadID) {
    if (any(p * uint2(2,1) >= extent)) return;
    XeGTAO_Denoise(p * uint2(2,1), gtao, ao, edges, pointClamp, outputAO, false);
}
[numthreads(8,8,1)] void denoiseLast(uint2 p : SV_DispatchThreadID) {
    if (any(p * uint2(2,1) >= extent)) return;
    XeGTAO_Denoise(p * uint2(2,1), gtao, ao, edges, pointClamp, outputAO, true);
}
)";
constexpr char kGtaoComposite[] = R"(
cbuffer Region : register(b1) { uint2 origin; uint2 extent; float strength; float3 padding; }
Texture2D<uint> ao : register(t0);
Texture2D<float> rawDepth : register(t1);
float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 p = float2((id << 1) & 2, id & 2);
    return float4(p * float2(2,-2) + float2(-1,1), 0, 1);
}
float4 composite(float4 position : SV_Position) : SV_Target {
    int2 p = int2(position.xy) - int2(origin);
    float visibility = ao.Load(int3(p, 0)) / 255.0;
    // Clear sky must remain unchanged even at silhouette edges.
    float factor = rawDepth.Load(int3(p, 0)) >= 0.999999 ? 1.0 : lerp(1.0, saturate(visibility), strength);
    return float4(factor.xxx, 1);
}
)";

std::array<BackendShaderSource, 7> GtaoShaderSources() {
    static const auto sources = [] {
        const std::string base = std::string(kGtaoDeclarations) + kGtaoTypes + kGtaoConstants;
        const std::string core = base + kGtaoCore;
        return std::array<BackendShaderSource, 7>{{
            {base + kGtaoCrop, "crop", "cs_5_0"},
            {core + kGtaoPrefilter, "prefilter", "cs_5_0"},
            {core + kGtaoMain, "mainAO", "cs_5_0"},
            {core + kGtaoDenoise, "denoise", "cs_5_0"},
            {core + kGtaoDenoise, "denoiseLast", "cs_5_0"},
            {kGtaoComposite, "vs", "vs_5_0"},
            {kGtaoComposite, "composite", "ps_5_0"}
        }};
    }();
    return sources;
}

}  // namespace

std::string ShaderCompilerCacheIdentity() { return CompilerIdentity(); }

bool ShaderCacheContains(const std::string& key) {
    uint64_t hash = 0;
    if (!HexKey(key, hash)) return false;
    std::error_code ec;
    return std::filesystem::exists(CachePath(hash), ec) || std::filesystem::exists(MarkerPath(hash), ec);
}

std::array<BackendShaderSource, kBackendShaderCount> BackendShaderSources() {
    // Reuse the renderer's exact source and entry names; both participate in cache identity.
    std::array<BackendShaderSource, kBackendShaderCount> result{{{kBlitHlsl, "vs", "vs_5_0"}, {kBlitHlsl, "psmain", "ps_5_0"},
             {kDepthHlsl, "vs", "vs_5_0"}, {kDepthHlsl, "psmain", "ps_5_0"},
             {kDepthMsHlsl, "vs", "vs_5_0"}, {kDepthMsHlsl, "psmain", "ps_5_0"},
             {kDepthMsHlsl, "resolve", "ps_5_0"}, {PointHlsl(), "main", "gs_5_0"}}};
    size_t index = 8;
    for (const auto& shader : GtaoShaderSources()) result[index++] = {shader.source, shader.entry, shader.profile};
    return result;
}

bool PrepareShaderCache(const std::string& source, const char* profile, std::string& key, const char* entry) {
    key.clear();
    if (source.empty() || !entry || !*entry || !profile || (std::strcmp(profile, "vs_5_0") && std::strcmp(profile, "ps_5_0") &&
        std::strcmp(profile, "gs_5_0") && std::strcmp(profile, "cs_5_0"))) return false;
    uint64_t hash = 0;
    key = CacheKey(source, entry, profile, hash);
    if (ShaderCacheContains(key)) return true;
    EnsureInit();
    if (std::strcmp(profile, "gs_5_0") == 0) {
        // No geometry stage in the Vulkan backend: points are drawn without one. Record the job as
        // satisfied with a marker so the preparation stamp stays complete; nothing ever loads it.
        std::error_code ec;
        std::filesystem::create_directories(CacheDir(), ec);
        std::ofstream marker(MarkerPath(hash), std::ios::binary);
        return bool(marker);
    }
    if (std::strcmp(profile, "cs_5_0") == 0) return false;  // no compute stage on this backend
    std::vector<uint32_t> spirv;
    const auto stage = std::strcmp(profile, "vs_5_0") == 0 ? vkshader::Stage::Vertex : vkshader::Stage::Pixel;
    return vkshader::Compile(source, entry, stage, hash, spirv);
}

bool PrepareVertexShaderCache(const std::vector<uint32_t>& program, uint16_t regs, uint64_t decode, std::string& key) {
    key.clear();
    if (program.empty() || program.size() % 4 || program.size() > 136 * 4) return false;
    return PrepareShaderCache(VertexProgramHlsl(program, regs, decode), "vs_5_0", key);
}

uint32_t MsaaSamples() {
    const uint32_t samples = app::Snapshot().msaa_samples;
    return samples == 2 || samples == 4 ? samples : 1;
}

}  // namespace gpu

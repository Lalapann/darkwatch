#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>

#include <array>
#include <functional>
#include <memory>
#include <string>

namespace gpu {

// Optional, spatial-only Intel XeGTAO. The caller chooses the native world
// boundary; this class never inspects guest state or runs at presentation.
class Gtao {
public:
    struct Shader {
        std::string source;
        const char* entry;
        const char* profile;
    };
    using Compile = std::function<ID3DBlob*(const std::string&, const char*, const char*)>;
    struct Input {
        ID3D12Resource* depth = nullptr; // single sample, NON_PIXEL_SHADER_RESOURCE
        DXGI_FORMAT depth_format = DXGI_FORMAT_UNKNOWN; // shader-readable format
        ID3D12Resource* color = nullptr; // RENDER_TARGET, may be multisampled
        D3D12_CPU_DESCRIPTOR_HANDLE color_view{};
        DXGI_FORMAT color_format = DXGI_FORMAT_UNKNOWN;
        D3D12_RECT viewport{}; // pixel bounds in both input resources
        // Standard centered left-handed Direct3D perspective, row-major.
        // Unsupported off-center/oblique projections safely skip the pass.
        std::array<float, 16> projection{};
    };
    struct Result {
        bool applied = false;
        // Retain until this command list's GPU fence completes. All per-execute
        // resources, descriptors and pipeline objects are protected by it.
        std::shared_ptr<void> lifetime;
#ifndef XBE_RELEASE
        // Borrowed until lifetime expires; only the opt-in frame capture reads
        // these. The raw crop and final visibility are in PIXEL_SHADER_RESOURCE,
        // linear depth is in NON_PIXEL_SHADER_RESOURCE (mip zero is full size).
        struct CaptureImages {
            ID3D12Resource* depth = nullptr;
            ID3D12Resource* linear_depth = nullptr;
            ID3D12Resource* visibility = nullptr;
            std::array<uint32_t, 24> constants{};
        } capture;
#endif
    };

    Gtao();
    ~Gtao();
    Gtao(const Gtao&) = delete;
    Gtao& operator=(const Gtao&) = delete;
    static const std::array<Shader, 7>& ShaderSources();
    Result Execute(ID3D12Device*, ID3D12GraphicsCommandList*, const Input&, const Compile&);
    // Releases idle pooled storage. Submitted work remains owned by its token.
    void Reset();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace gpu

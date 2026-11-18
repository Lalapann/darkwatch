// Android replacement for sdk/runtime/gpu/ext.h — NOT the SDK header.
//
// The SDK's ext.h is the D3D12 renderer's extension interface (gpu::Extension with
// gpu::Target/gpu::Context, ID3D12* everywhere) and cannot compile on Android: there is
// no d3d12.h here, and the Vulkan backend (native/vulkan.cpp) has no extension hook at all.
// This file shadows it: src/ precedes sdk/runtime/ in target_include_directories, so
// #include "gpu/ext.h" resolves here on Android. The Windows build never sees this file.
//
// What it keeps, verbatim in shape: TextureReplacement (the plain-data struct the texture
// replacers pass around) and the portable surface of gpu::Extension that the Darkwatch hooks
// actually use — Shaders(), TextureRevision(), ReplaceTexture() — plus g_extension /
// SetExtension with the SDK's semantics (registering also points g_shader_hooks at the
// extension's shaders; on Android that is &RenderShaders(), already set by InitDirectMouse).
//
// What it deliberately drops: the whole D3D12 half — Target, Context, Bound, Resolve,
// Sampled, the ID3D12* virtuals. Nothing on Android implements or calls them.
//
// Consequence, stated plainly: the HdUi extension (src/game/hd_ui.cpp) still opens and
// verifies hd-ui.pack and still registers itself, but the Vulkan backend never calls
// ReplaceTexture, so HD UI texture replacement is INERT on Android until the renderer
// gains an extension hook — the same standing as AmbientOcclusion (render_thread.cpp §5.1).
// No behaviour is faked: the code is present, registered, and simply never invoked.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "gpu/shaders.h"
#include "gpu/texture.h"

namespace gpu {

// Optional immutable 2D artwork. Guest dimensions and texture coordinates stay
// unchanged; id identifies the replacement pixels across settings revisions.
// (Verbatim from sdk/runtime/gpu/ext.h.)
struct TextureReplacement {
    uint64_t id = 0;
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> bgra;
    std::vector<std::vector<uint8_t>> mips; // Levels after the base image, in order.
};

// The renderer's extension point, portable subset only: the D3D12 Target/Context half of
// sdk/runtime/gpu/ext.h has no Vulkan equivalent and is intentionally absent. A subclass
// only ever gets its Shaders()/TextureRevision()/ReplaceTexture() called on Android —
// and today not even those, since native/vulkan.cpp has no extension hook.
class Extension {
public:
    virtual ~Extension() = default;
    virtual const ShaderHooks* Shaders() const { return nullptr; }
    // Called only after source/layout or this revision changes, never per draw.
    virtual uint64_t TextureRevision() const { return 0; }
    // Source/palette are borrowed for this call; return owned BGRA pixels and a
    // nonzero content identity. False or invalid output keeps the original.
    virtual bool ReplaceTexture(const TextureDesc&, const FormatInfo&, const uint8_t* /*source*/, uint32_t /*bytes*/,
                                const uint32_t* /*palette*/, TextureReplacement&) { return false; }
};

inline std::unique_ptr<Extension> g_extension;

// before the backend is made
inline void SetExtension(std::unique_ptr<Extension> e) {
    g_extension = std::move(e);
    g_shader_hooks = g_extension ? g_extension->Shaders() : nullptr;
}

}  // namespace gpu

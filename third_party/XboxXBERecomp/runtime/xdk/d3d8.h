#pragma once
#include <mutex>

#include "gpu/state.h"

namespace d3d {

gpu::State& State();
std::recursive_mutex& Lock();
void ApplyAmbientOcclusion(const std::array<float, 16>& projection);

}  // namespace d3d

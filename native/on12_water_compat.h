#pragma once
#include <cstddef>
#include <cstdint>
namespace On12WaterCompat {
bool Eligible();
bool Vertex(const void*,std::size_t);
bool Pixel(const void*,std::size_t);
bool ZeroProducts(const void*,std::size_t);
void DeviceReady();
void Converted();
void Observe(bool,const std::uint32_t*,const std::uint32_t*);
// D3D9On12 pipeline-state cache telemetry (query cases 11-13).
void PipelineStates(std::size_t cached,bool created,std::size_t trimmed);
// Effective PSO trim limits and the current graphics command-list id (cases 14-16).
void PipelineLimits(std::uint32_t size,std::uint32_t age,std::uint64_t list);
// Distinct key components of newly created PSOs (cases 17-20): vertex shaders,
// pixel shaders, depth-bias pairs and the remaining packed fixed-function state.
void PipelineKey(const void* vs,const void* ps,int bias,float slope,const void* state,std::size_t bytes);
}

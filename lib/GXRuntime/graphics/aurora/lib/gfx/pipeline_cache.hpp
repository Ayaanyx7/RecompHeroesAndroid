#pragma once

#include "common.hpp"

#include <functional>

namespace aurora::gfx::clear {
struct PipelineConfig;
} // namespace aurora::gfx::clear

namespace aurora::gx {
struct PipelineConfig;
} // namespace aurora::gx

namespace aurora::rmlui {
struct PipelineConfig;
} // namespace aurora::rmlui

namespace aurora::gfx {

using NewPipelineCallback = std::function<wgpu::RenderPipeline()>;
// Starts a parallel (Dawn async) compile; calls the argument once with the result, from any thread.
using NewPipelineAsyncCallback = std::function<void(std::function<void(wgpu::RenderPipeline)>)>;

void initialize_pipeline_cache();
void shutdown_pipeline_cache();
void begin_pipeline_frame();
void end_pipeline_frame();

template <typename Config>
PipelineRef find_pipeline(ShaderType type, const Config& config, NewPipelineCallback&& cb);

bool get_pipeline(PipelineRef ref, wgpu::RenderPipeline& pipeline);

// GXCore: like find_pipeline, but the pipeline thread may compile it in parallel via acb.
template <typename Config>
PipelineRef find_pipeline_async(ShaderType type, const Config& config, NewPipelineCallback&& cb,
                                NewPipelineAsyncCallback&& acb);

// Allocation-free hit path: returns true (and the ref) when the pipeline is
// already built, so callers can skip constructing the creation callback.
template <typename Config>
bool find_ready_pipeline(ShaderType type, const Config& config, PipelineRef& out);

// True when ref's pipeline is built and usable (not pending, not rejected by the backend).
bool pipeline_ready(PipelineRef ref);

// GXCore ubershader pipelines: queued ahead of every other compile and never persisted (a few
// dozen, derived from the specific pipelines' fixed state). No-op when known already.
template <typename Config>
PipelineRef request_pipeline_first(ShaderType type, const Config& config, NewPipelineCallback&& cb,
                                   NewPipelineAsyncCallback&& acb);

} // namespace aurora::gfx

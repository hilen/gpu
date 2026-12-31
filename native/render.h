#pragma once
#ifdef HILEN_GPU_DAWN
#include <webgpu/webgpu.h>
#else
#include <webgpu/wgpu.h>
#endif
#include <stdatomic.h>
#include <stdbool.h>
#include "hilen_gpu.h"

typedef struct DeviceState {
    WGPUInstance instance;
    WGPUAdapter adapter;
    WGPUDevice device;
    WGPUQueue queue;
    atomic_uint refs;
    atomic_int status;
    char failure[2048];
} DeviceState;

typedef struct PipelineState {
    DeviceState* owner;
    WGPURenderPipeline pipeline;
} PipelineState;

HlSurface hl_gpu_attach(DeviceState* state, HlWindow target, const WGPUSurfaceDescriptor* desc);

typedef struct SurfaceState {
    DeviceState* owner;
    HlWindow window;
    WGPUSurface surface;
    WGPUTextureFormat format;
    WGPUTexture frame;
    bool direct_upload;
    WGPUTexture texture;
    int width, height;
    PipelineState* blit;
    WGPUTexture upload;
    WGPUBindGroup binding;
} SurfaceState;

bool hl_gpu_fail(const char* reason);
int hl_gpu_acquire(SurfaceState* state, WGPUTexture* texture, int width, int height);
int hl_gpu_present(SurfaceState* state, WGPUTexture texture, bool ok);

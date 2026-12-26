#include "render.h"
#include "hilen_gpu.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef HILEN_GPU_DAWN
#include <time.h>
#endif

static void mapped(WGPUMapAsyncStatus status, WGPUStringView message, void *data, void *unused) {
    atomic_int *ready = data;
    *ready = status == WGPUMapAsyncStatus_Success ? 1 : -1;
}

static const uint8_t *read_pixels(DeviceState *state, SurfaceState *surface) {
    WGPUExtent3D extent = {256, 256, 1};
    WGPUBufferDescriptor buffer = WGPU_BUFFER_DESCRIPTOR_INIT;
    buffer.size = 256 * 256 * 4;
    buffer.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst;
    WGPUBuffer output = wgpuDeviceCreateBuffer(state->device, &buffer);
    WGPUTexelCopyTextureInfo src = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    src.texture = surface->texture;
    WGPUTexelCopyBufferInfo dst = WGPU_TEXEL_COPY_BUFFER_INFO_INIT;
    dst.buffer = output;
    dst.layout.bytesPerRow = 256 * 4;
    WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(state->device, NULL);
    wgpuCommandEncoderCopyTextureToBuffer(encoder, &src, &dst, &extent);
    WGPUCommandBuffer commands = wgpuCommandEncoderFinish(encoder, NULL);
    wgpuQueueSubmit(state->queue, 1, &commands);
    atomic_int ready = 0;
    WGPUBufferMapCallbackInfo info = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
#ifdef HILEN_GPU_DAWN
    info.mode = WGPUCallbackMode_AllowProcessEvents;
#else
    info.mode = WGPUCallbackMode_AllowSpontaneous;
#endif
    info.callback = mapped;
    info.userdata1 = &ready;
    wgpuBufferMapAsync(output, WGPUMapMode_Read, 0, buffer.size, info);
#ifdef HILEN_GPU_DAWN
    for (int i = 0; i < 5000 && !ready; i++) {
        wgpuInstanceProcessEvents(state->instance);
        if (!ready) nanosleep(&(struct timespec){.tv_nsec = 1000000}, NULL);
    }
#else
    wgpuDevicePoll(state->device, true, NULL);
#endif
    assert(ready == 1);
    const uint8_t *pixels = wgpuBufferGetConstMappedRange(output, 0, buffer.size);
    assert(pixels);
    static uint8_t copy[256 * 256 * 4];
    memcpy(copy, pixels, sizeof copy);
    wgpuBufferUnmap(output);
    wgpuBufferRelease(output);
    wgpuCommandBufferRelease(commands);
    wgpuCommandEncoderRelease(encoder);
    return copy;
}

int main(void) {
    char source[8192];
    size_t size = fread(source, 1, sizeof(source) - 1, stdin);
    assert(size && feof(stdin));
    source[size] = 0;
    DeviceState *state = hl_gpu_request();
    assert(state);
    int status = 0;
    for (int i = 0; i < 1000000 && status == 0; i++) status = hl_gpu_ready(state);
    if (status != 1) {
        fprintf(stderr, "%s\n", hl_gpu_error());
        return 1;
    }
    WGPUAdapterInfo info = WGPU_ADAPTER_INFO_INIT;
    assert(wgpuAdapterGetInfo(state->adapter, &info) == WGPUStatus_Success);
    printf("adapter %.*s\n", (int)info.device.length, info.device.data);
#ifdef __APPLE__
    assert(info.backendType == WGPUBackendType_Metal);
#endif
    if (getenv("HILEN_REQUIRE_HARDWARE")) {
        assert(info.adapterType == WGPUAdapterType_DiscreteGPU || info.adapterType == WGPUAdapterType_IntegratedGPU);
    }
    wgpuAdapterInfoFreeMembers(info);
    PipelineState *pipeline = hl_gpu_pipeline(state, source);
    if (!pipeline) {
        fprintf(stderr, "%s\n", hl_gpu_error());
        return 1;
    }
    hl_gpu_drop(state);
    SurfaceState *surface = hl_gpu_offscreen(state, 256, 256);
    assert(surface && hl_gpu_draw(surface, pipeline, 3) == 1);
    const uint8_t *pixels = read_pixels(state, surface);
    const uint8_t *center = pixels + 4 * (128 * 256 + 128);
    printf("center rgb %u %u %u, corner rgb %u %u %u\n", center[2], center[1], center[0], pixels[2], pixels[1], pixels[0]);
    assert(pixels[0] == 13 && pixels[1] == 5 && pixels[2] == 3 && pixels[3] == 255);
    assert(center[0] > 140 && center[1] > 140 && center[2] > 100 && center[3] == 255);
    static uint8_t image[256][256][4];
    image[0][0][2] = 201;
    image[255][255][0] = 73;
    assert(hl_gpu_present_bgra(surface, image[0][0], sizeof image, 256, 256) == 1);
    pixels = read_pixels(state, surface);
    assert(memcmp(pixels, image, sizeof image) == 0);
    static uint8_t padded[256][256 * 4 + 16];
    for (size_t i = 0; i < 256; i++) {
        memcpy(padded[i], image[i], sizeof image[i]);
        memset(padded[i] + sizeof image[i], 255, 16);
    }
    size_t count = sizeof padded - 16;
    assert(!hl_gpu_present_bgra_rows(surface, padded[0], count - 1, 256, 256, sizeof padded[0]));
    assert(hl_gpu_present_bgra_rows(surface, padded[0], count, 256, 256, sizeof padded[0]) == HL_FRAME_PRESENTED);
    pixels = read_pixels(state, surface);
    assert(memcmp(pixels, image, sizeof image) == 0);
    wgpuDeviceDestroy(state->device);
    assert(!hl_gpu_offscreen(state, 16, 16));
    assert(hl_gpu_ready(state) == -1);
    assert(strstr(hl_gpu_error(), "Parent device is lost") || !strcmp(hl_gpu_error(), "graphics device lost"));
    assert(!hl_gpu_draw(surface, pipeline, 3));
    assert(!hl_gpu_present_bgra(surface, image[0][0], sizeof image, 256, 256));
    hl_gpu_surface_drop(surface);
    hl_gpu_pipeline_drop(pipeline);
    return 0;
}

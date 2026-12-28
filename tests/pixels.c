#include "render.h"
#include "hilen_gpu.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const uint8_t* read_pixels(SurfaceState* surface) {
    static uint8_t pixels[256 * 256 * 4];
    assert(hl_gpu_read_bgra(surface, pixels, sizeof pixels));
    return pixels;
}

static void check_paint(DeviceState* state, SurfaceState* surface) {
    HlPaint paint = hl_gpu_paint_new(state);
    assert(paint);
    HlTexture mask = hl_gpu_texture_new(paint, HL_TEXTURE_MASK, 2, 1);
    assert(mask);
    const uint8_t coverage[] = {128, 255};
    assert(!hl_gpu_texture_write(mask, 1, 0, 2, 1, coverage, sizeof coverage));
    assert(hl_gpu_texture_write(mask, 0, 0, 2, 1, coverage, sizeof coverage));
    const HlPaintVertex vertices[] = {
        {0, 0, 0, 0, 0, 0, 1, 1}, {256, 0, 0, 0, 0, 0, 1, 1}, {0, 256, 0, 0, 0, 0, 1, 1},
        {256, 0, 0, 0, 0, 0, 1, 1}, {256, 256, 0, 0, 0, 0, 1, 1}, {0, 256, 0, 0, 0, 0, 1, 1},
        {20, 20, 0, 0.5, 1, 0, 0, 1}, {22, 20, 1, 0.5, 1, 0, 0, 1}, {20, 40, 0, 0.5, 1, 0, 0, 1},
        {22, 20, 1, 0.5, 1, 0, 0, 1}, {22, 40, 1, 0.5, 1, 0, 0, 1}, {20, 40, 0, 0.5, 1, 0, 0, 1},
    };
    const HlPaintDraw draws[] = {
        {.first = 0, .count = 6, .width = 256, .height = 256},
        {.texture = mask, .first = 6, .count = 6, .x = 20, .y = 24, .width = 2, .height = 10},
    };
    size_t count = sizeof vertices / sizeof vertices[0];
    assert(hl_gpu_paint(paint, surface, 256, 256, vertices, count, draws, 2) == HL_FRAME_PRESENTED);
    const uint8_t* pixels = read_pixels(surface);
    const uint8_t blue[] = {255, 0, 0, 255};
    const uint8_t purple[] = {127, 0, 128, 255};
    const uint8_t red[] = {0, 0, 255, 255};
    assert(memcmp(pixels + (23 * 256 + 21) * 4, blue, 4) == 0);
    assert(memcmp(pixels + (24 * 256 + 20) * 4, purple, 4) == 0);
    assert(memcmp(pixels + (24 * 256 + 21) * 4, red, 4) == 0);
    assert(memcmp(pixels + (34 * 256 + 21) * 4, blue, 4) == 0);
    assert(hl_gpu_paint(paint, surface, 256, 256, vertices, count, draws, 1) == HL_FRAME_PRESENTED);
    pixels = read_pixels(surface);
    assert(memcmp(pixels + (24 * 256 + 21) * 4, blue, 4) == 0);
    const HlPaintDraw clipped[] = {
        {.first = 6, .count = 6, .width = 256, .height = 256, .mode = HL_PAINT_CLIP_PUSH},
        {.first = 0, .count = 6, .width = 256, .height = 256, .stencil = 1},
        {.first = 6, .count = 6, .width = 256, .height = 256, .stencil = 1, .mode = HL_PAINT_CLIP_POP},
        {.first = 6, .count = 6, .x = 21, .y = 23, .width = 1, .height = 18},
    };
    assert(hl_gpu_paint(paint, surface, 256, 256, vertices, count, clipped, 4) == HL_FRAME_PRESENTED);
    pixels = read_pixels(surface);
    const uint8_t clear[] = {0, 0, 0, 0};
    assert(memcmp(pixels + (24 * 256 + 19) * 4, clear, 4) == 0);
    assert(memcmp(pixels + (24 * 256 + 20) * 4, blue, 4) == 0);
    assert(memcmp(pixels + (24 * 256 + 21) * 4, red, 4) == 0);
    HlPaintVertex effects[6];
    memcpy(effects, vertices, sizeof effects);
    for (size_t i = 0; i < 6; i++) effects[i].u = effects[i].x / 256;
    const HlPaintDraw gradient = {
        .count = 6, .width = 256, .height = 256, .mode = HL_PAINT_GRADIENT,
        .effect = {1, 0, 0, 1},
    };
    assert(hl_gpu_paint(paint, surface, 256, 256, effects, 6, &gradient, 1) == HL_FRAME_PRESENTED);
    pixels = read_pixels(surface);
    const uint8_t* left = pixels + (128 * 256 + 4) * 4;
    const uint8_t* right = pixels + (128 * 256 + 251) * 4;
    assert(left[0] > 245 && left[2] < 10 && right[0] < 10 && right[2] > 245);
    for (size_t i = 0; i < 6; i++) {
        effects[i].u = effects[i].x - 128;
        effects[i].v = effects[i].y - 128;
    }
    const HlPaintDraw shadow = {
        .count = 6, .width = 256, .height = 256, .mode = HL_PAINT_SHADOW,
        .effect = {16, 16, 3, 8},
    };
    assert(hl_gpu_paint(paint, surface, 256, 256, effects, 6, &shadow, 1) == HL_FRAME_PRESENTED);
    pixels = read_pixels(surface);
    assert(pixels[(128 * 256 + 128) * 4 + 3] == 0);
    assert(pixels[(128 * 256 + 146) * 4 + 3] > 25);
    assert(pixels[(128 * 256 + 154) * 4 + 3] == 0);
    hl_gpu_texture_drop(mask);
    hl_gpu_paint_drop(paint);
}

int main(void) {
    char source[8192];
    size_t size = fread(source, 1, sizeof(source) - 1, stdin);
    assert(size && feof(stdin));
    source[size] = 0;
    DeviceState* state = hl_gpu_request();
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
    PipelineState* pipeline = hl_gpu_pipeline(state, source);
    if (!pipeline) {
        fprintf(stderr, "%s\n", hl_gpu_error());
        return 1;
    }
    hl_gpu_drop(state);
    SurfaceState* surface = hl_gpu_offscreen(state, 256, 256);
    assert(surface && hl_gpu_draw(surface, pipeline, 3) == 1);
    const uint8_t* pixels = read_pixels(surface);
    const uint8_t* center = pixels + 4 * (128 * 256 + 128);
    printf("center rgb %u %u %u, corner rgb %u %u %u\n", center[2], center[1], center[0], pixels[2], pixels[1], pixels[0]);
    assert(pixels[0] == 13 && pixels[1] == 5 && pixels[2] == 3 && pixels[3] == 255);
    assert(center[0] > 140 && center[1] > 140 && center[2] > 100 && center[3] == 255);
    static uint8_t image[256][256][4];
    image[0][0][2] = 201;
    image[255][255][0] = 73;
    assert(hl_gpu_present_bgra(surface, image[0][0], sizeof image, 256, 256) == 1);
    pixels = read_pixels(surface);
    assert(memcmp(pixels, image, sizeof image) == 0);
    static uint8_t padded[256][256 * 4 + 16];
    for (size_t i = 0; i < 256; i++) {
        memcpy(padded[i], image[i], sizeof image[i]);
        memset(padded[i] + sizeof image[i], 255, 16);
    }
    size_t count = sizeof padded - 16;
    assert(!hl_gpu_present_bgra_rows(surface, padded[0], count - 1, 256, 256, sizeof padded[0]));
    assert(hl_gpu_present_bgra_rows(surface, padded[0], count, 256, 256, sizeof padded[0]) == HL_FRAME_PRESENTED);
    pixels = read_pixels(surface);
    assert(memcmp(pixels, image, sizeof image) == 0);
    check_paint(state, surface);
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

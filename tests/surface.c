#include "render.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static void check(int ok) {
    if (!ok) {
        fprintf(stderr, "gpu: %s, window: %s\n", hl_gpu_error(), hl_window_error());
        exit(1);
    }
}

static void frame(SurfaceState* surface, HlPipeline pipeline, int old_width, int old_height) {
    time_t start = time(NULL);
    for (;;) {
        check(time(NULL) - start < 10);
        check(hl_window_poll(surface->window) != 3);
        int width, height;
        check(hl_window_pixels(surface->window, &width, &height));
        if (width <= 0 || height <= 0 || width == old_width || height == old_height) continue;
        int status = hl_gpu_draw(surface, pipeline, 3);
        check(status);
        if (status == HL_FRAME_RETRY || status == HL_FRAME_RESIZED) continue;
        check(status == HL_FRAME_PRESENTED);
        size_t bytes = (size_t)width * height * 4;
        uint8_t* image = calloc(1, bytes);
        check(image != NULL);
        status = hl_gpu_present_bgra(surface, image, bytes, width, height);
        free(image);
        check(status);
        if (status == HL_FRAME_RETRY || status == HL_FRAME_RESIZED) continue;
        check(status == HL_FRAME_PRESENTED);
        printf("presented triangle and image at %d x %d\n", width, height);
        return;
    }
}

int main(void) {
    char source[8192];
    size_t size = fread(source, 1, sizeof(source) - 1, stdin);
    if (!size || !feof(stdin)) return 1;
    source[size] = 0;
    for (int cycle = 0; cycle < 2; cycle++) {
        HlWindow window = hl_window_open("Surface test", 320, 240, false);
        check(window != NULL);
        DeviceState* device = hl_gpu_request();
        check(device != NULL);
        time_t start = time(NULL);
        int status;
        while ((status = hl_gpu_ready(device)) == 0) check(time(NULL) - start < 10);
        check(status == 1);
        WGPUAdapterInfo info = WGPU_ADAPTER_INFO_INIT;
        check(wgpuAdapterGetInfo(device->adapter, &info) == WGPUStatus_Success);
        printf("adapter %.*s, backend %u\n", (int)info.device.length, info.device.data, (unsigned)info.backendType);
        wgpuAdapterInfoFreeMembers(info);
        HlPipeline pipeline = hl_gpu_pipeline(device, source);
        check(pipeline != NULL);
        SurfaceState* surface = hl_gpu_surface(device, window);
        check(surface != NULL);
        hl_window_drop(window);
        frame(surface, pipeline, 0, 0);
        int width, height;
        check(hl_window_pixels(window, &width, &height));
        check(hl_window_resize(window, 481, 321));
        frame(surface, pipeline, width, height);
        size_t bytes = (size_t)width * height * 4;
        uint8_t* stale = calloc(1, bytes);
        check(stale != NULL);
        check(hl_gpu_present_bgra(surface, stale, bytes, width, height) == HL_FRAME_RESIZED);
        free(stale);
        hl_gpu_pipeline_drop(pipeline);
        hl_gpu_surface_drop(surface);
        check(device->refs == 1);
        hl_gpu_drop(device);
    }
    return 0;
}

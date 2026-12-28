#import <QuartzCore/CAMetalLayer.h>
#include "render.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    @autoreleasepool {
        char source[8192];
        size_t size = fread(source, 1, sizeof(source) - 1, stdin);
        assert(size && feof(stdin));
        source[size] = 0;
        HlWindow window = hl_window_open("Layer test", 320, 240, false);
        assert(window);
        DeviceState* device = hl_gpu_request();
        assert(device);
        for (int i = 0; i < 1000000 && hl_gpu_ready(device) == 0; i++) {}
        assert(hl_gpu_ready(device) == 1);
        CAMetalLayer* layer = [CAMetalLayer layer];
        WGPUSurfaceSourceMetalLayer metal = WGPU_SURFACE_SOURCE_METAL_LAYER_INIT;
        metal.layer = (__bridge void*)layer;
        WGPUSurfaceDescriptor desc = WGPU_SURFACE_DESCRIPTOR_INIT;
        desc.nextInChain = &metal.chain;
        HlSurface surface = hl_gpu_attach(device, window, &desc);
        HlPipeline pipeline = hl_gpu_pipeline(device, source);
        assert(surface && pipeline);
        hl_gpu_drop(device);
        assert(!hl_gpu_draw(surface, pipeline, 0));
        assert(hl_gpu_draw(surface, pipeline, 3) == 1);
        assert(layer.drawableSize.width == 320 && layer.drawableSize.height == 240);
        assert(hl_window_resize(window, 480, 320));
        hl_window_drop(window);
        assert(hl_gpu_draw(surface, pipeline, 3) == 1);
        assert(layer.drawableSize.width == 480 && layer.drawableSize.height == 320);
        static uint8_t pixels[320][480][4];
        assert(hl_gpu_write_offscreen_bgra_rows(surface, pixels[0][0], sizeof pixels, 480, 320, sizeof pixels[0]) == HL_FRAME_ERROR);
        assert(hl_gpu_present_bgra(surface, pixels[0][0], 4, 480, 320) == 0);
        assert(hl_gpu_present_bgra(surface, pixels[0][0], 320 * 320 * 4, 320, 320) == HL_FRAME_RESIZED);
        int status = hl_gpu_present_bgra(surface, pixels[0][0], sizeof pixels, 480, 320);
        if (!status) fprintf(stderr, "%s\n", hl_gpu_error());
        assert(status == 1);
        hl_gpu_surface_drop(surface);
        hl_gpu_pipeline_drop(pipeline);
        puts("Metal presentation and resize passed");
    }
}

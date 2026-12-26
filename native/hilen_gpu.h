#ifndef HILEN_GPU_H
#define HILEN_GPU_H
#include <hilen_window.h>
#include <stddef.h>

typedef void *HlDevice;
typedef void *HlPipeline;
typedef void *HlSurface;
typedef enum HlFrameStatus {
    HL_FRAME_ERROR = 0,
    HL_FRAME_PRESENTED = 1,
    HL_FRAME_RETRY = 2,
    HL_FRAME_RESIZED = 3,
    HL_FRAME_HIDDEN = 4,
} HlFrameStatus;

const char *hl_gpu_error(void);
HlDevice hl_gpu_request(void);
int32_t hl_gpu_ready(HlDevice handle);
void hl_gpu_drop(HlDevice handle);
HlSurface hl_gpu_surface(HlDevice handle, HlWindow target);
HlSurface hl_gpu_offscreen(HlDevice handle, int32_t width, int32_t height);
void hl_gpu_surface_drop(HlSurface handle);
HlPipeline hl_gpu_pipeline(HlDevice handle, const char *source);
void hl_gpu_pipeline_drop(HlPipeline handle);
int32_t hl_gpu_present_bgra(HlSurface handle, const uint8_t *pixels, size_t count, int32_t w, int32_t h);
int32_t hl_gpu_present_bgra_rows(HlSurface handle, const uint8_t *pixels, size_t count, int32_t w, int32_t h, size_t stride);
int32_t hl_gpu_draw(HlSurface handle, HlPipeline pipeline, int32_t vertices);
#endif

#ifndef HILEN_GPU_H
#define HILEN_GPU_H
#include <hilen_window.h>
#include <stddef.h>

typedef void* HlDevice;
typedef void* HlPipeline;
typedef void* HlSurface;
typedef void* HlPaint;
typedef void* HlTexture;

typedef enum HlTextureFormat {
    HL_TEXTURE_RGBA,
    HL_TEXTURE_MASK,
} HlTextureFormat;

typedef struct HlPaintVertex {
    float x, y;
    float u, v;
    float r, g, b, a;
} HlPaintVertex;

typedef enum HlPaintMode {
    HL_PAINT_COLOR,
    HL_PAINT_CLIP_PUSH,
    HL_PAINT_CLIP_POP,
    HL_PAINT_GRADIENT,
    HL_PAINT_SHADOW,
    HL_PAINT_RGBA_CUT,
    HL_PAINT_MASK_CUT,
} HlPaintMode;

typedef struct HlPaintDraw {
    HlTexture texture;
    uint32_t first, count;
    uint32_t x, y, width, height;
    uint32_t stencil;
    HlPaintMode mode;
    float effect[8];
} HlPaintDraw;
typedef enum HlFrameStatus {
    HL_FRAME_ERROR = 0,
    HL_FRAME_PRESENTED = 1,
    HL_FRAME_RETRY = 2,
    HL_FRAME_RESIZED = 3,
    HL_FRAME_HIDDEN = 4,
} HlFrameStatus;

const char* hl_gpu_error(void);
HlDevice hl_gpu_request(void);
int32_t hl_gpu_ready(HlDevice handle);
void hl_gpu_drop(HlDevice handle);
HlSurface hl_gpu_surface(HlDevice handle, HlWindow target);
HlSurface hl_gpu_offscreen(HlDevice handle, int32_t width, int32_t height);
void hl_gpu_surface_drop(HlSurface handle);
HlDevice hl_gpu_surface_device(HlSurface handle);
HlPipeline hl_gpu_pipeline(HlDevice handle, const char* source);
void hl_gpu_pipeline_drop(HlPipeline handle);
int32_t hl_gpu_present_bgra(HlSurface handle, const uint8_t* pixels, size_t count, int32_t w, int32_t h);
int32_t hl_gpu_present_bgra_rows(HlSurface handle, const uint8_t* pixels, size_t count, int32_t w, int32_t h, size_t stride);
int32_t hl_gpu_write_offscreen_bgra_rows(HlSurface handle, const uint8_t* pixels, size_t count,
                                        int32_t w, int32_t h, size_t stride);
int32_t hl_gpu_draw(HlSurface handle, HlPipeline pipeline, int32_t vertices);
bool hl_gpu_read_bgra(HlSurface surface, uint8_t* pixels, size_t count);
HlPaint hl_gpu_paint_new(HlDevice device);
HlPaint hl_gpu_paint_new_samples(HlDevice device, uint32_t samples);
void hl_gpu_paint_drop(HlPaint paint);
HlTexture hl_gpu_texture_new(HlPaint paint, HlTextureFormat format, uint32_t width, uint32_t height);
void hl_gpu_texture_drop(HlTexture texture);
bool hl_gpu_texture_write(HlTexture texture, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                          const uint8_t* bytes, size_t count);
int32_t hl_gpu_paint(HlPaint paint, HlSurface surface, uint32_t width, uint32_t height,
                     const HlPaintVertex* vertices, size_t vertex_count,
                     const HlPaintDraw* draws, size_t draw_count);
#endif

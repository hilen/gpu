#pragma once
#include "hilen_gpu.h"
#include "draw.h"
typedef void* HlDrawList;
HlDrawList hl_paint_new(HlDevice device);
HlDrawList hl_paint_new_samples(HlDevice device, uint32_t samples);
void hl_paint_drop(HlDrawList list);
bool hl_paint_begin(HlDrawList list, int32_t width, int32_t height, float w, float h);
void hl_paint_translate(HlDrawList list, float x, float y);
void hl_paint_scale(HlDrawList list, float scale);
void hl_paint_clip(HlDrawList list, float x, float y, float w, float h);
void hl_paint_opacity(HlDrawList list, float alpha);
void hl_paint_exclude_shadow(HlDrawList list, float x, float y, float w, float h,
                               float radius, float blur, float alpha);
void hl_paint_restore(HlDrawList list);
void hl_paint_require_software(HlDrawList list);
float hl_paint_origin(HlDrawList list, bool vertical);
float hl_paint_density(HlDrawList list);
void hl_paint_fill(HlDrawList list, float w, float h, float r, float g, float b, float a);
void hl_paint_shape(HlDrawList list, float w, float h, float tl, float tr, float bl, float br,
                      float border, float r, float g, float b, float a);
void hl_paint_gradient(HlDrawList list, float w, float h, float r, float g, float b, float a,
                         float r2, float g2, float b2, float a2, float angle, bool radial,
                         float x, float y, float stop);
void hl_paint_shadow(HlDrawList list, float w, float h, float radius, float dx, float dy, float blur,
                       float r, float g, float b, float alpha);
void hl_paint_image(HlDrawList list, HlImage image, float w, float h, bool flip_x, bool flip_y, int32_t tint);
int32_t hl_paint_present(HlDrawList list, HlSurface surface);
const char* hl_paint_error(HlDrawList list);
void hl_paint_segment(HlDrawList list, float x, float y, float u, float v, float width, int32_t cap,
                      float r, float g, float b, float a);

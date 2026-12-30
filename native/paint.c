#include "render.h"
#include <stdlib.h>
#include <string.h>

typedef struct PaintTexture {
    DeviceState* device;
    WGPUTexture texture;
    WGPUBindGroup binding;
    HlTextureFormat format;
    uint32_t width, height;
} PaintTexture;

typedef struct PaintRenderer {
    DeviceState* device;
    WGPUBindGroupLayout texture_layout;
    WGPUBindGroupLayout effect_layout;
    WGPUSampler sampler;
    WGPUBuffer viewport;
    WGPUBindGroup viewport_binding;
    WGPURenderPipeline rgba, mask, clip_push, clip_pop;
    WGPURenderPipeline gradient, shadow, rgba_cut, mask_cut;
    WGPUTexture stencil;
    WGPUTexture multisampled_color;
    uint32_t samples;
    WGPUBuffer vertices;
    uint64_t vertex_capacity;
    WGPUBuffer effects;
    WGPUBindGroup effect_binding;
    uint8_t* effect_data;
    uint64_t effect_capacity;
    WGPULimits limits;
    PaintTexture* white;
} PaintRenderer;

static const char paint_shader[] =
    "struct Vertex {"
    " @builtin(position) position: vec4f,"
    " @location(0) uv: vec2f, @location(1) tint: vec4f,"
    "};"
    "@group(0) @binding(0) var<uniform> viewport: vec4f;"
    "@group(1) @binding(0) var image: texture_2d<f32>;"
    "@group(1) @binding(1) var linear_sampler: sampler;"
    "struct Effect { first: vec4f, second: vec4f };"
    "@group(2) @binding(0) var<uniform> effect: Effect;"
    "@vertex fn vertex(@location(0) p: vec2f, @location(1) uv: vec2f,"
    " @location(2) tint: vec4f) -> Vertex {"
    " let clip = p * viewport.xy + vec2f(-1, 1);"
    " return Vertex(vec4f(clip, 0, 1), uv, tint);"
    "}"
    "@fragment fn rgba(v: Vertex) -> @location(0) vec4f {"
    " let color = textureSample(image, linear_sampler, v.uv) * v.tint;"
    " return vec4f(color.rgb * color.a, color.a);"
    "}"
    "@fragment fn mask(v: Vertex) -> @location(0) vec4f {"
    " let alpha = textureSample(image, linear_sampler, v.uv).r * v.tint.a;"
    " return vec4f(v.tint.rgb * alpha, alpha);"
    "}"
    "@fragment fn gradient(v: Vertex) -> @location(0) vec4f {"
    " let t = clamp(select(v.uv.x, length(v.uv), effect.second.x > 0), 0, 1);"
    " let c = mix(v.tint, effect.first, t);"
    " return vec4f(c.rgb * c.a, c.a);"
    "}"
    "fn box_distance(p: vec2f, half_extent: vec2f, radius: f32) -> f32 {"
    " let q = abs(p) - half_extent + radius;"
    " return length(max(q, vec2f(0))) + min(max(q.x, q.y), 0) - radius;"
    "}"
    "@fragment fn shadow(v: Vertex) -> @location(0) vec4f {"
    " let half_extent = effect.first.xy;"
    " let radius = effect.first.z;"
    " let blur = effect.first.w;"
    " if box_distance(v.uv + effect.second.xy, half_extent, radius) <= 0 { discard; }"
    " let d = box_distance(v.uv, half_extent, radius);"
    " let t = clamp((blur - d) / (2 * blur), 0, 1);"
    " let a = v.tint.a * t * t * (3 - 2 * t);"
    " return vec4f(v.tint.rgb * a, a);"
    "}"
    "fn inside_cut(p: vec2f) -> bool {"
    " return box_distance(p - effect.first.xy, effect.first.zw, effect.second.x) <= 0;"
    "}"
    "@fragment fn rgba_cut(v: Vertex) -> @location(0) vec4f {"
    " let color = textureSample(image, linear_sampler, v.uv) * v.tint;"
    " if inside_cut(v.position.xy) { discard; }"
    " return vec4f(color.rgb * color.a, color.a);"
    "}"
    "@fragment fn mask_cut(v: Vertex) -> @location(0) vec4f {"
    " let alpha = textureSample(image, linear_sampler, v.uv).r * v.tint.a;"
    " if inside_cut(v.position.xy) { discard; }"
    " return vec4f(v.tint.rgb * alpha, alpha);"
    "}";

static WGPURenderPipeline paint_pipeline(PaintRenderer* paint, WGPUShaderModule shader,
                                         WGPUPipelineLayout layout, const char* entry, HlPaintMode mode) {
    WGPUVertexAttribute attributes[] = {
        {.format = WGPUVertexFormat_Float32x2, .offset = offsetof(HlPaintVertex, x), .shaderLocation = 0},
        {.format = WGPUVertexFormat_Float32x2, .offset = offsetof(HlPaintVertex, u), .shaderLocation = 1},
        {.format = WGPUVertexFormat_Float32x4, .offset = offsetof(HlPaintVertex, r), .shaderLocation = 2},
    };
    WGPUVertexBufferLayout vertices = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
    vertices.arrayStride = sizeof(HlPaintVertex);
    vertices.attributeCount = sizeof attributes / sizeof attributes[0];
    vertices.attributes = attributes;
    WGPUBlendComponent over = {
        .operation = WGPUBlendOperation_Add,
        .srcFactor = WGPUBlendFactor_One,
        .dstFactor = WGPUBlendFactor_OneMinusSrcAlpha,
    };
    WGPUBlendState blend = {.color = over, .alpha = over};
    WGPUColorTargetState target = WGPU_COLOR_TARGET_STATE_INIT;
    target.format = WGPUTextureFormat_BGRA8Unorm;
    target.blend = &blend;
    if (mode == HL_PAINT_CLIP_PUSH || mode == HL_PAINT_CLIP_POP)
        target.writeMask = WGPUColorWriteMask_None;
    WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
    fragment.module = shader;
    fragment.entryPoint = (WGPUStringView){entry, WGPU_STRLEN};
    fragment.targetCount = 1;
    fragment.targets = &target;
    WGPURenderPipelineDescriptor config = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    config.layout = layout;
    config.vertex.module = shader;
    config.vertex.entryPoint = (WGPUStringView){"vertex", WGPU_STRLEN};
    config.vertex.bufferCount = 1;
    config.vertex.buffers = &vertices;
    config.fragment = &fragment;
    config.multisample.count = paint->samples;
    WGPUDepthStencilState stencil = WGPU_DEPTH_STENCIL_STATE_INIT;
    stencil.format = WGPUTextureFormat_Stencil8;
    WGPUStencilOperation operation = WGPUStencilOperation_Keep;
    if (mode == HL_PAINT_CLIP_PUSH) operation = WGPUStencilOperation_IncrementClamp;
    if (mode == HL_PAINT_CLIP_POP) operation = WGPUStencilOperation_DecrementClamp;
    WGPUStencilFaceState face = WGPU_STENCIL_FACE_STATE_INIT;
    face.compare = WGPUCompareFunction_Equal;
    face.passOp = operation;
    stencil.stencilFront = face;
    stencil.stencilBack = face;
    config.depthStencil = &stencil;
    return wgpuDeviceCreateRenderPipeline(paint->device->device, &config);
}

static bool init_paint(PaintRenderer* paint) {
    WGPUDevice device = paint->device->device;
    WGPUBindGroupLayoutEntry uniform = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
    uniform.visibility = WGPUShaderStage_Vertex;
    uniform.buffer.type = WGPUBufferBindingType_Uniform;
    uniform.buffer.minBindingSize = 4 * sizeof(float);
    WGPUBindGroupLayoutDescriptor viewport_desc = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    viewport_desc.entryCount = 1;
    viewport_desc.entries = &uniform;
    WGPUBindGroupLayout viewport_layout = wgpuDeviceCreateBindGroupLayout(device, &viewport_desc);

    WGPUBindGroupLayoutEntry texture_entries[] = {
        WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT, WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT,
    };
    texture_entries[0].visibility = WGPUShaderStage_Fragment;
    texture_entries[0].texture.sampleType = WGPUTextureSampleType_Float;
    texture_entries[0].texture.viewDimension = WGPUTextureViewDimension_2D;
    texture_entries[1].binding = 1;
    texture_entries[1].visibility = WGPUShaderStage_Fragment;
    texture_entries[1].sampler.type = WGPUSamplerBindingType_Filtering;
    WGPUBindGroupLayoutDescriptor texture_desc = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    texture_desc.entryCount = 2;
    texture_desc.entries = texture_entries;
    paint->texture_layout = wgpuDeviceCreateBindGroupLayout(device, &texture_desc);
    WGPUBindGroupLayoutEntry effect = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
    effect.visibility = WGPUShaderStage_Fragment;
    effect.buffer.type = WGPUBufferBindingType_Uniform;
    effect.buffer.hasDynamicOffset = true;
    effect.buffer.minBindingSize = 8 * sizeof(float);
    WGPUBindGroupLayoutDescriptor effect_desc = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    effect_desc.entryCount = 1;
    effect_desc.entries = &effect;
    paint->effect_layout = wgpuDeviceCreateBindGroupLayout(device, &effect_desc);

    WGPUBindGroupLayout layouts[] = {viewport_layout, paint->texture_layout, paint->effect_layout};
    WGPUPipelineLayoutDescriptor layout_desc = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
    layout_desc.bindGroupLayoutCount = 2;
    layout_desc.bindGroupLayouts = layouts;
    WGPUPipelineLayout layout = wgpuDeviceCreatePipelineLayout(device, &layout_desc);
    layout_desc.bindGroupLayoutCount = 3;
    WGPUPipelineLayout effects_layout = wgpuDeviceCreatePipelineLayout(device, &layout_desc);

    WGPUShaderSourceWGSL wgsl = WGPU_SHADER_SOURCE_WGSL_INIT;
    wgsl.code = (WGPUStringView){paint_shader, sizeof paint_shader - 1};
    WGPUShaderModuleDescriptor shader_desc = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
    shader_desc.nextInChain = &wgsl.chain;
    WGPUShaderModule shader = wgpuDeviceCreateShaderModule(device, &shader_desc);
    paint->rgba = paint_pipeline(paint, shader, layout, "rgba", HL_PAINT_COLOR);
    paint->mask = paint_pipeline(paint, shader, layout, "mask", HL_PAINT_COLOR);
    paint->clip_push = paint_pipeline(paint, shader, layout, "mask", HL_PAINT_CLIP_PUSH);
    paint->clip_pop = paint_pipeline(paint, shader, layout, "mask", HL_PAINT_CLIP_POP);
    paint->gradient = paint_pipeline(paint, shader, effects_layout, "gradient", HL_PAINT_GRADIENT);
    paint->shadow = paint_pipeline(paint, shader, effects_layout, "shadow", HL_PAINT_SHADOW);
    paint->rgba_cut = paint_pipeline(paint, shader, effects_layout, "rgba_cut", HL_PAINT_RGBA_CUT);
    paint->mask_cut = paint_pipeline(paint, shader, effects_layout, "mask_cut", HL_PAINT_MASK_CUT);
    wgpuShaderModuleRelease(shader);
    wgpuPipelineLayoutRelease(layout);
    wgpuPipelineLayoutRelease(effects_layout);

    WGPUBufferDescriptor buffer = WGPU_BUFFER_DESCRIPTOR_INIT;
    buffer.usage = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
    buffer.size = 4 * sizeof(float);
    paint->viewport = wgpuDeviceCreateBuffer(device, &buffer);
    WGPUBindGroupEntry view_entry = WGPU_BIND_GROUP_ENTRY_INIT;
    view_entry.buffer = paint->viewport;
    view_entry.size = buffer.size;
    WGPUBindGroupDescriptor view_group = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    view_group.layout = viewport_layout;
    view_group.entryCount = 1;
    view_group.entries = &view_entry;
    paint->viewport_binding = wgpuDeviceCreateBindGroup(device, &view_group);
    wgpuBindGroupLayoutRelease(viewport_layout);

    WGPUSamplerDescriptor sampler = WGPU_SAMPLER_DESCRIPTOR_INIT;
    sampler.minFilter = WGPUFilterMode_Linear;
    sampler.magFilter = WGPUFilterMode_Linear;
    paint->sampler = wgpuDeviceCreateSampler(device, &sampler);
    return hl_gpu_ready(paint->device) == 1;
}

HlPaint hl_gpu_paint_new_samples(HlDevice handle, uint32_t samples) {
    DeviceState* device = handle;
    if (samples != 1 && samples != 4) {
        hl_gpu_fail("unsupported paint sample count");
        return NULL;
    }
    if (hl_gpu_ready(device) != 1) return NULL;
    PaintRenderer* paint = calloc(1, sizeof(*paint));
    if (!paint) {
        hl_gpu_fail("cannot allocate painter");
        return NULL;
    }
    device->refs++;
    paint->device = device;
    paint->samples = samples;
    paint->limits = (WGPULimits)WGPU_LIMITS_INIT;
    if (wgpuDeviceGetLimits(device->device, &paint->limits) != WGPUStatus_Success) {
        hl_gpu_fail("cannot read graphics device limits");
        hl_gpu_paint_drop(paint);
        return NULL;
    }
    if (init_paint(paint)) {
        paint->white = hl_gpu_texture_new(paint, HL_TEXTURE_MASK, 1, 1);
        const uint8_t white = 255;
        if (paint->white && hl_gpu_texture_write(paint->white, 0, 0, 1, 1, &white, 1))
            return paint;
    }
    hl_gpu_paint_drop(paint);
    return NULL;
}

HlPaint hl_gpu_paint_new(HlDevice handle) {
    return hl_gpu_paint_new_samples(handle, 1);
}

void hl_gpu_paint_drop(HlPaint handle) {
    PaintRenderer* paint = handle;
    if (paint->white) hl_gpu_texture_drop(paint->white);
    if (paint->vertices) wgpuBufferRelease(paint->vertices);
    if (paint->rgba) wgpuRenderPipelineRelease(paint->rgba);
    if (paint->mask) wgpuRenderPipelineRelease(paint->mask);
    if (paint->clip_push) wgpuRenderPipelineRelease(paint->clip_push);
    if (paint->clip_pop) wgpuRenderPipelineRelease(paint->clip_pop);
    if (paint->gradient) wgpuRenderPipelineRelease(paint->gradient);
    if (paint->shadow) wgpuRenderPipelineRelease(paint->shadow);
    if (paint->rgba_cut) wgpuRenderPipelineRelease(paint->rgba_cut);
    if (paint->mask_cut) wgpuRenderPipelineRelease(paint->mask_cut);
    if (paint->effect_binding) wgpuBindGroupRelease(paint->effect_binding);
    if (paint->effects) wgpuBufferRelease(paint->effects);
    if (paint->stencil) wgpuTextureRelease(paint->stencil);
    if (paint->multisampled_color) wgpuTextureRelease(paint->multisampled_color);
    if (paint->viewport_binding) wgpuBindGroupRelease(paint->viewport_binding);
    if (paint->viewport) wgpuBufferRelease(paint->viewport);
    if (paint->sampler) wgpuSamplerRelease(paint->sampler);
    if (paint->texture_layout) wgpuBindGroupLayoutRelease(paint->texture_layout);
    if (paint->effect_layout) wgpuBindGroupLayoutRelease(paint->effect_layout);
    hl_gpu_drop(paint->device);
    free(paint->effect_data);
    free(paint);
}

HlTexture hl_gpu_texture_new(HlPaint handle, HlTextureFormat format, uint32_t width, uint32_t height) {
    PaintRenderer* paint = handle;
    if (format != HL_TEXTURE_RGBA && format != HL_TEXTURE_MASK) {
        hl_gpu_fail("unsupported paint texture format");
        return NULL;
    }
    uint32_t limit = paint->limits.maxTextureDimension2D;
    if (!width || !height || width > limit || height > limit) {
        hl_gpu_fail("texture dimensions exceed the device limits");
        return NULL;
    }
    PaintTexture* image = calloc(1, sizeof(*image));
    if (!image) {
        hl_gpu_fail("cannot allocate paint texture");
        return NULL;
    }
    image->device = paint->device;
    image->device->refs++;
    image->format = format;
    image->width = width;
    image->height = height;
    WGPUDevice device = image->device->device;
    WGPUTextureDescriptor desc = WGPU_TEXTURE_DESCRIPTOR_INIT;
    desc.size = (WGPUExtent3D){width, height, 1};
    desc.format = format == HL_TEXTURE_MASK ? WGPUTextureFormat_R8Unorm : WGPUTextureFormat_RGBA8Unorm;
    desc.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst;
    image->texture = wgpuDeviceCreateTexture(device, &desc);
    WGPUTextureView view = wgpuTextureCreateView(image->texture, NULL);
    WGPUBindGroupEntry entries[] = {WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT};
    entries[0].textureView = view;
    entries[1].binding = 1;
    entries[1].sampler = paint->sampler;
    WGPUBindGroupDescriptor binding = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    binding.layout = paint->texture_layout;
    binding.entryCount = 2;
    binding.entries = entries;
    image->binding = wgpuDeviceCreateBindGroup(device, &binding);
    wgpuTextureViewRelease(view);
    if (hl_gpu_ready(image->device) != 1) {
        hl_gpu_texture_drop(image);
        return NULL;
    }
    return image;
}

void hl_gpu_texture_drop(HlTexture handle) {
    PaintTexture* image = handle;
    if (image->binding) wgpuBindGroupRelease(image->binding);
    if (image->texture) wgpuTextureRelease(image->texture);
    hl_gpu_drop(image->device);
    free(image);
}

bool hl_gpu_texture_write(HlTexture handle, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                          const uint8_t* bytes, size_t count) {
    PaintTexture* image = handle;
    if (!bytes || !w || !h || x >= image->width || y >= image->height ||
        w > image->width - x || h > image->height - y)
        return hl_gpu_fail("texture write is outside the image");
    uint32_t row = w * (image->format == HL_TEXTURE_MASK ? 1 : 4);
    if (count != (uint64_t)row * h) return hl_gpu_fail("texture upload has the wrong byte count");
    WGPUTexelCopyTextureInfo target = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    target.texture = image->texture;
    target.origin = (WGPUOrigin3D){x, y, 0};
    WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
    layout.bytesPerRow = row;
    WGPUExtent3D size = {w, h, 1};
    wgpuQueueWriteTexture(image->device->queue, &target, bytes, count, &layout, &size);
    return hl_gpu_ready(image->device) == 1;
}

static bool upload_vertices(PaintRenderer* paint, const HlPaintVertex* vertices, size_t count) {
    if (!count) return true;
    uint64_t used = count * sizeof(*vertices);
    uint64_t limit = paint->limits.maxBufferSize;
    if (used > limit) return hl_gpu_fail("vertex buffer exceeds the device limit");
    if (used > paint->vertex_capacity) {
        uint64_t capacity = paint->vertex_capacity ? paint->vertex_capacity : 4096;
        while (capacity < used && capacity <= limit / 2) capacity *= 2;
        if (capacity < used) capacity = used;
        WGPUBufferDescriptor desc = WGPU_BUFFER_DESCRIPTOR_INIT;
        desc.usage = WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst;
        desc.size = capacity;
        WGPUBuffer buffer = wgpuDeviceCreateBuffer(paint->device->device, &desc);
        if (hl_gpu_ready(paint->device) != 1) {
            if (buffer) wgpuBufferRelease(buffer);
            return false;
        }
        if (paint->vertices) wgpuBufferRelease(paint->vertices);
        paint->vertices = buffer;
        paint->vertex_capacity = capacity;
    }
    wgpuQueueWriteBuffer(paint->device->queue, paint->vertices, 0, vertices, used);
    return true;
}

static bool uses_effect(const HlPaintDraw* draw) {
    return draw->mode >= HL_PAINT_GRADIENT;
}

static bool visible_draw(const HlPaintDraw* draw) {
    return draw->width && draw->height && draw->count;
}

static bool reserve_effects(PaintRenderer* paint, uint64_t used) {
    if (used <= paint->effect_capacity) return true;
    uint64_t capacity = paint->effect_capacity ? paint->effect_capacity : 4096;
    uint64_t limit = paint->limits.maxBufferSize;
    while (capacity < used && capacity <= limit / 2) capacity *= 2;
    if (capacity < used || capacity > limit) capacity = used;
    uint8_t* data = realloc(paint->effect_data, capacity);
    if (!data) return hl_gpu_fail("cannot allocate drawing effects");
    paint->effect_data = data;
    WGPUBufferDescriptor desc = WGPU_BUFFER_DESCRIPTOR_INIT;
    desc.usage = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
    desc.size = capacity;
    WGPUBuffer buffer = wgpuDeviceCreateBuffer(paint->device->device, &desc);
    WGPUBindGroupEntry item = WGPU_BIND_GROUP_ENTRY_INIT;
    item.buffer = buffer;
    item.size = sizeof(((HlPaintDraw*)0)->effect);
    WGPUBindGroupDescriptor group = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    group.layout = paint->effect_layout;
    group.entryCount = 1;
    group.entries = &item;
    WGPUBindGroup binding = wgpuDeviceCreateBindGroup(paint->device->device, &group);
    if (hl_gpu_ready(paint->device) != 1) {
        if (binding) wgpuBindGroupRelease(binding);
        if (buffer) wgpuBufferRelease(buffer);
        return false;
    }
    if (paint->effect_binding) wgpuBindGroupRelease(paint->effect_binding);
    if (paint->effects) wgpuBufferRelease(paint->effects);
    paint->effects = buffer;
    paint->effect_binding = binding;
    paint->effect_capacity = capacity;
    return true;
}

static bool upload_effects(PaintRenderer* paint, const HlPaintDraw* draws, size_t count) {
    uint32_t stride = paint->limits.minUniformBufferOffsetAlignment;
    if (stride < sizeof(draws->effect)) stride = sizeof(draws->effect);
    uint64_t used = 0;
    for (size_t i = 0; i < count; i++) {
        if (visible_draw(&draws[i]) && uses_effect(&draws[i])) used += stride;
    }
    if (used == 0) return true;
    if (used > UINT32_MAX || used > paint->limits.maxBufferSize)
        return hl_gpu_fail("drawing effects exceed the device limit");
    if (!reserve_effects(paint, used)) return false;
    memset(paint->effect_data, 0, used);
    uint64_t offset = 0;
    for (size_t i = 0; i < count; i++) {
        if (!visible_draw(&draws[i]) || !uses_effect(&draws[i])) continue;
        memcpy(paint->effect_data + offset, draws[i].effect, sizeof(draws[i].effect));
        offset += stride;
    }
    wgpuQueueWriteBuffer(paint->device->queue, paint->effects, 0, paint->effect_data, used);
    return true;
}

static void paint_draws(PaintRenderer* paint, WGPURenderPassEncoder pass,
                        const HlPaintDraw* draws, size_t count) {
    uint32_t offset = 0;
    uint32_t stride = paint->limits.minUniformBufferOffsetAlignment;
    if (stride < sizeof(draws->effect)) stride = sizeof(draws->effect);
    for (size_t i = 0; i < count; i++) {
        const HlPaintDraw* draw = &draws[i];
        if (!visible_draw(draw)) continue;
        PaintTexture* image = draw->texture ? draw->texture : paint->white;
        WGPURenderPipeline pipeline = image->format == HL_TEXTURE_MASK ? paint->mask : paint->rgba;
        if (draw->mode == HL_PAINT_CLIP_PUSH) pipeline = paint->clip_push;
        if (draw->mode == HL_PAINT_CLIP_POP) pipeline = paint->clip_pop;
        if (draw->mode == HL_PAINT_GRADIENT) pipeline = paint->gradient;
        if (draw->mode == HL_PAINT_SHADOW) pipeline = paint->shadow;
        if (draw->mode == HL_PAINT_RGBA_CUT) pipeline = paint->rgba_cut;
        if (draw->mode == HL_PAINT_MASK_CUT) pipeline = paint->mask_cut;
        wgpuRenderPassEncoderSetPipeline(pass, pipeline);
        wgpuRenderPassEncoderSetBindGroup(pass, 1, image->binding, 0, NULL);
        if (uses_effect(draw)) {
            wgpuRenderPassEncoderSetBindGroup(pass, 2, paint->effect_binding, 1, &offset);
            offset += stride;
        }
        wgpuRenderPassEncoderSetScissorRect(pass, draw->x, draw->y, draw->width, draw->height);
        wgpuRenderPassEncoderSetStencilReference(pass, draw->stencil);
        wgpuRenderPassEncoderDraw(pass, draw->count, 1, draw->first, 0);
    }
}

static bool ensure_attachments(PaintRenderer* paint, uint32_t width, uint32_t height) {
    if (paint->stencil && wgpuTextureGetWidth(paint->stencil) == width &&
        wgpuTextureGetHeight(paint->stencil) == height) return true;
    WGPUTextureDescriptor desc = WGPU_TEXTURE_DESCRIPTOR_INIT;
    desc.size = (WGPUExtent3D){width, height, 1};
    desc.format = WGPUTextureFormat_Stencil8;
    desc.usage = WGPUTextureUsage_RenderAttachment;
    desc.sampleCount = paint->samples;
    WGPUTexture texture = wgpuDeviceCreateTexture(paint->device->device, &desc);
    WGPUTexture color = NULL;
    if (paint->samples > 1) {
        desc.format = WGPUTextureFormat_BGRA8Unorm;
        color = wgpuDeviceCreateTexture(paint->device->device, &desc);
    }
    if (!texture || (paint->samples > 1 && !color) || hl_gpu_ready(paint->device) != 1) {
        if (texture) wgpuTextureRelease(texture);
        if (color) wgpuTextureRelease(color);
        return false;
    }
    if (paint->stencil) wgpuTextureRelease(paint->stencil);
    if (paint->multisampled_color) wgpuTextureRelease(paint->multisampled_color);
    paint->stencil = texture;
    paint->multisampled_color = color;
    return true;
}

int32_t hl_gpu_paint(HlPaint handle, HlSurface target, uint32_t width, uint32_t height,
                     const HlPaintVertex* vertices, size_t vertex_count,
                     const HlPaintDraw* draws, size_t draw_count) {
    PaintRenderer* paint = handle;
    SurfaceState* surface = target;
    if (surface->owner != paint->device) return hl_gpu_fail("painter belongs to another device");
    if (!width || !height || width > INT32_MAX || height > INT32_MAX || vertex_count > UINT32_MAX ||
        (vertex_count && !vertices) || (draw_count && !draws))
        return hl_gpu_fail("invalid paint frame");
    for (size_t i = 0; i < draw_count; i++) {
        const HlPaintDraw* draw = &draws[i];
        PaintTexture* image = draw->texture;
        if (draw->first > vertex_count || draw->count > vertex_count - draw->first ||
            draw->x > width || draw->width > width - draw->x ||
            draw->y > height || draw->height > height - draw->y ||
            (image && image->device != paint->device) || draw->stencil > 255 ||
            draw->mode < HL_PAINT_COLOR || draw->mode > HL_PAINT_MASK_CUT)
            return hl_gpu_fail("draw is outside the paint frame");
    }

    WGPUTexture output;
    int status = hl_gpu_acquire(surface, &output, width, height);
    if (status != HL_FRAME_PRESENTED) return status;
    if (!upload_vertices(paint, vertices, vertex_count) ||
        !upload_effects(paint, draws, draw_count) || !ensure_attachments(paint, width, height))
        return hl_gpu_present(surface, output, false);
    const float viewport[4] = {2.0f / width, -2.0f / height, 0, 0};
    DeviceState* state = paint->device;
    wgpuQueueWriteBuffer(state->queue, paint->viewport, 0, viewport, sizeof viewport);
    WGPUTextureView view = wgpuTextureCreateView(output, NULL);
    WGPUTextureView stencil_view = wgpuTextureCreateView(paint->stencil, NULL);
    WGPUTextureView multisampled = paint->multisampled_color
        ? wgpuTextureCreateView(paint->multisampled_color, NULL) : NULL;
    WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    color.view = multisampled ? multisampled : view;
    color.resolveTarget = multisampled ? view : NULL;
    color.loadOp = WGPULoadOp_Clear;
    color.storeOp = multisampled ? WGPUStoreOp_Discard : WGPUStoreOp_Store;
    WGPURenderPassDepthStencilAttachment stencil = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
    stencil.view = stencil_view;
    stencil.depthReadOnly = true;
    stencil.stencilLoadOp = WGPULoadOp_Clear;
    stencil.stencilStoreOp = WGPUStoreOp_Discard;
    WGPURenderPassDescriptor desc = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
    desc.colorAttachmentCount = 1;
    desc.colorAttachments = &color;
    desc.depthStencilAttachment = &stencil;
    WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(state->device, NULL);
    WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(encoder, &desc);
    if (vertex_count) {
        wgpuRenderPassEncoderSetVertexBuffer(pass, 0, paint->vertices, 0, vertex_count * sizeof(*vertices));
        wgpuRenderPassEncoderSetBindGroup(pass, 0, paint->viewport_binding, 0, NULL);
        paint_draws(paint, pass, draws, draw_count);
    }
    wgpuRenderPassEncoderEnd(pass);
    wgpuRenderPassEncoderRelease(pass);
    WGPUCommandBuffer commands = wgpuCommandEncoderFinish(encoder, NULL);
    wgpuQueueSubmit(state->queue, 1, &commands);
    wgpuCommandBufferRelease(commands);
    wgpuCommandEncoderRelease(encoder);
    wgpuTextureViewRelease(stencil_view);
    if (multisampled) wgpuTextureViewRelease(multisampled);
    wgpuTextureViewRelease(view);
    return hl_gpu_present(surface, output, hl_gpu_ready(state) == 1);
}

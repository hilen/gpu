#include "hilen_gpu.h"
#include "render.h"
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif
#if defined(__linux__) && !defined(__ANDROID__)
#include <hilen_window_linux.h>
#include <X11/Xlib-xcb.h>
#elif defined(__ANDROID__)
#include <hilen_window_android.h>
#elif defined(_WIN32)
#include <hilen_window_windows.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(HILEN_GPU_DAWN) && defined(__APPLE__)
#if !TARGET_OS_IOS
__asm__(".linker_option \"-framework\", \"Cocoa\"");
#endif
__asm__(".linker_option \"-lc++\"\n"
        ".linker_option \"-framework\", \"CoreFoundation\"\n"
        ".linker_option \"-framework\", \"Foundation\"\n"
        ".linker_option \"-framework\", \"IOKit\"\n"
        ".linker_option \"-framework\", \"IOSurface\"\n"
        ".linker_option \"-framework\", \"Metal\"\n"
        ".linker_option \"-framework\", \"QuartzCore\"\n");
#endif

static _Thread_local char error[2048];

const char* hl_gpu_error(void) {
    return error;
}

bool hl_gpu_fail(const char* reason) {
    snprintf(error, sizeof(error), "%s", reason);
    return false;
}

#define fail hl_gpu_fail

static void failure(DeviceState* state, WGPUStringView message) {
    size_t n = message.length == WGPU_STRLEN && message.data ? strlen(message.data) : message.length;
    snprintf(state->failure, sizeof(state->failure), "%.*s", (int)(n < 2047 ? n : 2047),
             message.data ? message.data : "WebGPU request failed");
    state->status = -1;
}

void hl_gpu_drop(HlDevice handle) {
    DeviceState* state = handle;
    if (--state->refs) return;
    if (state->queue) wgpuQueueRelease(state->queue);
    if (state->device) wgpuDeviceRelease(state->device);
    if (state->adapter) wgpuAdapterRelease(state->adapter);
    if (state->instance) wgpuInstanceRelease(state->instance);
    free(state);
}

static void adapter_ready(WGPURequestAdapterStatus status, WGPUAdapter adapter, WGPUStringView message, void* data, void* unused) {
    DeviceState* state = data;
    if (status == WGPURequestAdapterStatus_Success) {
        state->adapter = adapter;
        state->status = 2;
    } else failure(state, message);
    hl_gpu_drop(state);
}

static void device_ready(WGPURequestDeviceStatus status, WGPUDevice device, WGPUStringView message, void* data, void* unused) {
    DeviceState* state = data;
    if (status == WGPURequestDeviceStatus_Success) {
        state->device = device;
        state->status = 1;
    } else failure(state, message);
    hl_gpu_drop(state);
}

static void validation(WGPUDevice const* device, WGPUErrorType type, WGPUStringView message, void* data, void* unused) {
    failure(data, message);
}

static void device_lost(WGPUDevice const* device, WGPUDeviceLostReason reason, WGPUStringView message, void* data, void* unused) {
    failure(data, (WGPUStringView){"graphics device lost", WGPU_STRLEN});
}

static WGPUInstance create_instance(void) {
#if defined(_WIN32) || (defined(__linux__) && !defined(__ANDROID__))
    WGPUInstanceExtras extras = {
        .chain.sType = (WGPUSType)WGPUSType_InstanceExtras,
#ifdef _WIN32
        .backends = WGPUInstanceBackend_DX12,
        .dx12ShaderCompiler = WGPUDx12Compiler_Fxc,
#else
        .backends = WGPUInstanceBackend_Vulkan,
#endif
        .flags = WGPUInstanceFlag_Default | WGPUInstanceFlag_AllowUnderlyingNoncompliantAdapter,
    };
    WGPUInstanceDescriptor desc = WGPU_INSTANCE_DESCRIPTOR_INIT;
    desc.nextInChain = &extras.chain;
    return wgpuCreateInstance(&desc);
#else
    return wgpuCreateInstance(NULL);
#endif
}

#if defined(HILEN_GPU_BACKEND) && defined(HILEN_GPU_REVISION)
static void report_adapter(WGPUAdapter adapter) {
    if (!getenv("HILEN_GPU_DIAGNOSTICS")) return;
    WGPUAdapterInfo info = WGPU_ADAPTER_INFO_INIT;
    if (wgpuAdapterGetInfo(adapter, &info) != WGPUStatus_Success) return;
    const char* api = info.backendType == WGPUBackendType_Metal ? "Metal" :
                      info.backendType == WGPUBackendType_Vulkan ? "Vulkan" :
                      info.backendType == WGPUBackendType_D3D12 ? "D3D12" : "other";
    fprintf(stderr, "%s %s, %s, adapter %.*s\n", HILEN_GPU_BACKEND, HILEN_GPU_REVISION,
            api, (int)info.device.length, info.device.data ? info.device.data : "");
    wgpuAdapterInfoFreeMembers(info);
}
#endif

HlDevice hl_gpu_request(void) {
    DeviceState* state = calloc(1, sizeof(*state));
    if (!state || !(state->instance = create_instance())) {
        free(state);
        fail("cannot create WebGPU instance");
        return NULL;
    }
    state->refs = 2;
    WGPURequestAdapterCallbackInfo info = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
    info.mode = WGPUCallbackMode_AllowSpontaneous;
    info.callback = adapter_ready;
    info.userdata1 = state;
    wgpuInstanceRequestAdapter(state->instance, NULL, info);
    return state;
}

int32_t hl_gpu_ready(HlDevice handle) {
    DeviceState* state = handle;
#ifdef HILEN_GPU_DAWN
    wgpuInstanceProcessEvents(state->instance);
#endif
    if (state->status == 2) {
        state->status = 0;
        state->refs++;
        WGPUDeviceDescriptor desc = WGPU_DEVICE_DESCRIPTOR_INIT;
        desc.deviceLostCallbackInfo.mode = WGPUCallbackMode_AllowSpontaneous;
        desc.deviceLostCallbackInfo.callback = device_lost;
        desc.deviceLostCallbackInfo.userdata1 = state;
        desc.uncapturedErrorCallbackInfo.callback = validation;
        desc.uncapturedErrorCallbackInfo.userdata1 = state;
        WGPURequestDeviceCallbackInfo info = WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
        info.mode = WGPUCallbackMode_AllowSpontaneous;
        info.callback = device_ready;
        info.userdata1 = state;
        wgpuAdapterRequestDevice(state->adapter, &desc, info);
    }
    if (state->status < 0) {
        fail(state->failure);
        return -1;
    }
    if (state->status != 1) {
        fail("device request pending");
        return 0;
    }
    if (!state->queue) {
        state->queue = wgpuDeviceGetQueue(state->device);
#if defined(HILEN_GPU_BACKEND) && defined(HILEN_GPU_REVISION)
        report_adapter(state->adapter);
#endif
    }
    return 1;
}

static HlPipeline pipeline_for(HlDevice handle, const char* source, WGPUTextureFormat format) {
    DeviceState* state = handle;
    if (hl_gpu_ready(state) != 1) return NULL;
    WGPUShaderSourceWGSL code = WGPU_SHADER_SOURCE_WGSL_INIT;
    code.code = (WGPUStringView){source, WGPU_STRLEN};
    WGPUShaderModuleDescriptor desc = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
    desc.nextInChain = &code.chain;
    WGPUShaderModule shader = wgpuDeviceCreateShaderModule(state->device, &desc);
    if (!shader || state->status < 0) {
        if (shader) wgpuShaderModuleRelease(shader);
        fail(state->status < 0 ? state->failure : "cannot create shader");
        return NULL;
    }
    WGPUColorTargetState color = WGPU_COLOR_TARGET_STATE_INIT;
    color.format = format;
    WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
    fragment.module = shader;
    fragment.targetCount = 1;
    fragment.targets = &color;
    WGPURenderPipelineDescriptor config = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    config.vertex.module = shader;
    config.fragment = &fragment;
    WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(state->device, &config);
    wgpuShaderModuleRelease(shader);
    PipelineState* result = calloc(1, sizeof(*result));
    if (!pipeline || !result || state->status < 0) {
        if (pipeline) wgpuRenderPipelineRelease(pipeline);
        free(result);
        fail(state->status < 0 ? state->failure : "cannot create pipeline");
        return NULL;
    }
    state->refs++;
    result->owner = state;
    result->pipeline = pipeline;
    return result;
}

HlPipeline hl_gpu_pipeline(HlDevice handle, const char* source) {
    return pipeline_for(handle, source, WGPUTextureFormat_BGRA8Unorm);
}

void hl_gpu_pipeline_drop(HlPipeline handle) {
    PipelineState* state = handle;
    wgpuRenderPipelineRelease(state->pipeline);
    hl_gpu_drop(state->owner);
    free(state);
}

HlSurface hl_gpu_surface(HlDevice handle, HlWindow target) {
    DeviceState* state = handle;
    if (hl_gpu_ready(state) != 1) return NULL;
    WGPUSurfaceDescriptor desc = WGPU_SURFACE_DESCRIPTOR_INIT;
#ifdef __APPLE__
    WGPUSurfaceSourceMetalLayer metal = WGPU_SURFACE_SOURCE_METAL_LAYER_INIT;
    metal.layer = hl_window_metal_layer(target);
    if (!metal.layer) {
        fail(hl_window_error());
        return NULL;
    }
    desc.nextInChain = &metal.chain;
#elif defined(__ANDROID__)
    WGPUSurfaceSourceAndroidNativeWindow android = WGPU_SURFACE_SOURCE_ANDROID_NATIVE_WINDOW_INIT;
    android.window = hl_window_android(target);
    if (!android.window) {
        fail("Android window has no drawing surface");
        return NULL;
    }
    desc.nextInChain = &android.chain;
    HlSurface surface = hl_gpu_attach(state, target, &desc);
    ANativeWindow_release(android.window);
    return surface;
#elif defined(_WIN32)
    WGPUSurfaceSourceWindowsHWND win = WGPU_SURFACE_SOURCE_WINDOWS_HWND_INIT;
    if (!hl_window_win32(target, &win.hinstance, &win.hwnd)) {
        fail(hl_window_error());
        return NULL;
    }
    desc.nextInChain = &win.chain;
#elif defined(__linux__) && !defined(__ANDROID__)
    WGPUSurfaceSourceXCBWindow x11 = WGPU_SURFACE_SOURCE_XCB_WINDOW_INIT;
    void *display;
    uint64_t window;
    WGPUSurfaceSourceWaylandSurface wayland = WGPU_SURFACE_SOURCE_WAYLAND_SURFACE_INIT;
    if (hl_window_x11(target, &display, &window)) {
        x11.connection = XGetXCBConnection(display);
        x11.window = window;
        desc.nextInChain = &x11.chain;
    } else if (hl_window_wayland(target, &wayland.display, &wayland.surface)) {
        desc.nextInChain = &wayland.chain;
    } else {
        fail("window has no X11 or Wayland surface");
        return NULL;
    }
#else
    fail("no native surface backend for this platform");
    return NULL;
#endif
    return hl_gpu_attach(state, target, &desc);
}

HlSurface hl_gpu_attach(DeviceState* state, HlWindow target, const WGPUSurfaceDescriptor* desc) {
    WGPUSurface surface = wgpuInstanceCreateSurface(state->instance, desc);
    if (!surface) {
        fail("cannot create window surface");
        return NULL;
    }
    WGPUSurfaceCapabilities caps = WGPU_SURFACE_CAPABILITIES_INIT;
    WGPUTextureFormat format = WGPUTextureFormat_Undefined;
    bool direct_upload = false;
    if (wgpuSurfaceGetCapabilities(surface, state->adapter, &caps) == WGPUStatus_Success) {
        direct_upload = (caps.usages & WGPUTextureUsage_CopyDst) != 0;
        for (size_t i = 0; i < caps.formatCount; i++) {
            if (caps.formats[i] == WGPUTextureFormat_RGBA8Unorm) format = caps.formats[i];
            if (caps.formats[i] == WGPUTextureFormat_BGRA8Unorm) {
                format = caps.formats[i];
                break;
            }
        }
        wgpuSurfaceCapabilitiesFreeMembers(caps);
    }
    SurfaceState* result = calloc(1, sizeof(*result));
    if (format == WGPUTextureFormat_Undefined || !result) {
        free(result);
        wgpuSurfaceRelease(surface);
        fail(format ? "cannot allocate surface" : "surface lacks an 8-bit RGBA or BGRA format");
        return NULL;
    }
    hl_window_retain(target);
    state->refs++;
    result->owner = state;
    result->window = target;
    result->surface = surface;
    result->format = format;
    result->direct_upload = direct_upload && format == WGPUTextureFormat_BGRA8Unorm;
    return result;
}

void hl_gpu_surface_drop(HlSurface handle) {
    SurfaceState* state = handle;
    if (state->binding) wgpuBindGroupRelease(state->binding);
    if (state->upload) wgpuTextureRelease(state->upload);
    if (state->blit) hl_gpu_pipeline_drop(state->blit);
    if (state->surface) wgpuSurfaceRelease(state->surface);
    if (state->window) hl_window_drop(state->window);
    if (state->texture) wgpuTextureRelease(state->texture);
    hl_gpu_drop(state->owner);
    free(state);
}

HlDevice hl_gpu_surface_device(HlSurface handle) {
    return ((SurfaceState*)handle)->owner;
}

static bool render(PipelineState* pipeline, WGPUTexture texture, int32_t vertices, WGPUBindGroup binding) {
    DeviceState* state = pipeline->owner;
    WGPUTextureView view = wgpuTextureCreateView(texture, NULL);
    WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    color.view = view;
    color.loadOp = WGPULoadOp_Clear;
    color.storeOp = WGPUStoreOp_Store;
    color.clearValue = (WGPUColor){3.0 / 255, 5.0 / 255, 13.0 / 255, 1};
    WGPURenderPassDescriptor desc = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
    desc.colorAttachmentCount = 1;
    desc.colorAttachments = &color;
    WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(state->device, NULL);
    WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(encoder, &desc);
    wgpuRenderPassEncoderSetPipeline(pass, pipeline->pipeline);
    if (binding) wgpuRenderPassEncoderSetBindGroup(pass, 0, binding, 0, NULL);
    wgpuRenderPassEncoderDraw(pass, vertices, 1, 0, 0);
    wgpuRenderPassEncoderEnd(pass);
    wgpuRenderPassEncoderRelease(pass);
    WGPUCommandBuffer commands = wgpuCommandEncoderFinish(encoder, NULL);
    wgpuQueueSubmit(state->queue, 1, &commands);
    wgpuCommandBufferRelease(commands);
    wgpuCommandEncoderRelease(encoder);
    wgpuTextureViewRelease(view);
    return hl_gpu_ready(state) == 1;
}

static bool prepare_upload(SurfaceState* state, int w, int h) {
    if (!state->blit) {
        state->blit = pipeline_for(state->owner,
            "@group(0) @binding(0) var image: texture_2d<f32>;"
            "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {"
            "let p = array(vec2f(-1,-1), vec2f(3,-1), vec2f(-1,3)); return vec4f(p[i],0,1); }"
            "@fragment fn fs(@builtin(position) p: vec4f) -> @location(0) vec4f {"
            "return textureLoad(image, vec2i(p.xy), 0); }", state->format);
        if (!state->blit) return false;
    }
    if (state->upload && wgpuTextureGetWidth(state->upload) == (uint32_t)w &&
        wgpuTextureGetHeight(state->upload) == (uint32_t)h) return true;
    if (state->binding) wgpuBindGroupRelease(state->binding);
    if (state->upload) wgpuTextureRelease(state->upload);
    state->binding = NULL;
    WGPUTextureDescriptor desc = WGPU_TEXTURE_DESCRIPTOR_INIT;
    desc.size = (WGPUExtent3D){w, h, 1};
    desc.format = WGPUTextureFormat_BGRA8Unorm;
    desc.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst | WGPUTextureUsage_RenderAttachment;
    state->upload = wgpuDeviceCreateTexture(state->owner->device, &desc);
    if (hl_gpu_ready(state->owner) != 1) return false;
    if (!state->upload) return fail("cannot create image texture");
    WGPUBindGroupEntry entry = WGPU_BIND_GROUP_ENTRY_INIT;
    entry.binding = 0;
    entry.textureView = wgpuTextureCreateView(state->upload, NULL);
    WGPUBindGroupDescriptor group = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    group.layout = wgpuRenderPipelineGetBindGroupLayout(state->blit->pipeline, 0);
    group.entryCount = 1;
    group.entries = &entry;
    state->binding = wgpuDeviceCreateBindGroup(state->owner->device, &group);
    wgpuBindGroupLayoutRelease(group.layout);
    wgpuTextureViewRelease(entry.textureView);
    return hl_gpu_ready(state->owner) == 1 && state->binding;
}

int hl_gpu_acquire(SurfaceState* state, WGPUTexture* texture, int w, int h) {
    if (hl_gpu_ready(state->owner) != 1) return 0;
    if (state->texture) {
        if (w && (w != state->width || h != state->height)) return fail("image size differs from texture");
        *texture = state->texture;
        return 1;
    }
    int width, height;
#if TARGET_OS_IOS
    if (hl_window_suspended(state->window)) return HL_FRAME_HIDDEN;
#endif
    if (!hl_window_pixels(state->window, &width, &height)) return fail(hl_window_error());
    if (width <= 0 || height <= 0) return HL_FRAME_HIDDEN;
    if (w && (w != width || h != height)) return HL_FRAME_RESIZED;
    if (width != state->width || height != state->height) {
        WGPUSurfaceConfiguration config = WGPU_SURFACE_CONFIGURATION_INIT;
        config.device = state->owner->device;
        if (state->direct_upload) config.usage |= WGPUTextureUsage_CopyDst;
        config.format = state->format;
        config.width = width;
        config.height = height;
        wgpuSurfaceConfigure(state->surface, &config);
        if (hl_gpu_ready(state->owner) != 1) return false;
        state->width = width;
        state->height = height;
    }
    bool convert = state->format == WGPUTextureFormat_RGBA8Unorm;
    if (convert && !prepare_upload(state, width, height)) return HL_FRAME_ERROR;
    WGPUSurfaceTexture frame = WGPU_SURFACE_TEXTURE_INIT;
    wgpuSurfaceGetCurrentTexture(state->surface, &frame);
    if (frame.status == WGPUSurfaceGetCurrentTextureStatus_Timeout) return HL_FRAME_RETRY;
#ifndef HILEN_GPU_DAWN
    if ((uint32_t)frame.status == WGPUSurfaceGetCurrentTextureStatus_Occluded) return HL_FRAME_HIDDEN;
#endif
    if (frame.status != WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal) state->width = 0;
    if (frame.status == WGPUSurfaceGetCurrentTextureStatus_Outdated) return HL_FRAME_RESIZED;
    if (!frame.texture) {
        snprintf(error, sizeof(error), "cannot acquire surface texture, status %u", (unsigned)frame.status);
        return 0;
    }
    state->frame = convert ? frame.texture : NULL;
    *texture = convert ? state->upload : frame.texture;
    return 1;
}

int hl_gpu_present(SurfaceState* state, WGPUTexture texture, bool ok) {
    if (state->texture) return ok;
    if (state->frame) {
        texture = state->frame;
        state->frame = NULL;
        if (ok) ok = render(state->blit, texture, 3, state->binding);
    }
#if TARGET_OS_IOS
    if (ok && hl_window_suspended(state->window)) {
        wgpuTextureRelease(texture);
        return HL_FRAME_HIDDEN;
    }
#endif
    if (ok && wgpuSurfacePresent(state->surface) != WGPUStatus_Success)
        ok = fail("cannot present surface");
    wgpuTextureRelease(texture);
    return ok;
}

int32_t hl_gpu_draw(HlSurface handle, HlPipeline pipeline, int32_t vertices) {
    SurfaceState* state = handle;
    PipelineState* program = pipeline;
    if (state->owner != program->owner) return fail("pipeline belongs to another device");
    if (vertices <= 0) return fail("vertex count must be positive");
    WGPUTexture texture;
    int status = hl_gpu_acquire(state, &texture, 0, 0);
    if (status != 1) return status;
    return hl_gpu_present(state, texture, render(program, texture, vertices, NULL));
}

int32_t hl_gpu_present_bgra(HlSurface handle, const uint8_t* pixels, size_t count, int32_t w, int32_t h) {
    if (!pixels || w <= 0 || h <= 0 || w > INT32_MAX / 4 || count != (size_t)w * h * 4)
        return fail("expected four bytes per pixel");
    return hl_gpu_present_bgra_rows(handle, pixels, count, w, h, (size_t)w * 4);
}

int32_t hl_gpu_present_bgra_rows(HlSurface handle, const uint8_t* pixels, size_t count, int32_t w, int32_t h, size_t stride) {
    SurfaceState* state = handle;
    if (!pixels || w <= 0 || h <= 0 || w > INT32_MAX / 4)
        return fail("invalid image");
    size_t row = (size_t)w * 4;
    if (stride < row || stride >= UINT32_MAX || stride % 4 || count < row || (count - row) / stride < (size_t)h - 1)
        return fail("invalid image row stride or byte count");
    WGPUTexture texture;
    int status = hl_gpu_acquire(state, &texture, w, h);
    if (status != 1) return status;
    if (!state->direct_upload && !prepare_upload(state, w, h)) return hl_gpu_present(state, texture, false);
    WGPUTexelCopyTextureInfo dst = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    dst.texture = state->direct_upload ? texture : state->upload;
    WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
    layout.bytesPerRow = (uint32_t)stride;
    WGPUExtent3D size = {w, h, 1};
    wgpuQueueWriteTexture(state->owner->queue, &dst, pixels, count, &layout, &size);
    if (state->direct_upload || state->frame) {
        wgpuQueueSubmit(state->owner->queue, 0, NULL);
        return hl_gpu_present(state, texture, hl_gpu_ready(state->owner) == 1);
    }
    if (hl_gpu_ready(state->owner) != 1) return hl_gpu_present(state, texture, false);
    return hl_gpu_present(state, texture, render(state->blit, texture, 3, state->binding));
}

int32_t hl_gpu_write_offscreen_bgra_rows(HlSurface handle, const uint8_t* pixels, size_t count,
                                        int32_t w, int32_t h, size_t stride) {
    SurfaceState* state = handle;
    if (!state->texture) return fail("bitmap canvases can only draw to offscreen surfaces");
    return hl_gpu_present_bgra_rows(handle, pixels, count, w, h, stride);
}

HlSurface hl_gpu_offscreen(HlDevice handle, int32_t width, int32_t height) {
    DeviceState* state = handle;
    if (hl_gpu_ready(state) != 1) return NULL;
    if (width <= 0 || height <= 0) {
        fail("texture dimensions must be positive");
        return NULL;
    }
    SurfaceState* result = calloc(1, sizeof(*result));
    if (!result) {
        fail("cannot allocate offscreen surface");
        return NULL;
    }
    WGPUTextureDescriptor desc = WGPU_TEXTURE_DESCRIPTOR_INIT;
    desc.size = (WGPUExtent3D){width, height, 1};
    desc.format = WGPUTextureFormat_BGRA8Unorm;
    desc.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc;
    result->texture = wgpuDeviceCreateTexture(state->device, &desc);
    if (!result->texture || state->status < 0) {
        if (result->texture) wgpuTextureRelease(result->texture);
        free(result);
        fail(state->status < 0 ? state->failure : "cannot create offscreen texture");
        return NULL;
    }
    state->refs++;
    result->owner = state;
    result->width = width;
    result->height = height;
    result->format = desc.format;
    return result;
}

typedef struct Readback {
    atomic_int status;
    atomic_uint refs;
} Readback;

static void release_readback(Readback* readback) {
    if (--readback->refs == 0) free(readback);
}

static void readback_ready(WGPUMapAsyncStatus status, WGPUStringView message, void* data, void* unused) {
    Readback* result = data;
    result->status = status == WGPUMapAsyncStatus_Success ? 1 : -1;
    release_readback(result);
}

static bool copy_readback(DeviceState* owner, WGPUBuffer buffer, uint8_t* pixels,
                          size_t bytes, size_t stride, size_t row, uint32_t height) {
    Readback* readback = calloc(1, sizeof(*readback));
    if (!readback) return fail("cannot allocate readback request");
    readback->refs = 2;
    WGPUBufferMapCallbackInfo map = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
#ifdef HILEN_GPU_DAWN
    map.mode = WGPUCallbackMode_AllowProcessEvents;
#else
    map.mode = WGPUCallbackMode_AllowSpontaneous;
#endif
    map.callback = readback_ready;
    map.userdata1 = readback;
    wgpuBufferMapAsync(buffer, WGPUMapMode_Read, 0, bytes, map);
#ifdef HILEN_GPU_DAWN
    for (unsigned attempt = 0; attempt < 5000 && !readback->status; attempt++) {
        wgpuInstanceProcessEvents(owner->instance);
        if (!readback->status) nanosleep(&(struct timespec){.tv_nsec = 1000000}, NULL);
    }
#else
    wgpuDevicePoll(owner->device, true, NULL);
#endif
    int status = readback->status;
    release_readback(readback);
    if (status != 1) return fail(status == 0 ? "texture readback timed out" : "cannot map texture readback");
    const uint8_t* mapped = wgpuBufferGetConstMappedRange(buffer, 0, bytes);
    if (mapped) {
        for (uint32_t y = 0; y < height; y++) memcpy(pixels + y * row, mapped + y * stride, row);
    }
    wgpuBufferUnmap(buffer);
    return mapped != NULL || fail("cannot read mapped texture");
}

bool hl_gpu_read_bgra(HlSurface handle, uint8_t* pixels, size_t count) {
    SurfaceState* surface = handle;
    if (!surface->texture) return fail("texture readback requires an offscreen surface");
    DeviceState* owner = surface->owner;
    if (hl_gpu_ready(owner) != 1) return false;
    uint32_t width = surface->width, height = surface->height;
    size_t row = (size_t)width * 4;
    if (!pixels || count != row * height) return fail("readback expects four bytes per pixel");
    size_t stride = (row + 255) & ~(size_t)255;
    WGPUBufferDescriptor buffer_desc = WGPU_BUFFER_DESCRIPTOR_INIT;
    buffer_desc.size = stride * height;
    buffer_desc.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst;
    WGPUBuffer buffer = wgpuDeviceCreateBuffer(owner->device, &buffer_desc);
    if (!buffer) return fail("cannot allocate texture readback buffer");
    WGPUTexelCopyTextureInfo from = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    from.texture = surface->texture;
    WGPUTexelCopyBufferInfo to = WGPU_TEXEL_COPY_BUFFER_INFO_INIT;
    to.buffer = buffer;
    to.layout.bytesPerRow = stride;
    WGPUExtent3D size = {width, height, 1};
    WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(owner->device, NULL);
    wgpuCommandEncoderCopyTextureToBuffer(encoder, &from, &to, &size);
    WGPUCommandBuffer commands = wgpuCommandEncoderFinish(encoder, NULL);
    wgpuQueueSubmit(owner->queue, 1, &commands);
    wgpuCommandBufferRelease(commands);
    wgpuCommandEncoderRelease(encoder);
    bool copied = hl_gpu_ready(owner) == 1 && copy_readback(owner, buffer, pixels, buffer_desc.size, stride, row, height);
    wgpuBufferRelease(buffer);
    return copied;
}

#ifdef __APPLE__
__asm__(".linker_option \"-framework\", \"Metal\"");
__asm__(".linker_option \"-framework\", \"QuartzCore\"");
__asm__(".linker_option \"-framework\", \"Foundation\"");
__asm__(".linker_option \"-framework\", \"CoreGraphics\"");
__asm__(".linker_option \"-framework\", \"Security\"");
#endif

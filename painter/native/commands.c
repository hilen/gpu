#include "commands.h"
#define malloc hl_alloc
#define calloc hl_alloc_zero
#define realloc hl_resize
#define free hl_free
#define memcpy __builtin_memcpy
#define roundf __builtin_roundf
#define fmaxf __builtin_fmaxf
#define fminf __builtin_fminf
#define floorf __builtin_floorf
#define ceilf __builtin_ceilf
#define fabsf __builtin_fabsf
#define asinf(x) ((float)__builtin_asin(x))
#define fmin __builtin_fmin
#define fmax __builtin_fmax
static float command_sin(float value) {
    volatile double angle = value;
    return __builtin_sin(angle);
}
#define sinf command_sin
#define cosf(x) ((float)__builtin_cos(x))
typedef struct Atlas Atlas;

typedef struct AtlasRegion {
    HlTexture texture;
    float u0, v0, u1, v1;
    bool mask;
} AtlasRegion;

Atlas* hl_atlas_new(HlPaint paint);
void hl_atlas_drop(Atlas* atlas);
void hl_atlas_begin(Atlas* atlas);
bool hl_atlas_image(Atlas* atlas, HlImage image, int width, int height, bool mask, AtlasRegion* region);
typedef struct HlDrawPoint {
    float x, y;
} HlDrawPoint;

void hl_paint_triangles(HlDrawList list, const HlDrawPoint* points, size_t count,
                          float r, float g, float b, float a);
void hl_paint_fail(HlDrawList list, const char* error);

enum { PAGE_SIZE = 512, PAGE_LIMIT = 8, SLOT_BUCKETS = 512 };

typedef struct Page Page;

typedef struct Slot {
    HlImage image;
    uint64_t revision;
    int width, height;
    AtlasRegion region;
    Page* page;
    struct Slot *next, *bucket_next;
} Slot;

struct Page {
    HlTexture texture;
    HlTextureFormat format;
    int width, height;
    int x, y, row;
    uint64_t used;
    bool temporary, packed;
    Slot* slots;
    Page* next;
};

struct Atlas {
    HlPaint paint;
    Page* pages;
    size_t kept;
    uint64_t frame;
    Slot* buckets[SLOT_BUCKETS];
};

static size_t bucket(HlImage image, int width, int height, bool mask) {
    uintptr_t key = (uintptr_t)image >> 4;
    key ^= key >> 19;
    key ^= (uintptr_t)width * 31 + (uintptr_t)height * 97 + mask;
    return key % SLOT_BUCKETS;
}

Atlas* hl_atlas_new(HlPaint paint) {
    Atlas* atlas = calloc(1, sizeof(*atlas));
    if (atlas) atlas->paint = paint;
    return atlas;
}

static void drop_page(Atlas* atlas, Page* page) {
    while (page->slots) {
        Slot* slot = page->slots;
        page->slots = slot->next;
        size_t index = bucket(slot->image, slot->width, slot->height, page->format == HL_TEXTURE_MASK);
        Slot** link = &atlas->buckets[index];
        while (*link != slot) link = &(*link)->bucket_next;
        *link = slot->bucket_next;
        hl_image_drop(slot->image);
        free(slot);
    }
    if (!page->temporary) atlas->kept--;
    hl_gpu_texture_drop(page->texture);
    free(page);
}

void hl_atlas_drop(Atlas* atlas) {
    if (!atlas) return;
    while (atlas->pages) {
        Page* page = atlas->pages;
        atlas->pages = page->next;
        drop_page(atlas, page);
    }
    free(atlas);
}

void hl_atlas_begin(Atlas* atlas) {
    atlas->frame++;
    Page** link = &atlas->pages;
    while (*link) {
        Page* page = *link;
        if (page->temporary) {
            *link = page->next;
            drop_page(atlas, page);
        } else {
            link = &page->next;
        }
    }
}

static bool pack(Page* page, int width, int height, int* x, int* y) {
    int at_x = page->x, at_y = page->y, row = page->row;
    if (at_x + width + 1 > page->width) {
        at_x = 1;
        at_y += row + 2;
        row = 0;
    }
    if (at_y + height + 1 > page->height) return false;
    *x = at_x;
    *y = at_y;
    page->x = at_x + width + 2;
    page->y = at_y;
    page->row = height > row ? height : row;
    return true;
}

static bool make_room(Atlas* atlas) {
    if (atlas->kept < PAGE_LIMIT) return true;
    Page** oldest = NULL;
    for (Page** link = &atlas->pages; *link; link = &(*link)->next) {
        Page* page = *link;
        if (page->temporary || page->used == atlas->frame) continue;
        if (!oldest || page->used < (*oldest)->used) oldest = link;
    }
    if (!oldest) return false;
    Page* page = *oldest;
    *oldest = page->next;
    drop_page(atlas, page);
    return true;
}

static Page* find_page(Atlas* atlas, HlTextureFormat format, int width, int height, int* x, int* y) {
    bool fits_page = width <= PAGE_SIZE - 2 && height <= PAGE_SIZE - 2;
    if (fits_page) {
        for (Page* page = atlas->pages; page; page = page->next) {
            if (page->format == format && page->packed &&
                pack(page, width, height, x, y)) return page;
        }
    }
    bool kept = fits_page && make_room(atlas);
    Page* page = calloc(1, sizeof(*page));
    if (!page) return NULL;
    page->width = fits_page ? PAGE_SIZE : width;
    page->height = fits_page ? PAGE_SIZE : height;
    page->format = format;
    page->temporary = !kept;
    page->packed = fits_page;
    page->texture = hl_gpu_texture_new(atlas->paint, format, page->width, page->height);
    if (!page->texture) {
        free(page);
        return NULL;
    }
    if (kept) atlas->kept++;
    page->next = atlas->pages;
    atlas->pages = page;
    if (fits_page) {
        page->x = page->y = 1;
        pack(page, width, height, x, y);
    } else {
        *x = *y = 0;
    }
    return page;
}

bool hl_atlas_image(Atlas* atlas, HlImage image, int width, int height, bool mask, AtlasRegion* region) {
    size_t index = bucket(image, width, height, mask);
    HlTextureFormat format = mask ? HL_TEXTURE_MASK : HL_TEXTURE_RGBA;
    uint64_t revision = hl_image_revision(image);
    for (Slot* slot = atlas->buckets[index]; slot; slot = slot->bucket_next) {
        if (slot->image == image && slot->revision == revision && slot->page->format == format &&
            slot->width == width && slot->height == height) {
            slot->page->used = atlas->frame;
            *region = slot->region;
            return true;
        }
    }
    if (width <= 0 || height <= 0 || (size_t)width > SIZE_MAX / 4 / (size_t)height) return false;
    size_t count = (size_t)width * height * (mask ? 1 : 4);
    uint8_t* pixels = malloc(count);
    Slot* slot = calloc(1, sizeof(*slot));
    int x, y;
    Page* page = NULL;
    if (pixels && slot && hl_image_pixels(image, width, height, mask, pixels))
        page = find_page(atlas, format, width, height, &x, &y);
    bool uploaded = page && hl_gpu_texture_write(page->texture, x, y, width, height, pixels, count);
    free(pixels);
    if (!uploaded) {
        free(slot);
        return false;
    }
    page->used = atlas->frame;
    slot->region = (AtlasRegion){
        page->texture,
        (float)x / page->width, (float)y / page->height,
        (float)(x + width) / page->width, (float)(y + height) / page->height,
        mask,
    };
    slot->image = image;
    hl_image_retain(image);
    slot->revision = revision;
    slot->width = width;
    slot->height = height;
    slot->page = page;
    slot->next = page->slots;
    page->slots = slot;
    slot->bucket_next = atlas->buckets[index];
    atlas->buckets[index] = slot;
    *region = slot->region;
    return true;
}

typedef struct Clip {
    uint32_t x, y, width, height;
} Clip;

typedef struct DrawState {
    float x, y, sx, sy, opacity;
    Clip clip;
    uint32_t stencil;
    bool cut;
    float cut_area[8];
} DrawState;

typedef struct DrawList {
    HlPaint paint;
    Atlas* atlas;
    int32_t width, height;
    DrawState state;
    DrawState* stack;
    size_t stack_count, stack_capacity;
    HlPaintVertex* vertices;
    size_t vertex_count, vertex_capacity;
    HlPaintDraw* draws;
    size_t draw_count, draw_capacity;
    HlPaintDraw clips[255];
    const char* error;
} DrawList;

typedef struct Point {
    float x, y;
} Point;

typedef struct Tint {
    float r, g, b, a;
} Tint;

HlDrawList hl_paint_new_samples(HlDevice device, uint32_t samples) {
    DrawList* list = calloc(1, sizeof(*list));
    if (!list) return NULL;
    list->paint = hl_gpu_paint_new_samples(device, samples);
    if (list->paint) list->atlas = hl_atlas_new(list->paint);
    if (!list->atlas) {
        hl_paint_drop(list);
        return NULL;
    }
    return list;
}

HlDrawList hl_paint_new(HlDevice device) {
    return hl_paint_new_samples(device, 1);
}

void hl_paint_drop(HlDrawList handle) {
    DrawList* list = handle;
    hl_atlas_drop(list->atlas);
    if (list->paint) hl_gpu_paint_drop(list->paint);
    free(list->stack);
    free(list->vertices);
    free(list->draws);
    free(list);
}

bool hl_paint_begin(HlDrawList handle, int32_t width, int32_t height, float w, float h) {
    DrawList* list = handle;
    list->error = NULL;
    if (width <= 0 || height <= 0 || !(w > 0) || !(h > 0)) return false;
    hl_atlas_begin(list->atlas);
    list->width = width;
    list->height = height;
    list->state = (DrawState){.sx = width / w, .sy = height / h, .opacity = 1,
                             .clip = {0, 0, width, height}};
    list->stack_count = 0;
    list->vertex_count = 0;
    list->draw_count = 0;
    return true;
}

static void* grow_list(void* storage, size_t required, size_t* capacity, size_t element) {
    if (required <= *capacity) return storage;
    if (required > SIZE_MAX / element) return NULL;
    size_t next = *capacity > 0 && *capacity <= SIZE_MAX / element / 2 ? *capacity * 2 : 32;
    if (next < required) next = required;
    void* result = realloc(storage, next * element);
    if (result) *capacity = next;
    return result;
}

static bool push_state(DrawList* list) {
    if (list->error) return false;
    DrawState* stack = grow_list(list->stack, list->stack_count + 1, &list->stack_capacity, sizeof(*stack));
    if (!stack) {
        list->error = "cannot grow drawing state stack";
        return false;
    }
    list->stack = stack;
    stack[list->stack_count++] = list->state;
    return true;
}

static HlPaintDraw* append_draw(DrawList* list, HlPaintDraw draw) {
    HlPaintDraw* draws = grow_list(list->draws, list->draw_count + 1, &list->draw_capacity, sizeof(*draws));
    if (!draws) {
        list->error = "cannot grow drawing batches";
        return NULL;
    }
    list->draws = draws;
    draws[list->draw_count] = draw;
    return &draws[list->draw_count++];
}

void hl_paint_translate(HlDrawList handle, float x, float y) {
    DrawList* list = handle;
    if (!push_state(list)) return;
    list->state.x += x * list->state.sx;
    list->state.y += y * list->state.sy;
}

void hl_paint_scale(HlDrawList handle, float scale) {
    DrawList* list = handle;
    list->state.sx *= scale;
    list->state.sy *= scale;
}

static void intersect_clip(DrawState* state, float x, float y, float w, float h) {
    Clip clip = state->clip;
    float left = floorf(state->x + x * state->sx);
    float top = floorf(state->y + y * state->sy);
    float right = ceilf(state->x + (x + w) * state->sx);
    float bottom = ceilf(state->y + (y + h) * state->sy);
    left = fmaxf(left, clip.x);
    top = fmaxf(top, clip.y);
    right = fminf(right, clip.x + clip.width);
    bottom = fminf(bottom, clip.y + clip.height);
    if (left >= right || top >= bottom) {
        state->clip = (Clip){0};
    } else {
        state->clip = (Clip){left, top, right - left, bottom - top};
    }
}

void hl_paint_clip(HlDrawList handle, float x, float y, float w, float h) {
    DrawList* list = handle;
    if (!push_state(list)) return;
    list->state.x += x * list->state.sx;
    list->state.y += y * list->state.sy;
    intersect_clip(&list->state, 0, 0, w, h);
}

void hl_paint_opacity(HlDrawList handle, float alpha) {
    DrawList* list = handle;
    list->state.opacity = alpha;
}

void hl_paint_exclude_shadow(HlDrawList handle, float x, float y, float w, float h,
                               float radius, float blur, float alpha) {
    DrawList* list = handle;
    if (!push_state(list) || alpha < 0.004f || blur <= 0) return;
    float edge = 2 * blur * sinf(asinf(1 - 0.008f / alpha) / 3);
    DrawState* state = &list->state;
    state->cut = true;
    state->cut_area[0] = state->x + (x + w / 2) * state->sx;
    state->cut_area[1] = state->y + (y + h / 2) * state->sy;
    state->cut_area[2] = (w / 2 + edge) * state->sx;
    state->cut_area[3] = (h / 2 + edge) * state->sy;
    state->cut_area[4] = (radius + edge) * state->sx;
}

void hl_paint_restore(HlDrawList handle) {
    DrawList* list = handle;
    if (list->error) return;
    if (list->stack_count == 0) {
        list->error = "drawing state stack is empty";
        return;
    }
    DrawState restored = list->stack[--list->stack_count];
    uint32_t depth = list->state.stencil;
    while (depth > restored.stencil) {
        HlPaintDraw clip = list->clips[depth - 1];
        clip.stencil = depth;
        clip.mode = HL_PAINT_CLIP_POP;
        if (!append_draw(list, clip)) return;
        depth--;
    }
    list->state = restored;
}

void hl_paint_require_software(HlDrawList handle) {
    hl_paint_fail(handle, "drawing effect is unavailable in the GPU renderer");
}

void hl_paint_fail(HlDrawList handle, const char* error) {
    DrawList* list = handle;
    if (!list->error) list->error = error;
}

float hl_paint_origin(HlDrawList handle, bool vertical) {
    DrawList* list = handle;
    return vertical ? list->state.y : list->state.x;
}

float hl_paint_density(HlDrawList handle) {
    DrawList* list = handle;
    return list->state.sx;
}

static HlPaintVertex* reserve_vertices(DrawList* list, HlTexture texture, uint32_t count, HlPaintMode mode) {
    if (list->error) return NULL;
    Clip clip = list->state.clip;
    if (!clip.width || !clip.height || (mode == HL_PAINT_COLOR && list->state.opacity <= 0)) return NULL;
    if (list->vertex_count > UINT32_MAX - count) {
        list->error = "too many vertices in the drawing";
        return NULL;
    }
    HlPaintVertex* vertices = grow_list(list->vertices, list->vertex_count + count,
                                       &list->vertex_capacity, sizeof(*vertices));
    if (!vertices) {
        list->error = "cannot grow drawing vertices";
        return NULL;
    }
    list->vertices = vertices;
    HlPaintDraw* batch = list->draw_count ? &list->draws[list->draw_count - 1] : NULL;
    bool merge = mode == HL_PAINT_COLOR && batch && batch->mode == mode;
    if (!merge || batch->texture != texture || batch->stencil != list->state.stencil ||
        batch->x != clip.x || batch->y != clip.y || batch->width != clip.width || batch->height != clip.height) {
        batch = append_draw(list, (HlPaintDraw){
            .texture = texture, .first = (uint32_t)list->vertex_count,
            .x = clip.x, .y = clip.y, .width = clip.width, .height = clip.height,
            .stencil = list->state.stencil, .mode = mode,
        });
        if (!batch) return NULL;
    }
    batch->count += count;
    HlPaintVertex* first = vertices + list->vertex_count;
    list->vertex_count += count;
    return first;
}

static HlPaintVertex vertex(DrawList* list, Point position, float u, float v, Tint tint) {
    DrawState* state = &list->state;
    return (HlPaintVertex){state->x + position.x * state->sx, state->y + position.y * state->sy,
                           u, v, tint.r, tint.g, tint.b, tint.a * state->opacity};
}

static void quad_vertices(HlPaintVertex* out, const HlPaintVertex* corners) {
    out[0] = corners[0];
    out[1] = corners[1];
    out[2] = corners[2];
    out[3] = corners[1];
    out[4] = corners[3];
    out[5] = corners[2];
}

void hl_paint_triangles(HlDrawList handle, const HlDrawPoint* points, size_t count,
                          float r, float g, float b, float a) {
    DrawList* list = handle;
    if (!count || a <= 0) return;
    if (count > UINT32_MAX) {
        hl_paint_fail(list, "too many path vertices");
        return;
    }
    HlPaintVertex* vertices = reserve_vertices(list, NULL, (uint32_t)count, HL_PAINT_COLOR);
    if (!vertices) return;
    Tint tint = {r, g, b, a};
    for (size_t i = 0; i < count; i++)
        vertices[i] = vertex(list, (Point){points[i].x, points[i].y}, 0, 0, tint);
}

static void quad(DrawList* list, float w, float h, AtlasRegion region, Tint tint) {
    if (w <= 0 || h <= 0 || tint.a <= 0) return;
    HlPaintMode mode = HL_PAINT_COLOR;
    if (list->state.cut) mode = region.mask || !region.texture ? HL_PAINT_MASK_CUT : HL_PAINT_RGBA_CUT;
    HlPaintVertex* vertices = reserve_vertices(list, region.texture, 6, mode);
    if (!vertices) return;
    if (list->state.cut)
        memcpy(list->draws[list->draw_count - 1].effect, list->state.cut_area, sizeof(list->state.cut_area));
    HlPaintVertex corners[] = {
        vertex(list, (Point){0, 0}, region.u0, region.v0, tint),
        vertex(list, (Point){w, 0}, region.u1, region.v0, tint),
        vertex(list, (Point){0, h}, region.u0, region.v1, tint),
        vertex(list, (Point){w, h}, region.u1, region.v1, tint),
    };
    quad_vertices(vertices, corners);
}

void hl_paint_fill(HlDrawList handle, float w, float h, float r, float g, float b, float a) {
    quad(handle, w, h, (AtlasRegion){0}, (Tint){r, g, b, a});
}

static void effect_quad(DrawList* list, HlPaintMode mode, const HlPaintVertex* corners, const float* effect) {
    HlPaintVertex* vertices = reserve_vertices(list, NULL, 6, mode);
    if (!vertices) return;
    quad_vertices(vertices, corners);
    memcpy(list->draws[list->draw_count - 1].effect, effect, sizeof(list->draws[0].effect));
}

void hl_paint_gradient(HlDrawList handle, float w, float h, float r, float g, float b, float a,
                         float r2, float g2, float b2, float a2, float angle, bool radial,
                         float x, float y, float stop) {
    DrawList* list = handle;
    if (w <= 0 || h <= 0) return;
    if (a == 0) {
        r = r2;
        g = g2;
        b = b2;
    }
    if (a2 == 0) {
        r2 = r;
        g2 = g;
        b2 = b;
    }
    stop = fmaxf(0.001f, stop);
    float dx = sinf(angle * 0.01745329252f), dy = -cosf(angle * 0.01745329252f);
    float length = w * fabsf(dx) + h * fabsf(dy);
    float start_x = (w - dx * length) / 2, start_y = (h - dy * length) / 2;
    float radial_x = w * fmaxf(x, 1 - x) * 1.41421356237f * stop;
    float radial_y = h * fmaxf(y, 1 - y) * 1.41421356237f * stop;
    const Point positions[] = {{0, 0}, {w, 0}, {0, h}, {w, h}};
    Tint start = {r, g, b, a};
    HlPaintVertex corners[4];
    for (size_t i = 0; i < 4; i++) {
        Point p = positions[i];
        float u, v;
        if (radial) {
            u = (p.x - w * x) / radial_x;
            v = (p.y - h * y) / radial_y;
        } else {
            u = ((p.x - start_x) * dx + (p.y - start_y) * dy) / (length * stop);
            v = 0;
        }
        corners[i] = vertex(list, p, u, v, start);
    }
    const float effect[8] = {r2, g2, b2, a2 * list->state.opacity, radial ? 1 : 0};
    effect_quad(list, HL_PAINT_GRADIENT, corners, effect);
}

void hl_paint_shadow(HlDrawList handle, float w, float h, float radius, float dx, float dy, float blur,
                       float r, float g, float b, float alpha) {
    DrawList* list = handle;
    if (w <= 0 || h <= 0 || blur <= 0 || alpha <= 0) return;
    float left = dx - blur, right = dx + w + blur;
    float top = dy - blur, bottom = dy + h + blur;
    float x = w / 2 + blur, y = h / 2 + blur;
    Tint tint = {r, g, b, alpha};
    HlPaintVertex corners[] = {
        vertex(list, (Point){left, top}, -x, -y, tint),
        vertex(list, (Point){right, top}, x, -y, tint),
        vertex(list, (Point){left, bottom}, -x, y, tint),
        vertex(list, (Point){right, bottom}, x, y, tint),
    };
    const float effect[8] = {w / 2, h / 2, radius, blur, dx, dy};
    effect_quad(list, HL_PAINT_SHADOW, corners, effect);
}

enum { CORNER_STEPS = 8, OUTLINE_POINTS = 4 * (CORNER_STEPS + 1) };

static void outline(Point* points, float w, float h, const float* radii, float inset) {
    float width = w - 2 * inset, height = h - 2 * inset;
    float limit = fminf(width, height) / 2;
    for (int corner = 0; corner < 4; corner++) {
        float radius = fminf(limit, fmaxf(0, radii[corner] - inset));
        float x = inset + ((corner == 1 || corner == 2) ? width - radius : radius);
        float y = inset + ((corner >= 2) ? height - radius : radius);
        for (int step = 0; step <= CORNER_STEPS; step++) {
            float angle = (corner - 2 + (float)step / CORNER_STEPS) * 1.57079632679f;
            *points++ = (Point){x + radius * cosf(angle), y + radius * sinf(angle)};
        }
    }
}

static void clip_outline(DrawList* list, float w, float h, const float* radii, float inset) {
    if (2 * inset >= fminf(w, h)) {
        list->state.clip = (Clip){0};
        return;
    }
    if (radii[0] <= inset && radii[1] <= inset && radii[2] <= inset && radii[3] <= inset) {
        intersect_clip(&list->state, inset, inset, w - 2 * inset, h - 2 * inset);
        return;
    }
    if (list->state.stencil == 255) {
        list->error = "too many nested rounded clips";
        return;
    }
    HlPaintVertex* vertices = reserve_vertices(list, NULL, OUTLINE_POINTS * 3, HL_PAINT_CLIP_PUSH);
    if (!vertices) return;
    Point points[OUTLINE_POINTS];
    outline(points, w, h, radii, inset);
    Tint white = {1, 1, 1, 1};
    HlPaintVertex center = vertex(list, (Point){w / 2, h / 2}, 0, 0, white);
    for (int i = 0; i < OUTLINE_POINTS; i++) {
        *vertices++ = center;
        *vertices++ = vertex(list, points[i], 0, 0, white);
        *vertices++ = vertex(list, points[(i + 1) % OUTLINE_POINTS], 0, 0, white);
    }
    list->clips[list->state.stencil++] = list->draws[list->draw_count - 1];
}

void hl_paint_shape(HlDrawList handle, float w, float h, float tl, float tr, float bl, float br,
                      float border, float r, float g, float b, float a) {
    DrawList* list = handle;
    if (w <= 0 || h <= 0) return;
    const float radii[] = {tl, tr, br, bl};
    if (border <= 0 || a <= 0) {
        if (tl > 0 || tr > 0 || bl > 0 || br > 0) clip_outline(list, w, h, radii, 0);
        return;
    }
    Point outer[OUTLINE_POINTS], inner[OUTLINE_POINTS];
    bool ring = border > 0 && 2 * border < fminf(w, h);
    outline(outer, w, h, radii, 0);
    if (ring) outline(inner, w, h, radii, border);
    HlPaintVertex* vertices = reserve_vertices(list, NULL, OUTLINE_POINTS * (ring ? 6 : 3), HL_PAINT_COLOR);
    if (!vertices) return;
    Tint tint = {r, g, b, a};
    HlPaintVertex center = vertex(list, (Point){w / 2, h / 2}, 0, 0, tint);
    for (int i = 0; i < OUTLINE_POINTS; i++) {
        int next = (i + 1) % OUTLINE_POINTS;
        HlPaintVertex first = vertex(list, outer[i], 0, 0, tint);
        HlPaintVertex last = vertex(list, outer[next], 0, 0, tint);
        *vertices++ = first;
        *vertices++ = last;
        if (ring) {
            HlPaintVertex inside = vertex(list, inner[i], 0, 0, tint);
            *vertices++ = inside;
            *vertices++ = last;
            *vertices++ = vertex(list, inner[next], 0, 0, tint);
            *vertices++ = inside;
        } else {
            *vertices++ = center;
        }
    }
    clip_outline(list, w, h, radii, border);
}

void hl_paint_image(HlDrawList handle, HlImage image, float w, float h, bool flip_x, bool flip_y, int32_t tint) {
    DrawList* list = handle;
    if (list->error || w <= 0 || h <= 0) return;
    Clip clip = list->state.clip;
    if (!clip.width || !clip.height || list->state.opacity <= 0) return;
    int width = hl_image_dimension(image, false);
    int height = hl_image_dimension(image, true);
    if (hl_image_vector(image)) {
        width = fmaxf(1, roundf(w * list->state.sx));
        height = fmaxf(1, roundf(h * list->state.sy));
    }
    bool mask = tint >= 0;
    AtlasRegion region;
    if (!hl_atlas_image(list->atlas, image, width, height, mask, &region)) {
        list->error = "cannot upload drawing image";
        return;
    }
    if (flip_x) {
        float old = region.u0;
        region.u0 = region.u1;
        region.u1 = old;
    }
    if (flip_y) {
        float old = region.v0;
        region.v0 = region.v1;
        region.v1 = old;
    }
    Tint color = mask ? (Tint){(tint >> 16) / 255.0f, ((tint >> 8) & 255) / 255.0f, (tint & 255) / 255.0f, 1}
                      : (Tint){1, 1, 1, 1};
    quad(list, w, h, region, color);
}

int32_t hl_paint_present(HlDrawList handle, HlSurface surface) {
    DrawList* list = handle;
    if (!list->error && list->stack_count != 0) list->error = "unbalanced drawing state stack";
    if (list->error) return HL_FRAME_ERROR;
    int32_t status = hl_gpu_paint(list->paint, surface, list->width, list->height,
                                   list->vertices, list->vertex_count, list->draws, list->draw_count);
    if (status == HL_FRAME_ERROR) list->error = hl_gpu_error();
    return status;
}

const char* hl_paint_error(HlDrawList handle) {
    DrawList* list = handle;
    return list->error ? list->error : "cannot draw the frame";
}

void hl_paint_segment(HlDrawList list, float x, float y, float u, float v, float width, int32_t cap,
                      float r, float g, float b, float a) {
    double length = __builtin_hypot(u-x,v-y);
    if (!(length > 0) || width <= 0) return;
    float dx = (u-x)*width/(2*length), dy = (v-y)*width/(2*length);
    if (cap == 2) {
        x -= dx;
        y -= dy;
        u += dx;
        v += dy;
    }
    HlDrawPoint p = {x-dy,y+dx}, q = {x+dy,y-dx}, s = {u-dy,v+dx}, t = {u+dy,v-dx};
    HlDrawPoint vertices[] = {p,q,s,s,q,t};
    hl_paint_triangles(list, vertices, 6, r, g, b, a);
}

#include <string.h>
#include <vulkan/vulkan.h>
#include <wayland-client.h>
#include <xcb/xcb.h>
#include <xcb/shm.h>

static int vulkan, wayland, xcb;
static _Thread_local char *error;

// Naga emits array strides on function locals. SPIR-V 1.5 forbids them.
static void properties(VkPhysicalDevice device, VkPhysicalDeviceProperties *out) {
    vkGetPhysicalDeviceProperties(device, out);
    out->apiVersion = VK_API_VERSION_1_1;
}

static void properties2(VkPhysicalDevice device, VkPhysicalDeviceProperties2 *out) {
    vkGetPhysicalDeviceProperties2(device, out);
    out->properties.apiVersion = VK_API_VERSION_1_1;
}

static PFN_vkVoidFunction instance_function(VkInstance instance, const char *name) {
    if (!strcmp(name, "vkGetPhysicalDeviceProperties")) return (PFN_vkVoidFunction)properties;
    if (!strcmp(name, "vkGetPhysicalDeviceProperties2") || !strcmp(name, "vkGetPhysicalDeviceProperties2KHR"))
        return (PFN_vkVoidFunction)properties2;
    return vkGetInstanceProcAddr(instance, name);
}

void *hl_graphics_service(const char *name, int flags) {
    if (name && !strcmp(name, "libvulkan.so.1")) return &vulkan;
    if (name && !strcmp(name, "libwayland-client.so.0")) return &wayland;
    if (name && (!strcmp(name, "libxcb.so.1") || !strcmp(name, "libxcb-shm.so.0"))) return &xcb;
    error = "graphics service unavailable";
    return NULL;
}

char *hl_graphics_error(void) {
    char *result = error;
    error = NULL;
    return result;
}

int hl_graphics_release(void *service) { return 0; }

void *hl_graphics_function(void *service, const char *name) {
#define ENTRY(symbol) if (!strcmp(name, #symbol)) return (void *)&symbol
    if (service == &vulkan) {
        if (!strcmp(name, "vkGetInstanceProcAddr")) return (void *)instance_function;
    }
    if (!service || service == &xcb) {
        ENTRY(xcb_create_gc);
        ENTRY(xcb_flush);
        ENTRY(xcb_free_gc);
        ENTRY(xcb_generate_id);
        ENTRY(xcb_get_geometry);
        ENTRY(xcb_get_geometry_reply);
        ENTRY(xcb_put_image);
        ENTRY(xcb_copy_area);
        ENTRY(xcb_free_pixmap);
        ENTRY(xcb_get_extension_data);
        ENTRY(xcb_connection_has_error);
        ENTRY(xcb_get_maximum_request_length);
        ENTRY(xcb_shm_query_version);
        ENTRY(xcb_shm_query_version_reply);
        ENTRY(xcb_shm_attach);
        ENTRY(xcb_shm_detach);
        ENTRY(xcb_shm_create_pixmap);
        ENTRY(xcb_shm_id);
    }
    if (!service || service == &wayland) {
        ENTRY(wl_display_get_registry);
        ENTRY(wl_display_sync);
        ENTRY(wl_registry_add_listener);
        ENTRY(wl_registry_bind);
        ENTRY(wl_buffer_destroy);
        ENTRY(wl_shm_create_pool);
        ENTRY(wl_shm_pool_create_buffer);
        ENTRY(wl_shm_pool_destroy);
        ENTRY(wl_surface_attach);
        ENTRY(wl_surface_damage);
        ENTRY(wl_surface_commit);
        ENTRY(wl_shm_interface);
        ENTRY(wl_display_connect_to_fd);
        ENTRY(wl_display_connect);
        ENTRY(wl_display_disconnect);
        ENTRY(wl_display_get_fd);
        ENTRY(wl_display_roundtrip);
        ENTRY(wl_display_read_events);
        ENTRY(wl_display_prepare_read);
        ENTRY(wl_display_cancel_read);
        ENTRY(wl_display_dispatch);
        ENTRY(wl_display_dispatch_pending);
        ENTRY(wl_display_set_max_buffer_size);
        ENTRY(wl_display_get_error);
        ENTRY(wl_display_get_protocol_error);
        ENTRY(wl_display_flush);
        ENTRY(wl_event_queue_destroy);
        ENTRY(wl_display_create_queue);
        ENTRY(wl_display_roundtrip_queue);
        ENTRY(wl_display_prepare_read_queue);
        ENTRY(wl_display_dispatch_queue);
        ENTRY(wl_display_dispatch_queue_pending);
        ENTRY(wl_proxy_create);
        ENTRY(wl_proxy_destroy);
        ENTRY(wl_proxy_add_listener);
        ENTRY(wl_proxy_get_listener);
        ENTRY(wl_proxy_add_dispatcher);
        ENTRY(wl_proxy_marshal_array_constructor);
        ENTRY(wl_proxy_marshal_array_constructor_versioned);
        ENTRY(wl_proxy_marshal_array);
        ENTRY(wl_proxy_set_user_data);
        ENTRY(wl_proxy_get_user_data);
        ENTRY(wl_proxy_get_id);
        ENTRY(wl_proxy_get_class);
        ENTRY(wl_proxy_get_display);
        ENTRY(wl_proxy_set_queue);
        ENTRY(wl_proxy_get_version);
        ENTRY(wl_proxy_create_wrapper);
        ENTRY(wl_proxy_wrapper_destroy);
        ENTRY(wl_log_set_handler_client);
        ENTRY(wl_list_init);
        ENTRY(wl_list_insert);
        ENTRY(wl_list_remove);
        ENTRY(wl_list_length);
        ENTRY(wl_list_empty);
        ENTRY(wl_list_insert_list);
        ENTRY(wl_array_init);
        ENTRY(wl_array_release);
        ENTRY(wl_array_add);
        ENTRY(wl_array_copy);
        ENTRY(wl_proxy_marshal_constructor);
        ENTRY(wl_proxy_marshal_constructor_versioned);
        ENTRY(wl_proxy_marshal);
    }
#undef ENTRY
    error = "graphics function unavailable";
    return NULL;
}

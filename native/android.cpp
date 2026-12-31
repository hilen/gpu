#include "DynamicLib.h"
#include <android/hardware_buffer.h>
#include <android/native_window.h>
#include <vulkan/vulkan.h>

namespace dawn {
namespace {
int vulkan;
int window;
}

DynamicLib::~DynamicLib() = default;

bool DynamicLib::Open(const std::string& name, std::string* error) {
    return Open(name, {}, error);
}

bool DynamicLib::Open(const std::string& name, std::span<const std::string>, std::string* error) {
    mHandle = name == "libvulkan.so" ? &vulkan : name == "libnativewindow.so" ? &window : nullptr;
    if (!mHandle && error) *error = "unavailable Android graphics service: " + name;
    return Valid();
}

bool DynamicLib::OpenLoaded(const std::string& name, std::string* error) {
    return Open(name, error);
}

void DynamicLib::Close() { mHandle = nullptr; }
bool DynamicLib::Valid() const { return mHandle != nullptr; }

void* DynamicLib::GetProc(const std::string& name, std::string* error) const {
    if (mHandle == &vulkan && name == "vkGetInstanceProcAddr")
        return reinterpret_cast<void*>(&vkGetInstanceProcAddr);
    if (mHandle == &window) {
        if (name == "AHardwareBuffer_acquire") return reinterpret_cast<void*>(&AHardwareBuffer_acquire);
        if (name == "AHardwareBuffer_release") return reinterpret_cast<void*>(&AHardwareBuffer_release);
        if (name == "AHardwareBuffer_describe") return reinterpret_cast<void*>(&AHardwareBuffer_describe);
        if (name == "ANativeWindow_acquire") return reinterpret_cast<void*>(&ANativeWindow_acquire);
        if (name == "ANativeWindow_release") return reinterpret_cast<void*>(&ANativeWindow_release);
    }
    if (error) *error = "unavailable Android graphics function: " + name;
    return nullptr;
}
}

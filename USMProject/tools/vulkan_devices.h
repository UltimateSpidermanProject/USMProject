#pragma once

#include <vulkan/vulkan_core.h>

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace openusm::render {

// The adapter that drives the panel need not be the adapter that renders.
// Keep the loader's order when several cards have the same priority.
struct VulkanCandidate {
    VkPhysicalDevice handle;
    VkPhysicalDeviceType type;
    std::uint32_t vendor;
    std::uint32_t index;
};
enum class GpuPreference { Auto, Nvidia, Amd, Intel, Integrated, System };

inline GpuPreference gpu_preference(std::string_view value) {
    if (value=="nvidia") return GpuPreference::Nvidia;
    if (value=="amd") return GpuPreference::Amd;
    if (value=="intel") return GpuPreference::Intel;
    if (value=="integrated") return GpuPreference::Integrated;
    if (value=="system") return GpuPreference::System;
    return GpuPreference::Auto;
}
inline const char* gpu_type(VkPhysicalDeviceType type) {
    switch (type) {
    case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: return "discrete";
    case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return "integrated";
    case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: return "virtual";
    case VK_PHYSICAL_DEVICE_TYPE_CPU: return "cpu";
    default: return "other";
    }
}
inline bool matches_gpu(const VulkanCandidate& c, GpuPreference pref) {
    switch (pref) {
    case GpuPreference::Nvidia: return c.vendor==0x10de;
    case GpuPreference::Amd: return c.vendor==0x1002;
    case GpuPreference::Intel: return c.vendor==0x8086;
    case GpuPreference::Integrated: return c.type==VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
    default: return true;
    }
}
inline int gpu_priority(const VulkanCandidate& c,GpuPreference pref) {
    if (pref==GpuPreference::System) return 0;
    if (c.type==VK_PHYSICAL_DEVICE_TYPE_CPU) return 10;
    const int base=matches_gpu(c,pref) ? 0 : 5;
    switch (c.type) {
    case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: return base;
    case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return base+1;
    case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: return base+2;
    default: return base+3;
    }
}

template<class Try>
bool select_vulkan_device(std::vector<VulkanCandidate>& choices,GpuPreference pref,Try try_adapter) {
    std::stable_sort(choices.begin(),choices.end(),[pref](const auto& a,const auto& b) {
        return gpu_priority(a,pref)<gpu_priority(b,pref);
    });
    for (const auto& c : choices)
        if (try_adapter(c)) return true;
    return false;
}

// Some Windows installations return VK_INCOMPLETE even on the count-only
// query. Vulkan allows supplying storage on the first call. On VK_INCOMPLETE
// the returned count is the number written, not the capacity needed.
template<class Enumerate>
std::vector<VkPhysicalDevice> try_vulkan_device_list(Enumerate& enumerate) {
    for (std::uint32_t capacity = 8; capacity <= 128; capacity *= 2) {
        std::vector<VkPhysicalDevice> devices(capacity);
        std::uint32_t written = capacity;
        const VkResult result = enumerate(&written, devices.data());
        if (result == VK_INCOMPLETE) continue;
        if (result != VK_SUCCESS)
            throw std::runtime_error("List Vulkan devices (VkResult " + std::to_string(result) + ")");
        if (!written) throw std::runtime_error("Vulkan found no graphics devices");
        if (written > capacity) throw std::runtime_error("Vulkan returned an invalid device count");
        devices.resize(written);
        if (std::find(devices.begin(), devices.end(), nullptr) != devices.end())
            throw std::runtime_error("Vulkan returned an invalid graphics device");
        return devices;
    }
    return {};  // Only five successive VK_INCOMPLETE results can reach here.
}

template<class Enumerate, class Restart>
std::vector<VkPhysicalDevice> enumerate_vulkan_devices(Enumerate enumerate, Restart restart) {
    auto devices = try_vulkan_device_list(enumerate);
    if (devices.empty() && restart()) devices = try_vulkan_device_list(enumerate);
    if (devices.empty())
        throw std::runtime_error("Vulkan could not list all graphics devices (VK_INCOMPLETE, VkResult 5)");
    return devices;
}

template<class Enumerate>
std::vector<VkPhysicalDevice> enumerate_vulkan_devices(Enumerate enumerate) {
    return enumerate_vulkan_devices(enumerate, [] { return false; });
}

}  // namespace openusm::render

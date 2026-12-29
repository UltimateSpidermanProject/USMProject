#pragma once

#include <vulkan/vulkan_core.h>

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace openusm::render {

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

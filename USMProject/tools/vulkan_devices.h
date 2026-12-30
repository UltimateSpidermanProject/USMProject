#pragma once

#include <vulkan/vulkan_core.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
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
    std::uint32_t device = 0;
    std::array<std::uint8_t,VK_UUID_SIZE> uuid{};
    std::string id{};
};
// Compute keys before preference sorting. A zero or repeated UUID is not an
// identity. Older drivers get a model-relative ordinal, never a global index.
inline void identify_vulkan_devices(std::vector<VulkanCandidate>& devices) {
    for (auto it=devices.begin();it!=devices.end();++it) {
        auto& c=*it;
        if (std::any_of(c.uuid.begin(),c.uuid.end(),[](auto b){return b!=0;}) &&
            std::count_if(devices.begin(),devices.end(),[&](const auto& d){return d.uuid==c.uuid;})==1) {
            constexpr char digits[]="0123456789abcdef";
            c.id="vk-";
            for (auto byte:c.uuid) {
                c.id+=digits[byte>>4];
                c.id+=digits[byte&15];
            }
        } else {
            const auto ordinal=std::count_if(devices.begin(),it,[&](const auto& d) {
                return d.vendor==c.vendor && d.device==c.device;
            });
            char key[40];
            std::snprintf(key,sizeof key,"pci-%08x-%08x-%u",static_cast<unsigned>(c.vendor),
                          static_cast<unsigned>(c.device),static_cast<unsigned>(ordinal));
            c.id=key;
        }
    }
}

inline bool is_vulkan_device_id(std::string_view value) {
    const auto hex=[](std::string_view text) {
        return text.find_first_not_of("0123456789abcdef")==std::string_view::npos;
    };
    if (value.size()==35 && value.substr(0,3)=="vk-") return hex(value.substr(3));
    if (value.size()<23 || value.size()>25 || value.substr(0,4)!="pci-" ||
        !hex(value.substr(4,8)) || value[12]!='-' || !hex(value.substr(13,8)) || value[21]!='-') return false;
    const auto ordinal=value.substr(22);
    return ordinal.find_first_not_of("0123456789")==std::string_view::npos &&
           (ordinal.size()==1 || ordinal.front()!='0') && (ordinal.size()<3 || ordinal<="127");
}

enum class GpuPreference { Auto, Nvidia, Amd, Intel, Integrated, System, Device };
struct GpuRequest {
    GpuPreference mode;
    std::string id;
    GpuRequest(GpuPreference choice,std::string_view key={}) : mode(choice),id(key) {}
};

inline GpuRequest gpu_preference(std::string_view value) {
    if (is_vulkan_device_id(value)) return {GpuPreference::Device,value};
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
inline bool matches_gpu(const VulkanCandidate& c, const GpuRequest& pref) {
    switch (pref.mode) {
    case GpuPreference::Device: return c.id==pref.id;
    case GpuPreference::Nvidia: return c.vendor==0x10de;
    case GpuPreference::Amd: return c.vendor==0x1002;
    case GpuPreference::Intel: return c.vendor==0x8086;
    case GpuPreference::Integrated: return c.type==VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
    default: return true;
    }
}
inline int gpu_priority(const VulkanCandidate& c,const GpuRequest& pref) {
    if (pref.mode==GpuPreference::System) return 0;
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
bool select_vulkan_device(std::vector<VulkanCandidate>& choices,const GpuRequest& pref,Try try_adapter) {
    std::stable_sort(choices.begin(),choices.end(),[&pref](const auto& a,const auto& b) {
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

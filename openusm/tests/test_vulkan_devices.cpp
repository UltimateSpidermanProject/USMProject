#include "test_harness.h"
#include "tools/vulkan_devices.h"

using openusm::render::enumerate_vulkan_devices;

namespace {
// Opaque handles are only compared, never passed to the driver.
int tokens[2]{};
const auto gpu = reinterpret_cast<VkPhysicalDevice>(&tokens[0]);
const auto other = reinterpret_cast<VkPhysicalDevice>(&tokens[1]);

template<class Enumerate>
std::string failure(Enumerate enumerate) {
    try {
        enumerate_vulkan_devices(enumerate);
    } catch (const std::runtime_error& error) {
        return error.what();
    }
    return {};
}
}  // namespace

OPENUSM_TEST(VulkanDevices, avoids_incomplete_count_only_query) {
    int calls = 0;
    const auto devices = enumerate_vulkan_devices([&](std::uint32_t* count, VkPhysicalDevice* out) {
        ++calls;
        if (!out) return VK_INCOMPLETE;
        out[0] = gpu;
        *count = 1;
        return VK_SUCCESS;
    });
    CHECK_EQ(calls, 1);
    CHECK_EQ(devices.size(), 1u);
    CHECK_TRUE(devices[0] == gpu);
}

OPENUSM_TEST(VulkanDevices, discards_partial_handles_and_retries_with_more_space) {
    std::uint32_t first = 0;
    const auto devices = enumerate_vulkan_devices([&](std::uint32_t* count, VkPhysicalDevice* out) {
        if (!first) {
            first = *count;
            out[0] = other;
            *count = 1;
            return VK_INCOMPLETE;
        }
        CHECK_TRUE(*count > first);
        out[0] = gpu;
        out[1] = other;
        *count = 2;
        return VK_SUCCESS;
    });
    CHECK_EQ(devices.size(), 2u);
    CHECK_TRUE(devices[0] == gpu && devices[1] == other);
}

OPENUSM_TEST(VulkanDevices, persistent_incomplete_is_bounded) {
    int calls = 0;
    const auto error = failure([&](std::uint32_t* count, VkPhysicalDevice*) {
        ++calls;
        *count = 0;
        return VK_INCOMPLETE;
    });
    CHECK_EQ(calls, 5);
    CHECK_TRUE(error.find("VK_INCOMPLETE") != std::string::npos);
}

OPENUSM_TEST(VulkanDevices, preserves_driver_error_without_retry) {
    int calls = 0;
    const auto error = failure([&](std::uint32_t*, VkPhysicalDevice*) {
        ++calls;
        return VK_ERROR_INITIALIZATION_FAILED;
    });
    CHECK_EQ(calls, 1);
    CHECK_TRUE(error.find("VkResult -3") != std::string::npos);
}

OPENUSM_TEST(VulkanDevices, rejects_empty_oversized_and_null_results) {
    for (const std::uint32_t value : {0u, 1024u, 1u}) {
        CHECK_FALSE(failure([=](std::uint32_t* count, VkPhysicalDevice*) {
            *count = value;
            return VK_SUCCESS;
        }).empty());
    }
}

OPENUSM_TEST(VulkanDevices, retries_one_clean_instance_after_five_full_buffers) {
    int attempts = 0;
    int restarts = 0;
    const auto devices = enumerate_vulkan_devices([&](std::uint32_t* count, VkPhysicalDevice* out) {
        ++attempts;
        if (!restarts) {
            // The switchable graphics layer returned exactly the capacity
            // with VK_INCOMPLETE each time, even with space for 128 GPUs.
            std::fill_n(out,*count,other);
            return VK_INCOMPLETE;
        }
        CHECK_EQ(*count,8u);
        out[0] = gpu;
        out[1] = other;
        *count = 2;
        return VK_SUCCESS;
    }, [&] {
        CHECK_EQ(attempts,5);
        ++restarts;
        return true;
    });
    CHECK_EQ(attempts,6);
    CHECK_EQ(restarts,1);
    CHECK_EQ(devices.size(),2u);
    CHECK_TRUE(devices[0] == gpu && devices[1] == other);
}

OPENUSM_TEST(VulkanDevices, no_layer_filter_for_healthy_or_transient_lists_or_other_errors) {
    int restarts = 0;
    for (int partial : {0,1,4}) {
        const auto result = enumerate_vulkan_devices([&](std::uint32_t* count, VkPhysicalDevice* out) {
            if (partial-- > 0) return VK_INCOMPLETE;
            *count = 1;
            out[0] = gpu;
            return VK_SUCCESS;
        }, [&] { ++restarts; return true; });
        CHECK_EQ(result.size(),1u);
    }
    std::string error;
    try {
        enumerate_vulkan_devices([](std::uint32_t*, VkPhysicalDevice*) {
            return VK_ERROR_INITIALIZATION_FAILED;
        }, [&] { ++restarts; return true; });
    } catch (const std::runtime_error& e) { error = e.what(); }
    CHECK_TRUE(error.find("VkResult -3") != std::string::npos);
    CHECK_EQ(restarts,0);
}

OPENUSM_TEST(VulkanDevices, second_instance_cannot_trigger_a_restart_loop) {
    int attempts = 0;
    int restarts = 0;
    std::string error;
    try {
        enumerate_vulkan_devices([&](std::uint32_t*, VkPhysicalDevice*) {
            ++attempts;
            return VK_INCOMPLETE;
        }, [&] { ++restarts; return true; });
    } catch (const std::runtime_error& e) { error = e.what(); }
    CHECK_TRUE(error.find("VK_INCOMPLETE") != std::string::npos);
    CHECK_EQ(attempts,10);
    CHECK_EQ(restarts,1);
}

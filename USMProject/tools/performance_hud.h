#pragma once

#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>

#include <windows.h>
#include <psapi.h>

namespace performance_hud {

inline std::optional<unsigned> process_memory_mib() {
    PROCESS_MEMORY_COUNTERS memory{};
    memory.cb = sizeof(memory);
    if (!K32GetProcessMemoryInfo(GetCurrentProcess(),&memory,sizeof(memory))) return std::nullopt;
    return static_cast<unsigned>(memory.WorkingSetSize >> 20);
}

inline std::optional<unsigned long long> process_cpu_ticks() {
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!GetProcessTimes(GetCurrentProcess(),&created,&exited,&kernel,&user)) return std::nullopt;
    const auto ticks=[](FILETIME time) {
        return (static_cast<unsigned long long>(time.dwHighDateTime)<<32)|time.dwLowDateTime;
    };
    return ticks(kernel)+ticks(user);
}

struct GpuSample {
    std::optional<unsigned> load, temperature, milliwatts, memory_used, memory_total;
};

template<class Function>
Function nvml_symbol(HMODULE dll, const char* name) {
    const auto address = GetProcAddress(dll,name);
    Function function = nullptr;
    static_assert(sizeof(function) == sizeof(address));
    std::memcpy(&function,&address,sizeof(function));
    return function;
}

// Resolve the vendor's read-only monitoring API dynamically. The renderer's
// device UUID selects the adapter even on systems with multiple GPUs.
inline GpuSample sample_nvidia(const std::array<unsigned char,16>& uuid) {
    struct Memory { unsigned long long total, free, used; };
    struct Utilization { unsigned gpu, memory; };
    using Device=void*;

    struct Library {
        HMODULE dll=LoadLibraryExW(L"nvml.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        using Call=int(*)();
        bool ready=false;
        Library() {
            if (dll)
                if (const auto init=nvml_symbol<Call>(dll,"nvmlInit_v2")) ready=init()==0;
        }
        ~Library() {
            if (!dll) return;
            if (ready)
                if (const auto shutdown=nvml_symbol<Call>(dll,"nvmlShutdown")) shutdown();
            FreeLibrary(dll);
        }
    };
    static const Library driver;
    GpuSample result;
    if (!driver.ready) return result;
    const auto find=nvml_symbol<int(*)(const char*,Device*)>(driver.dll,"nvmlDeviceGetHandleByUUID");
    if (!find) return result;

    char id[41]="GPU-";
    std::size_t n=4;
    for (std::size_t i=0; i<uuid.size(); ++i) {
        if (i==4 || i==6 || i==8 || i==10) id[n++]='-';
        std::snprintf(id+n,3,"%02x",static_cast<unsigned>(uuid[i]));
        n+=2;
    }
    Device device{};
    if (find(id,&device)!=0) return result;

    if (const auto temperature=nvml_symbol<int(*)(Device,int,unsigned*)>(driver.dll,"nvmlDeviceGetTemperature")) {
        unsigned value=0;
        if (temperature(device,0,&value)==0) result.temperature=value;
    }
    if (const auto power=nvml_symbol<int(*)(Device,unsigned*)>(driver.dll,"nvmlDeviceGetPowerUsage")) {
        unsigned value=0;
        if (power(device,&value)==0) result.milliwatts=value;
    }
    if (const auto utilization=nvml_symbol<int(*)(Device,Utilization*)>(driver.dll,"nvmlDeviceGetUtilizationRates")) {
        Utilization value{};
        if (utilization(device,&value)==0) result.load=value.gpu;
    }
    if (const auto memory=nvml_symbol<int(*)(Device,Memory*)>(driver.dll,"nvmlDeviceGetMemoryInfo")) {
        Memory value{};
        if (memory(device,&value)==0) {
            result.memory_used=static_cast<unsigned>(value.used>>20);
            result.memory_total=static_cast<unsigned>(value.total>>20);
        }
    }
    return result;
}

// Keep the driver query off the render thread. This uses the same Windows
// thread pool as the diagnostics writer.
class NvidiaSampler {
public:
    NvidiaSampler() = default;
    NvidiaSampler(const NvidiaSampler&) = delete;
    NvidiaSampler& operator=(const NvidiaSampler&) = delete;
    ~NvidiaSampler() {
        if (!work_) return;
        WaitForThreadpoolWorkCallbacks(work_,TRUE);
        CloseThreadpoolWork(work_);
    }

    bool pending() const { return pending_; }

    void start(const std::array<unsigned char,16>& uuid) {
        if (pending_) return;
        if (!work_) work_ = CreateThreadpoolWork(&NvidiaSampler::sample,this,nullptr);
        if (!work_) return;
        uuid_ = uuid;
        pending_ = true;
        SubmitThreadpoolWork(work_);
    }

    std::optional<GpuSample> take() {
        if (!ready_.exchange(false,std::memory_order_acquire)) return std::nullopt;
        pending_ = false;
        return value_;
    }

private:
    static void CALLBACK sample(PTP_CALLBACK_INSTANCE, void* context, PTP_WORK) noexcept {
        auto& self = *static_cast<NvidiaSampler*>(context);
        self.value_ = sample_nvidia(self.uuid_);
        self.ready_.store(true,std::memory_order_release);
    }

    PTP_WORK work_ = nullptr;
    bool pending_ = false;
    std::atomic<bool> ready_{false};
    std::array<unsigned char,16> uuid_{};
    GpuSample value_;
};

} // namespace performance_hud

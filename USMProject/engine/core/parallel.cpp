// The thread pool API needs Windows 7 declarations. This must precede every
// include, because the C runtime headers already define a lower default.
#ifdef _WIN32
#if !defined(_WIN32_WINNT) || _WIN32_WINNT < 0x0601
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#endif

#include "core/parallel.h"

#include <atomic>
#include <cstdlib>
#include <exception>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <thread>
#endif

namespace openusm::parallel {

namespace {

unsigned detect_workers() noexcept {
    if (const char* forced = std::getenv("OPENUSM_THREADS"); forced && *forced) {
        const auto value = std::strtoul(forced, nullptr, 10);
        return static_cast<unsigned>(std::clamp<unsigned long>(value, 1, 64));
    }
#ifdef _WIN32
    const auto active = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
#else
    const auto active = std::thread::hardware_concurrency();
#endif
    return std::clamp<unsigned>(active ? static_cast<unsigned>(active) : 1u, 1u, 16u);
}

struct Job {
    const std::function<void(std::size_t)>* body = nullptr;
    std::size_t index = 0;
    std::exception_ptr error;
    std::atomic<bool> taken{false};

    // Whoever comes first, a worker or the caller, does it.
    void run() noexcept {
        if (taken.exchange(true, std::memory_order_relaxed)) return;
        try {
            (*body)(index);
        } catch (...) {
            error = std::current_exception();
        }
    }
#ifdef _WIN32
    static void CALLBACK callback(PTP_CALLBACK_INSTANCE, void* context, PTP_WORK) {
        static_cast<Job*>(context)->run();
    }
#endif
};

}  // namespace

unsigned worker_count() noexcept {
    static const unsigned count = detect_workers();
    return count;
}

void run_jobs(std::size_t jobs, const std::function<void(std::size_t)>& job) {
    if (jobs == 0) return;
    std::vector<Job> work(jobs);
    for (std::size_t j = 0; j < jobs; ++j) {
        work[j].body = &job;
        work[j].index = j;
    }
#ifdef _WIN32
    std::vector<PTP_WORK> handles;
    handles.reserve(jobs);
    for (std::size_t j = 1; j < jobs; ++j) {
        if (auto* handle = CreateThreadpoolWork(&Job::callback, &work[j], nullptr)) {
            SubmitThreadpoolWork(handle);
            handles.push_back(handle);
        } else {
            work[j].run();
        }
    }
    // The pool may be busy with a district, or the machine with something else:
    // the caller does what no worker has begun instead of waiting for it.
    for (auto& item : work) item.run();
    for (auto* handle : handles) {
        WaitForThreadpoolWorkCallbacks(handle, TRUE);
        CloseThreadpoolWork(handle);
    }
#else
    std::vector<std::thread> threads;
    threads.reserve(jobs);
    for (std::size_t j = 1; j < jobs; ++j) threads.emplace_back([&work, j] { work[j].run(); });
    for (auto& item : work) item.run();
    for (auto& thread : threads) thread.join();
#endif
    for (auto& item : work)
        if (item.error) std::rethrow_exception(item.error);
}

}  // namespace openusm::parallel

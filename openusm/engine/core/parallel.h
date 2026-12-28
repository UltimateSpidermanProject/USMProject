#pragma once

// Small fork-join helpers for data-parallel loops.
//
// Work is split into contiguous index ranges and the call returns only after
// every range has finished. On Windows the system thread pool runs the jobs,
// because the default MinGW-w64 thread model has no std::thread; elsewhere
// std::thread is used. The calling thread runs the first job itself, and then
// every other one that no worker has begun.

#include <algorithm>
#include <cstddef>
#include <functional>

namespace openusm::parallel {

// Workers used by the helpers: the active processor count, clamped to 1..16.
// The environment variable OPENUSM_THREADS overrides it; 1 forces sequential
// execution, which is useful to compare results or to diagnose timing.
[[nodiscard]] unsigned worker_count() noexcept;

// Calls job(j) once for every j in [0, jobs), concurrently.
void run_jobs(std::size_t jobs, const std::function<void(std::size_t)>& job);

// Calls body(i) exactly once for every i in [0, count). Each worker receives at
// least min_per_worker indices; small loops run on the calling thread. body
// must be safe to call concurrently for different indices.
template<class Body>
void for_each_index(std::size_t count, const Body& body, std::size_t min_per_worker = 64) {
    const std::size_t per_worker = std::max<std::size_t>(min_per_worker, 1);
    const std::size_t jobs = std::min<std::size_t>(count/per_worker, worker_count());
    if (jobs <= 1) {
        for (std::size_t i = 0; i < count; ++i) body(i);
        return;
    }
    run_jobs(jobs, [&](std::size_t job) {
        const std::size_t first = count*job/jobs, last = count*(job+1)/jobs;
        for (std::size_t i = first; i < last; ++i) body(i);
    });
}

}  // namespace openusm::parallel

// U11: where the main thread's time went, by part, each without what it called
// (--event-probe cost). Elsewhere, and on the workers, it does nothing.
#pragma once

#include <chrono>
#include <map>
#include <string>
#include <utility>

inline thread_local std::map<std::string, double>* g_cost_parts = nullptr;

struct CostSpan {
    explicit CostSpan(const char* name) : name_(name), outer_(g_cost_parts ? std::exchange(open_, this) : nullptr) {}
    CostSpan(const CostSpan&) = delete;
    CostSpan& operator=(const CostSpan&) = delete;
    ~CostSpan() {
        if (open_ != this) return;
        const double spent = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started_).count();
        (*g_cost_parts)[name_] += spent - inner_;
        if (outer_) outer_->inner_ += spent;
        open_ = outer_;
    }

private:
    inline static thread_local CostSpan* open_ = nullptr;
    const char* name_;
    CostSpan* outer_;
    double inner_ = 0;
    std::chrono::steady_clock::time_point started_ = std::chrono::steady_clock::now();
};

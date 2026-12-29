// U11: where the main thread's time went, by part, each without what it called
// (--event-probe cost). Elsewhere, and on the workers, it does nothing.
#pragma once

#include <chrono>
#include <map>
#include <string>

inline thread_local std::map<std::string, double>* g_cost_parts = nullptr;

struct CostSpan {
    explicit CostSpan(const char* name) : name_(name), costs_(g_cost_parts) {
        if (!costs_) return;
        started_ = std::chrono::steady_clock::now();
        previous_children_ = children_ms_;
        children_ms_ = 0;
        ++depth_;
    }
    CostSpan(const CostSpan&) = delete;
    CostSpan& operator=(const CostSpan&) = delete;
    ~CostSpan() {
        if (!costs_) return;
        const double spent = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started_).count();
        (*costs_)[name_] += spent - children_ms_;
        children_ms_ = --depth_ ? previous_children_ + spent : 0;
    }

private:
    inline static thread_local double children_ms_ = 0;
    inline static thread_local unsigned depth_ = 0;
    const char* name_;
    std::map<std::string, double>* costs_;
    double previous_children_ = 0;
    std::chrono::steady_clock::time_point started_{};
};

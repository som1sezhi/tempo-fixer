#pragma once

#include <atomic>
#include <cstdint>

struct ProgressTracker {
    std::atomic<std::uint64_t> done{0};
    std::atomic<std::uint64_t> total{0};

    void SetDone(std::uint64_t n) { done.store(n, std::memory_order_relaxed); }

    void SetTotal(std::uint64_t n) {
        total.store(n, std::memory_order_relaxed);
    }

    void AddToDone(std::uint64_t increment) {
        done.fetch_add(increment, std::memory_order_relaxed);
    }

    std::uint64_t GetDone() const {
        return done.load(std::memory_order_relaxed);
    }
    std::uint64_t GetTotal() const {
        return total.load(std::memory_order_relaxed);
    }
};

struct TimeRange {
    double start;
    double end;

    double Length() const { return end - start; }
    double Lerp(double t) const { return start + t * (end - start); }
    double InvLerp(double time) const { return (time - start) / (end - start); }
    bool Contains(double time) const { return start <= time && time <= end; }
};
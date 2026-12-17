#pragma once

#include <atomic>
#include <cstdint>

struct ProgressTracker {
    std::atomic<std::uint64_t> done{0};
    std::atomic<std::uint64_t> total{0};
};
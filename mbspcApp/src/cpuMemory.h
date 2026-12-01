// Declare the host CPU, memory, swap, and uptime collector.
// Author: Irakli Keshelashvili <i.keshelashvili@gsi.de>

#ifndef MBSPC_CPU_MEMORY_H
#define MBSPC_CPU_MEMORY_H

#include <array>
#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <string>

namespace mbspc {

class CpuMemory {
public:
    explicit CpuMemory(std::string procRoot = "/proc");

    // Missing keys in a fresh output map indicate an unavailable reading.
    void sample(std::map<std::string, double>& values);

private:
    using CpuTicks = std::array<std::uint64_t, 8>;
    using Clock = std::chrono::steady_clock;

    void sampleCpu(std::map<std::string, double>& values);
    void sampleSwapRates(std::map<std::string, double>& values);

    std::string procRoot_;
    std::map<std::string, CpuTicks> previousCpu_;
    Clock::time_point previousSwapSample_{};
    std::optional<std::uint64_t> previousSwapIn_;
    std::optional<std::uint64_t> previousSwapOut_;
};

} // namespace mbspc

#endif

// Declare the Linux network and CPU temperature collectors.
// Author: Irakli Keshelashvili <i.keshelashvili@gsi.de>

#ifndef MBSPC_NETWORK_TEMPERATURE_H
#define MBSPC_NETWORK_TEMPERATURE_H

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>

namespace mbspc {

class Network {
public:
    explicit Network(std::string interface, const std::filesystem::path& sysClass = "/sys/class");
    void sample(std::map<std::string, double>& values);

private:
    using Counters = std::array<std::optional<std::uint64_t>, 6>;

    std::filesystem::path path_;
    std::optional<unsigned> interfaceIndex_;
    Counters previousCounters_{};
    std::chrono::steady_clock::time_point previousTime_{};
};

void sampleCpuTemperature(std::map<std::string, double>& values,
                          const std::filesystem::path& sysClass = "/sys/class");

} // namespace mbspc

#endif

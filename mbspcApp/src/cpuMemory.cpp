// Sample Debian CPU, memory, swap, and uptime metrics from procfs.
// Author: Irakli Keshelashvili <i.keshelashvili@gsi.de>

#include "cpuMemory.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <initializer_list>
#include <locale>
#include <sstream>
#include <string_view>
#include <utility>

namespace mbspc {
namespace {

using Counter = std::uint64_t;
using Values = std::map<std::string, double>;
using Fields = std::map<std::string, Counter, std::less<>>;

bool readCounter(std::istream& input, Counter& value)
{
    const int first = (input >> std::ws).peek();
    return first >= '0' && first <= '9' && static_cast<bool>(input >> value);
}

Fields readFields(const std::string& path, std::initializer_list<std::string_view> names)
{
    std::ifstream input(path);
    Fields fields;
    for (std::string line; std::getline(input, line);) {
        const auto end = line.find_first_of(" \t");
        const auto name = std::string_view(line).substr(0, end);
        if (end == std::string::npos || std::find(names.begin(), names.end(), name) == names.end()) {
            continue;
        }

        std::istringstream row(line.substr(end));
        Counter value;
        if (readCounter(row, value)) {
            fields.emplace(name, value);
        }
    }
    if (input.bad()) {
        return {};
    }
    return fields;
}

std::optional<Counter> findField(const Fields& fields, std::string_view name)
{
    const auto entry = fields.find(name);
    if (entry == fields.end()) {
        return std::nullopt;
    }
    return entry->second;
}

void sampleMemory(const std::string& path, Values& values)
{
    const auto fields = readFields(path, {"MemTotal:", "MemAvailable:", "SwapTotal:", "SwapFree:"});
    const auto memTotal = findField(fields, "MemTotal:");
    const auto memAvailable = findField(fields, "MemAvailable:");
    const auto swapTotal = findField(fields, "SwapTotal:");
    const auto swapFree = findField(fields, "SwapFree:");

    if (memAvailable) {
        values["mem:available"] = static_cast<double>(*memAvailable) / 1024.0;
        if (memTotal && *memTotal > 0 && *memAvailable <= *memTotal) {
            values["mem:available_pct"] = 100.0 * static_cast<double>(*memAvailable) / *memTotal;
        }
    }
    if (swapTotal && swapFree && *swapFree <= *swapTotal) {
        values["swap:used"] = static_cast<double>(*swapTotal - *swapFree) / 1024.0;
    }
}

void sampleUptime(const std::string& path, Values& values)
{
    std::ifstream input(path);
    input.imbue(std::locale::classic());
    double seconds;
    if (input >> seconds && std::isfinite(seconds) && seconds >= 0.0) {
        values["uptime"] = seconds;
    }
}

struct CpuUsage {
    double busy;
    double iowait;
};

std::optional<CpuUsage> cpuUsage(const std::array<Counter, 8>& current,
                                 const std::array<Counter, 8>& previous)
{
    constexpr std::size_t idle = 3;
    constexpr std::size_t iowait = 4;
    std::array<double, 8> deltas{};
    double total = 0.0;
    for (std::size_t index = 0; index < current.size(); ++index) {
        // Linux iowait can decrease independently of counter resets.
        if (current[index] < previous[index]) {
            return std::nullopt;
        }
        deltas[index] = static_cast<double>(current[index] - previous[index]);
        total += deltas[index];
    }
    if (total == 0.0) {
        return std::nullopt;
    }
    return CpuUsage{100.0 * (total - deltas[idle] - deltas[iowait]) / total,
                    100.0 * deltas[iowait] / total};
}

void publishRate(Values& values, const char* key, std::optional<Counter> current,
                 std::optional<Counter>& previous, double elapsed)
{
    if (current && previous && *current >= *previous && elapsed > 0.0) {
        values[key] = static_cast<double>(*current - *previous) / elapsed;
    }
    previous = current;
}

} // namespace

CpuMemory::CpuMemory(std::string procRoot) : procRoot_(std::move(procRoot)) {}

void CpuMemory::sample(Values& values)
{
    sampleCpu(values);
    sampleMemory(procRoot_ + "/meminfo", values);
    sampleSwapRates(values);
    sampleUptime(procRoot_ + "/uptime", values);
}

void CpuMemory::sampleCpu(Values& values)
{
    std::map<std::string, CpuTicks> current;
    std::ifstream input(procRoot_ + "/stat");
    for (std::string line; std::getline(input, line);) {
        std::istringstream row(line);
        std::string cpu;
        if (!(row >> cpu) || cpu.compare(0, 3, "cpu") != 0) {
            break;
        }

        // guest and guest_nice are already accounted for in user and nice.
        CpuTicks ticks{};
        bool valid = true;
        for (auto& tick : ticks) {
            if (!readCounter(row, tick)) {
                valid = false;
                break;
            }
        }
        if (valid) {
            current.emplace(cpu, ticks);
        }
    }
    if (input.bad()) {
        current.clear();
    }

    std::optional<double> busiest;
    for (const auto& entry : current) {
        const auto previous = previousCpu_.find(entry.first);
        if (previous == previousCpu_.end()) {
            continue;
        }
        const auto usage = cpuUsage(entry.second, previous->second);
        if (!usage) {
            continue;
        }
        if (entry.first == "cpu") {
            values["cpu:busy"] = usage->busy;
            values["cpu:iowait"] = usage->iowait;
        } else {
            busiest = std::max(busiest.value_or(0.0), usage->busy);
        }
    }
    if (busiest) {
        values["cpu:busiest"] = *busiest;
    }
    previousCpu_ = std::move(current);
}

void CpuMemory::sampleSwapRates(Values& values)
{
    const auto fields = readFields(procRoot_ + "/vmstat", {"pswpin", "pswpout"});
    const auto now = Clock::now();
    const double elapsed = std::chrono::duration<double>(now - previousSwapSample_).count();
    publishRate(values, "swap:in_rate", findField(fields, "pswpin"), previousSwapIn_, elapsed);
    publishRate(values, "swap:out_rate", findField(fields, "pswpout"), previousSwapOut_, elapsed);
    previousSwapSample_ = now;
}

} // namespace mbspc

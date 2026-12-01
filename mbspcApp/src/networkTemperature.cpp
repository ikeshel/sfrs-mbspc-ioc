// Sample network link, counters, and CPU temperature from Linux sysfs.
// Author: Irakli Keshelashvili <i.keshelashvili@gsi.de>

#include "networkTemperature.h"

#include <fstream>
#include <iterator>
#include <net/if.h>
#include <string_view>
#include <system_error>

namespace mbspc {
namespace {

namespace fs = std::filesystem;

struct Counter {
    const char* name;
    const char* rateName;
    bool publishTotal;
};

constexpr Counter counters[] = {
    {"rx_bytes", "rx_bytes_rate", false},
    {"tx_bytes", "tx_bytes_rate", false},
    {"rx_errors", "rx_errors_rate", true},
    {"tx_errors", "tx_errors_rate", true},
    {"rx_dropped", "rx_dropped_rate", true},
    {"tx_dropped", "tx_dropped_rate", true},
};

template <typename Number>
std::optional<Number> readNumber(const fs::path& path)
{
    std::ifstream input(path);
    Number value{};
    if (input >> value)
        return value;
    return std::nullopt;
}

std::string readLine(const fs::path& path)
{
    std::ifstream input(path);
    std::string value;
    std::getline(input, value);
    return value;
}

std::optional<double> readLink(const fs::path& path)
{
    const auto carrier = readNumber<unsigned>(path / "carrier");
    if (carrier && *carrier <= 1)
        return *carrier;

    // Linux may reject reads of carrier while the device is administratively down.
    std::ifstream flags(path / "flags");
    unsigned value{};
    if ((flags >> std::hex >> value) && !(value & IFF_UP))
        return 0;
    return std::nullopt;
}

template <typename Visitor>
void visitDirectory(const fs::path& path, Visitor visit)
{
    std::error_code error;
    for (fs::directory_iterator entry(path, error), end; !error && entry != end; entry.increment(error))
        visit(entry->path());
}

void includeTemperature(std::optional<long>& hottest, const std::optional<long>& temperature)
{
    if (temperature && (!hottest || *temperature > *hottest))
        hottest = temperature;
}

std::optional<long> readHwmonTemperature(const fs::path& hwmon)
{
    const auto driver = readLine(hwmon / "name");
    if (driver != "coretemp" && driver != "k10temp")
        return std::nullopt;

    constexpr std::string_view suffix = "_input";
    std::optional<long> hottest;
    std::optional<long> controlTemperature;
    visitDirectory(hwmon, [&](const fs::path& path) {
        const auto name = path.filename().string();
        if (name.compare(0, 4, "temp") != 0 || name.size() <= 4 + suffix.size() ||
            name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0)
            return;

        const auto temperature = readNumber<long>(path);
        if (driver == "coretemp") {
            includeTemperature(hottest, temperature);
            return;
        }

        const auto channel = name.substr(0, name.size() - suffix.size());
        const auto label = readLine(hwmon / (channel + "_label"));
        if (label == "Tdie" || label.compare(0, 4, "Tccd") == 0)
            includeTemperature(hottest, temperature);
        else if (label == "Tctl" || (label.empty() && channel == "temp1"))
            includeTemperature(controlTemperature, temperature);
    });

    // AMD control temperature may include an offset. Prefer physical readings if present.
    return hottest ? hottest : controlTemperature;
}

} // namespace

Network::Network(std::string interface, const fs::path& sysClass)
    : path_(sysClass / "net" / interface)
{}

void Network::sample(std::map<std::string, double>& values)
{
    const auto interfaceIndex = readNumber<unsigned>(path_ / "ifindex");
    if (!interfaceIndex) {
        interfaceIndex_.reset();
        return;
    }

    const auto now = std::chrono::steady_clock::now();
    const auto link = readLink(path_);
    Counters current;
    static_assert(current.size() == std::size(counters));
    for (std::size_t i = 0; i < current.size(); ++i)
        current[i] = readNumber<std::uint64_t>(path_ / "statistics" / counters[i].name);

    // The interface name can be reused after a device is removed or replaced.
    if (readNumber<unsigned>(path_ / "ifindex") != interfaceIndex) {
        interfaceIndex_.reset();
        return;
    }

    if (link)
        values["link"] = *link;

    const auto seconds = std::chrono::duration<double>(now - previousTime_).count();
    const bool comparable = interfaceIndex == interfaceIndex_ && seconds > 0;
    for (std::size_t i = 0; i < current.size(); ++i) {
        if (!current[i])
            continue;
        if (counters[i].publishTotal)
            values[counters[i].name] = static_cast<double>(*current[i]);
        if (comparable && previousCounters_[i] && *current[i] >= *previousCounters_[i])
            values[counters[i].rateName] = static_cast<double>(*current[i] - *previousCounters_[i]) / seconds;
    }
    interfaceIndex_ = interfaceIndex;
    previousCounters_ = current;
    previousTime_ = now;
}

void sampleCpuTemperature(std::map<std::string, double>& values, const fs::path& sysClass)
{
    std::optional<long> hottest;
    visitDirectory(sysClass / "hwmon", [&](const fs::path& path) {
        includeTemperature(hottest, readHwmonTemperature(path));
    });

    if (!hottest) {
        visitDirectory(sysClass / "thermal", [&](const fs::path& path) {
            const auto type = readLine(path / "type");
            if (type == "x86_pkg_temp" || type == "cpu-thermal" || type == "cpu_thermal")
                includeTemperature(hottest, readNumber<long>(path / "temp"));
        });
    }

    if (hottest)
        values["cpu_temp"] = *hottest / 1000.0;
}

} // namespace mbspc

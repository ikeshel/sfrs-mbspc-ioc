// Poll host metrics and publish them through EPICS device support.
// Author: Irakli Keshelashvili <i.keshelashvili@gsi.de>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <limits.h>
#include <net/if.h>
#include <unistd.h>

#include <aiRecord.h>
#include <alarm.h>
#include <asDbLib.h>
#include <biRecord.h>
#include <dbAccess.h>
#include <envDefs.h>
#include <epicsExport.h>
#include <epicsThread.h>
#include <epicsTime.h>
#include <errlog.h>
#include <initHooks.h>
#include <iocsh.h>
#include <recGbl.h>

#include "cpuMemory.h"
#include "filesystem.h"
#include "networkTemperature.h"

namespace {

using Clock = std::chrono::steady_clock;
using Values = std::map<std::string, double>;
using Sample = std::function<void(Values&)>;

struct Reading {
    double value;
    epicsTimeStamp time;
};

class PollGroup {
public:
    PollGroup(std::string name, int seconds, Sample sample)
        : name("mbspc-" + name), period(seconds), sample(std::move(sample))
    {}

    void start()
    {
        epicsThreadMustCreate(name.c_str(), epicsThreadPriorityLow,
                              epicsThreadGetStackSize(epicsThreadStackMedium),
                              [](void* group) { static_cast<PollGroup*>(group)->poll(); }, this);
    }

    std::optional<Reading> read(const std::string& key)
    {
        std::lock_guard<std::mutex> lock(mutex);
        const auto found = values.find(key);
        if (found == values.end() || Clock::now() - sampledAt > 3 * period)
            return std::nullopt;
        return Reading{found->second, timestamp};
    }

private:
    void poll()
    {
        for (;;) {
            const auto start = Clock::now();
            epicsTimeStamp time{};
            epicsTimeGetCurrent(&time);
            Values next;
            try {
                sample(next);
            } catch (const std::exception& error) {
                errlogPrintf("%s: sample failed: %s\n", name.c_str(), error.what());
                next.clear();
            }

            {
                std::lock_guard<std::mutex> lock(mutex);
                values.swap(next);
                sampledAt = start;
                timestamp = time;
            }
            const std::chrono::duration<double> elapsed = Clock::now() - start;
            const double remaining = period.count() - elapsed.count();
            if (remaining > 0)
                epicsThreadSleep(remaining);
        }
    }

    const std::string name;
    const std::chrono::seconds period;
    const Sample sample;
    std::mutex mutex;
    Values values;
    Clock::time_point sampledAt{};
    epicsTimeStamp timestamp{};
};

struct Binding {
    PollGroup& poller;
    std::string key;
};

struct Configuration {
    std::string prefix;
    int hostSeconds = 0;
    int slowSeconds = 0;
    bool started = false;
    std::map<std::string, std::unique_ptr<PollGroup>> groups;

    void add(const std::string& name, int seconds, Sample sample)
    {
        groups.emplace(name, std::make_unique<PollGroup>(name, seconds, std::move(sample)));
    }
};

// Workers and record bindings share the IOC process lifetime. A worker can
// remain in a kernel filesystem call while the IOC is exiting.
Configuration& configuration = *new Configuration;

long bindRecord(dbCommon* record, const DBLINK& input)
{
    const std::string link = input.type == INST_IO ? input.value.instio.string : "";
    const auto space = link.find(' ');
    if (space != std::string::npos && space + 1 < link.size()) {
        const auto group = configuration.groups.find(link.substr(0, space));
        if (group != configuration.groups.end()) {
            record->dpvt = new Binding{*group->second, link.substr(space + 1)};
            return 0;
        }
    }
    recGblRecordError(S_db_badField, record, "MBS PC health: invalid collector input");
    return S_db_badField;
}

template<typename Record>
long initRecord(dbCommon* record)
{
    return bindRecord(record, reinterpret_cast<Record*>(record)->inp);
}

template<typename Record>
std::optional<double> readValue(Record* record)
{
    const auto* binding = static_cast<const Binding*>(record->dpvt);
    const auto reading = binding ? binding->poller.read(binding->key) : std::nullopt;
    if (reading && std::isfinite(reading->value)) {
        record->time = reading->time;
        return reading->value;
    }

    if (record->sevr != INVALID_ALARM || record->stat != READ_ALARM)
        epicsTimeGetCurrent(&record->time);
    recGblSetSevrMsg(record, READ_ALARM, INVALID_ALARM, "Host sample missing or stale");
    return std::nullopt;
}

long readAi(aiRecord* record)
{
    if (const auto value = readValue(record)) {
        record->val = *value;
        record->udf = false;
    }
    return 2;
}

long readBi(biRecord* record)
{
    if (const auto value = readValue(record)) {
        record->rval = *value != 0;
        return 0;
    }
    return 2;
}

void startWorkers(initHookState state)
{
    if (state != initHookAfterIocRunning || configuration.started)
        return;

    configuration.started = true;
    for (const auto& entry : configuration.groups)
        entry.second->start();
}

void configError(const char* message)
{
    errlogPrintf("MBS PC health: %s\n", message);
    iocshSetError(1);
}

constexpr std::size_t maxPrefixLength = 30;

bool validPvPart(std::string_view value, std::size_t limit, bool allowColon = false)
{
    if (value.empty() || value.size() > limit)
        return false;
    for (const char ch : value) {
        if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
            (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' || (allowColon && ch == ':'))
            continue;
        return false;
    }
    return !allowColon || (value.front() != ':' && value.back() != ':');
}

std::string shortHostname()
{
    char hostname[HOST_NAME_MAX + 1]{};
    if (gethostname(hostname, sizeof(hostname)) != 0)
        return {};

    std::string name(hostname);
    name = name.substr(0, name.find('.'));
    for (char& ch : name) {
        if (ch >= 'a' && ch <= 'z')
            ch = static_cast<char>(ch - 'a' + 'A');
    }
    return name;
}

std::string hostnamePrefix()
{
    const auto name = shortHostname();
    if (!validPvPart(name, maxPrefixLength))
        return {};

    std::string prefix = "SFRS:" + name + ":MBSPC";
    if (prefix.size() > maxPrefixLength)
        return {};
    return prefix;
}

void configure(const iocshArgBuf* args)
{
    std::string prefix = args[0].sval ? args[0].sval : "";
    const int hostSeconds = args[1].ival;
    const int slowSeconds = args[2].ival;
    if (configuration.started || !configuration.prefix.empty()) {
        configError("mbspcConfigure must run once before iocInit");
        return;
    }
    if (prefix.empty()) {
        prefix = hostnamePrefix();
        if (prefix.empty()) {
            configError("cannot derive a PV prefix from the system hostname; set an explicit prefix");
            return;
        }
    }
    if (!validPvPart(prefix, maxPrefixLength, true) || hostSeconds < 1 || slowSeconds < 1) {
        configError("use a PV prefix of up to 30 characters and positive sampling intervals");
        return;
    }
    if (dbLoadRecords("db/host.db", ("P=" + prefix).c_str())) {
        configError("could not load host records");
        return;
    }

    configuration.prefix = prefix;
    configuration.hostSeconds = hostSeconds;
    configuration.slowSeconds = slowSeconds;
    configuration.add("host", hostSeconds,
                      [collector = mbspc::CpuMemory()](Values& values) mutable { collector.sample(values); });
    configuration.add("temp", slowSeconds, [](Values& values) { mbspc::sampleCpuTemperature(values); });
}

bool addDevice(const std::string& label, const std::string& group)
{
    if (configuration.started || configuration.prefix.empty()) {
        configError("add resources after mbspcConfigure and before iocInit");
        return false;
    }
    if (!validPvPart(label, 8)) {
        configError("use a label of up to 8 letters, digits, underscores, or hyphens");
        return false;
    }
    if (configuration.groups.count(group)) {
        configError("resource label already configured");
        return false;
    }
    return true;
}

void addInterface(const iocshArgBuf* args)
{
    const std::string label = args[0].sval ? args[0].sval : "";
    const std::string interface = args[1].sval ? args[1].sval : "";
    const std::string group = "net:" + label;
    if (!addDevice(label, group))
        return;
    if (interface.empty() || interface.size() >= IF_NAMESIZE || interface == "." || interface == ".." ||
        interface.find_first_of("/:\t\r\n\v\f ") != std::string::npos) {
        configError("invalid Linux network interface name");
        return;
    }
    const std::string macros = "P=" + configuration.prefix + ":NET:" + label + ",SOURCE=" + group;
    if (dbLoadRecords("db/network.db", macros.c_str())) {
        configError("could not load network records");
        return;
    }
    configuration.add(group, configuration.hostSeconds,
                      [collector = mbspc::Network(interface)](Values& values) mutable { collector.sample(values); });
}

void addFilesystem(const iocshArgBuf* args)
{
    const std::string label = args[0].sval ? args[0].sval : "";
    const std::string path = args[1].sval ? args[1].sval : "";
    const std::string group = "fs:" + label;
    const int requireMount = args[2].ival;
    const std::string_view spaceAlarms = args[3].sval ? args[3].sval : "on";
    if (!addDevice(label, group))
        return;
    if (path.empty() || path.front() != '/' || (requireMount != 0 && requireMount != 1)) {
        configError("use an absolute filesystem path and requireMount of 0 or 1");
        return;
    }
    if (spaceAlarms != "on" && spaceAlarms != "off") {
        configError("use on or off for filesystem space alarms");
        return;
    }
    const std::string macros = "P=" + configuration.prefix + ":FS:" + label + ",SOURCE=" + group +
                               ",MISSING=" + (requireMount ? "MAJOR" : "NO_ALARM") +
                               (spaceAlarms == "on" ? ",LOW_SEVERITY=MINOR,LOLO_SEVERITY=MAJOR"
                                                    : ",LOW_SEVERITY=NO_ALARM,LOLO_SEVERITY=NO_ALARM");
    if (dbLoadRecords("db/filesystem.db", macros.c_str())) {
        configError("could not load filesystem records");
        return;
    }
    configuration.add(group, configuration.slowSeconds,
                      [collector = mbspc::Filesystem(path, requireMount != 0)](Values& values) mutable {
                          collector.sample(values);
                      });
}

void prepare(const iocshArgBuf*)
{
    if (configuration.prefix.empty()) {
        configError("host configuration must call mbspcConfigure");
        return;
    }

    std::error_code error;
    const auto accessFile = std::filesystem::absolute("db/mbspc.acf", error);
    if (error || asSetFilename(accessFile.c_str())) {
        configError("could not set the read-only access security file");
        return;
    }

    // The MUSIC nodes already run HV IOCs on the other CA ports.
    const char* serverPort = std::getenv(EPICS_CAS_SERVER_PORT.name);
    if (!serverPort || !*serverPort) {
        const auto host = shortHostname();
        if (host == "X86L-260" || host == "X86L-261")
            epicsEnvSet(EPICS_CAS_SERVER_PORT.name, "5068");
    }
}

void mbspcRegistrar()
{
    static const iocshArg prefix{"PV prefix (empty uses SFRS:<HOSTNAME>:MBSPC)", iocshArgString};
    static const iocshArg hostPeriod{"host/network seconds", iocshArgInt};
    static const iocshArg slowPeriod{"temperature/filesystem seconds", iocshArgInt};
    static const iocshArg label{"PV label", iocshArgString};
    static const iocshArg interface{"Linux interface", iocshArgString};
    static const iocshArg path{"absolute filesystem path", iocshArgString};
    static const iocshArg requireMount{"must be a mount point (0 or 1)", iocshArgInt};
    static const iocshArg spaceAlarms{"space alarms (on by default)", iocshArgString};

    static const iocshArg* const configureArgs[]{&prefix, &hostPeriod, &slowPeriod};
    static const iocshArg* const interfaceArgs[]{&label, &interface};
    static const iocshArg* const filesystemArgs[]{&label, &path, &requireMount, &spaceAlarms};
    static const iocshFuncDef configureDef{"mbspcConfigure", 3, configureArgs,
                                          "Load host health PVs and set polling intervals."};
    static const iocshFuncDef interfaceDef{"mbspcAddInterface", 2, interfaceArgs,
                                          "Monitor one network interface."};
    static const iocshFuncDef filesystemDef{"mbspcAddFilesystem", 4, filesystemArgs,
                                           "Monitor the filesystem at a path."};
    static const iocshFuncDef prepareDef{"mbspcPrepare", 0, nullptr,
                                        "Validate host configuration and set access security and CA defaults."};

    iocshRegister(&configureDef, configure);
    iocshRegister(&interfaceDef, addInterface);
    iocshRegister(&filesystemDef, addFilesystem);
    iocshRegister(&prepareDef, prepare);
    initHookRegister(startWorkers);
}

} // namespace

aidset devMbspcAi{{6, nullptr, nullptr, initRecord<aiRecord>, nullptr}, readAi, nullptr};
bidset devMbspcBi{{5, nullptr, nullptr, initRecord<biRecord>, nullptr}, readBi};
epicsExportAddress(dset, devMbspcAi);
epicsExportAddress(dset, devMbspcBi);
epicsExportRegistrar(mbspcRegistrar);

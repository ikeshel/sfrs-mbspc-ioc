# sfrs-mbspc-ioc

Read-only EPICS Channel Access IOC for the Debian 13 computers that run Super-FRS detector readout. Run one IOC on each PC so the measurements reflect that host's kernel and mount table.

Author: Irakli Keshelashvili <i.keshelashvili@gsi.de>

## Build and run

Build with EPICS Base 7, GNU Make, Perl, and a C++17 compiler. The IOC was built with EPICS Base 7.0.10 on Debian 13. If your shell already exports `EPICS_BASE`, build directly.

```sh
make -j"$(nproc)"
bin/linux-x86_64/mbspc iocBoot/st.cmd
```

To select a Base installation for one build, use `EPICS_BASE=/path/to/epics-base make`. With no environment setting, Make uses `EPICS_BASE` from `configure/RELEASE.local` if present, or defaults to `/usr/local/epics/base`.

Run the IOC from the application directory. The example configuration uses the uppercase short system hostname to form `SFRS:<HOSTNAME>:MBSPC:` and monitors `/` and `/var/log`. For example, `x86l-259` publishes `SFRS:X86L-259:MBSPC:UPTIME`. For a readout PC, copy [the example host configuration](iocBoot/host.example.cmd) and configure these settings:

- Leave the first argument of `mbspcConfigure` empty to use the hostname. To override it, supply a unique prefix of up to 30 letters, digits, colons, underscores, or hyphens, with no trailing colon. The example config reads this override from `MBSPC_PREFIX`.
- The DAQ interface name from `ip -br link`. Add one `mbspcAddInterface` line per interface to monitor.
- The paths used for system, log, and local or separately mounted data storage. Add one `mbspcAddFilesystem` line per path. Use `1` for a path that must be mounted, such as a separate data volume, and `0` for an ordinary directory such as `/var/log`. Labels in PV names use up to eight letters, digits, underscores, or hyphens.

```iocsh
on error break
mbspcConfigure("", 15, 60)
mbspcAddInterface("DAQ", "enp2s0")
mbspcAddFilesystem("ROOT", "/", 0)
mbspcAddFilesystem("LOG", "/var/log", 0)
mbspcAddFilesystem("DATA", "/mnt/daq", 1)
```

Set `MBSPC_CONFIG` to the absolute path of this file before starting the IOC. In the example, CPU, memory, swap, uptime, and network metrics update every 15 seconds. Temperature and filesystem metrics update every 60 seconds. CPU utilization and counter rates need two samples to become valid.

## Host names and chamber aliases

Archive the hostname-based PVs to keep CPU, network, uptime, and filesystem history tied to the same PC when chamber assignments change. Use chamber aliases on operator displays so staff can find the readout PC from the detector name. The confirmed assignments and proposed alias prefixes are:

| Canonical PV prefix | Chamber and detector | Proposed alias prefix |
|---|---|---|
| `SFRS:X86L-260:MBSPC:` | FMF1 MUSIC1 | `SFRS:FMF1:MUSIC1:MBSPC:` |
| `SFRS:X86L-261:MBSPC:` | FHF1 MUSIC1 | `SFRS:FHF1:MUSIC1:MBSPC:` |

A chamber alias will use the same metric suffix as the hostname-based PV. When a PC is replaced or reassigned, update the alias mapping on the IOC currently responsible for the chamber.

## Process variables

Each name starts with the configured host prefix.

| Suffix | Reading |
|---|---|
| `CPU:BUSY`, `CPU:BUSIEST`, `CPU:IOWAIT` | Total CPU utilization, busiest logical CPU, and aggregate I/O wait, in percent. Utilization excludes idle and I/O wait. |
| `CPU:TEMP` | Highest available CPU temperature, in °C, from supported Intel or AMD hardware monitors or a CPU thermal zone. |
| `MEM:AVAILABLE`, `MEM:AVAILABLE_PCT` | Memory available to new workloads, in MiB and percent. |
| `SWAP:USED`, `SWAP:IN_RATE`, `SWAP:OUT_RATE` | Swap in use in MiB, and swap activity in pages per second. |
| `UPTIME` | Seconds since host boot. |
| `NET:<label>:LINK`, `NET:<label>:{RX,TX}_BYTES_RATE` | Link state and throughput in bytes per second. |
| `NET:<label>:{RX,TX}_{ERRORS,DROPPED}` and the same names with `_RATE` | Linux interface error and drop totals and rates per second. |
| `FS:<label>:FREE`, `FS:<label>:FREE_PCT` | User-available filesystem capacity in GiB and as a percentage of total capacity. |
| `FS:<label>:MOUNTED`, `FS:<label>:READONLY` | Whether the configured path is a mount point and whether its backing filesystem is read-only. |

A down link or missing required mount has a MAJOR alarm. Free space at or below 15% has a MINOR alarm and at or below 5% a MAJOR alarm, with one percentage point of hysteresis. Set the optional fourth argument of `mbspcAddFilesystem` to `"off"` to disable space alarms on an intentionally immutable boot filesystem.

Missing readings and samples older than three polling intervals carry `READ/INVALID`. Use alarm severity when consuming a value. An unmounted required filesystem reports invalid capacity until it is mounted. A filesystem that is slow to respond has its own sampling thread, so other metrics continue to update.

## Start at boot and archive

The [systemd unit](deploy/sfrs-mbspc-ioc.service) expects the built IOC under `/opt/sfrs-mbspc-ioc` and the per-host configuration at `/etc/sfrs-mbspc-ioc/host.cmd`. Include the binary, `db`, `dbd`, `iocBoot/st.cmd`, and the EPICS Base libraries at the build-time Base path in the boot image or persistent overlay. The unit runs as an unprivileged user. Ensure that account can traverse the configured filesystem paths.

```sh
sudo adduser --system --group --no-create-home mbspc
sudo install -d /etc/sfrs-mbspc-ioc
sudo install -m 0644 host.cmd /etc/sfrs-mbspc-ioc/host.cmd
sudo install -m 0644 deploy/sfrs-mbspc-ioc.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now sfrs-mbspc-ioc.service
```

Run `dbl` from the interactive IOC shell to list the exact PVs for that host. Add those PVs to the site's EPICS Archiver Appliance. Start with the collector intervals for numeric trends and archive link, mount, read-only state, and alarm changes on change. Verify the archiver can reach each host's `UPTIME` and that the time series appears. The IOC publishes the PVs and their alarm severity. The Archiver Appliance stores the history.

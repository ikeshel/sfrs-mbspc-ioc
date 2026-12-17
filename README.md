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

Archive the hostname-based PVs to keep CPU, network, uptime, and filesystem history tied to the same PC when chamber assignments change. Use chamber aliases on operator displays so staff can find the readout PC from the detector name. These are the confirmed MUSIC assignments and their proposed alias prefixes.

| Canonical PV prefix | Chamber and detector | Proposed alias prefix |
|---|---|---|
| `SFRS:X86L-260:MBSPC:` | FMF1 MUSIC1 | `SFRS:FMF1:MUSIC1:MBSPC:` |
| `SFRS:X86L-261:MBSPC:` | FHF1 MUSIC1 | `SFRS:FHF1:MUSIC1:MBSPC:` |

A chamber alias will use the same metric suffix as the hostname-based PV. When a PC is replaced or reassigned, update the alias mapping on the IOC currently responsible for the chamber.

### SCIFI readout hosts

The December 7, 2026 Detector Node MBS PC assignment workbook gives these SCIFI assignments. On each host, MBSPC uses Channel Access port `5064` by default and forms the `SFRS:<HOSTNAME>:MBSPC:` prefix with the hostname in uppercase.

| Chamber | Detector | MBS PC |
|---|---|---|
| FPF2 | SCIFI1 | `x86l-232` |
| FPF2 | SCIFI2 | `x86l-233` |
| FPF3 | SCIFI1 | `x86l-234` |
| FPF4 | SCIFI1 | `x86l-235` |
| FPF4 | SCIFI2 | `x86l-237` |
| FMF1 | SCIFI1 | `x86l-245` |
| FMF1 | SCIFI2 | `x86l-246` |
| FMF2 | SCIFI1 | `x86l-247` |
| FMF2 | SCIFI2 | `x86l-248` |
| FMF3 | SCIFI1 | `x86l-249` |
| FMF3 | SCIFI2 | `x86l-250` |
| FHF1 | SCIFI1 | `x86l-251` |
| FHF1 | SCIFI2 | `x86l-252` |
| FHF1 | SCIFI3 | `x86l-253` |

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

## Channel Access

Every MBSPC IOC defaults to Channel Access port `5064`. On the MUSIC PCs `x86l-260` and `x86l-261`, the server ports are:

| IOC | Server port |
|---|---|
| MBSPC | `5064` |
| MUSIC PHV | `5066` |
| MUSIC NHV | `5068` |

On each MUSIC PC, stop the old MBSPC instance before moving NHV to `5068`. Set `EPICS_CAS_SERVER_PORT=5068` in the NHV launch environment or set it in the NHV startup script before `iocInit`. Start MBSPC on `5064` once NHV has released it. Use `5068` where site policy permits it. IANA lists `5068/tcp` for Bitforest Data Service and `5068/udp` as reserved. [IANA port registry](https://www.iana.org/assignments/service-names-port-numbers?search=5068)

The PLSCI detector IOC also defaults to `5064`. If it shares a host with MBSPC, give the detector IOC a separate port or bind the two IOCs to distinct interface addresses. If two IOCs share the same configured port and address, EPICS can assign one a dynamic TCP port while both share the UDP discovery port. This makes unicast searches unreliable. [EPICS Channel Access troubleshooting](https://docs.epics-controls.org/en/latest/ca-ref/troubleshooting.html#unicast-addresses-in-the-epics-ca-addr-list-does-not-reliably-contact-servers-sharing-the-same-udp-port-on-the-same-host)

After updating the checkout, exit the current MBSPC IOC and rebuild it. Check that `5064` is free for both TCP and UDP on the intended interface before restarting.

```sh
make
ss -ltnu 'sport = :5064'
bin/linux-x86_64/mbspc iocBoot/st.cmd
```

A nonempty `EPICS_CAS_SERVER_PORT` in the launch environment or the per-host `host.cmd` takes precedence. For a persistent override, add an `epicsEnvSet` for that variable to `host.cmd` with the chosen port. The IOC loads it before `iocInit`, including when systemd starts the IOC. In the IOC shell, `epicsEnvShow("RSRV_SERVER_PORT")` reports the TCP port that was actually bound.

Add each MBSPC host's `:5064` endpoint to the operator clients' and archiver's Channel Access discovery lists, using names or IP addresses that resolve from those machines. On MUSIC PCs, include `:5066` for PHV and `:5068` for NHV. Use each other detector IOC's configured discovery address.

Channel Access uses UDP for discovery and TCP for data. From a client, verify the MBSPC connection to `5064` with `cainfo`. [EPICS Channel Access configuration](https://docs.epics-controls.org/en/latest/ca-ref/configuration.html)

```sh
env EPICS_CA_AUTO_ADDR_LIST=NO EPICS_CA_ADDR_LIST=x86l-260:5064 \
  cainfo -w 3 SFRS:X86L-260:MBSPC:UPTIME
```

## Start at boot and archive

### User service with GNU Screen on the MBS PCs

For the shared `ikeshel` deployment, use the built checkout configured in
`~/sfrs-mncl/config/screen_iocs.yaml`. The supervisor installer in
`~/sfrs-mncl` must support `--project-ioc`. Run from the MBSPC project root
on each PC. The installer checks lingering and enables only `ioc_mbs` on port
5064. It leaves an already supervised MBSPC process running.

```bash
./scripts/install_service.sh --dry-run
./scripts/install_service.sh
systemctl --user status sfrs-ioc@ioc_mbs.service
```

The dry run checks eligibility and conflicts without changing services. For
unattended startup, check `loginctl show-user ikeshel -p Linger` for
`Linger=yes` and make sure the shared home is available at boot. Attach with
`screen -r ioc_mbs` and detach with **Ctrl+A**, then **D**. Use
`systemctl --user stop sfrs-ioc@ioc_mbs.service` for an intentional stop.
Do not install the system service below alongside the user service.

### Alternative system service under /opt

The [systemd unit](deploy/sfrs-mbspc-ioc.service) expects the built IOC under `/opt/sfrs-mbspc-ioc` and the per-host configuration at `/etc/sfrs-mbspc-ioc/host.cmd`. Include the binary, `db`, `dbd`, `iocBoot/st.cmd`, and the EPICS Base libraries at the build-time Base path in the boot image or persistent overlay. The unit runs as an unprivileged user. Ensure that account can traverse the configured filesystem paths.

```sh
sudo adduser --system --group --no-create-home mbspc
sudo install -d /etc/sfrs-mbspc-ioc
sudo install -m 0644 host.cmd /etc/sfrs-mbspc-ioc/host.cmd
sudo install -m 0644 deploy/sfrs-mbspc-ioc.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now sfrs-mbspc-ioc.service
```

Use the [MBSPC registration list](deploy/mbspc_pv_list.txt) as the `--pv_file` input to the site's `register_pvs.py`. It contains the default host, `ROOT`, and `LOG` PVs for active MBS PCs in hostname order. Run `dbl` from the interactive IOC shell to confirm names and identify any additional PVs on hosts with custom network or filesystem labels.

Start with the collector intervals for numeric trends and archive link, mount, read-only state, and alarm changes on change. Verify the archiver can reach each host's `UPTIME` and that the time series appears. The IOC publishes the PVs and their alarm severity. The Archiver Appliance stores the history.

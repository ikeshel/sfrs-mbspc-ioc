# Example host configuration for polling, interfaces, and filesystems.
# Author: Irakli Keshelashvili <i.keshelashvili@gsi.de>

on error break

# MUSIC hosts x86l-260 and x86l-261 use Channel Access port 5068 by default.
# Set EPICS_CAS_SERVER_PORT here to select an explicit port.
# epicsEnvSet("EPICS_CAS_SERVER_PORT", "5068")

# PV prefix (empty uses SFRS:<HOSTNAME>:MBSPC), host/network interval,
# and temperature/filesystem interval in seconds.
mbspcConfigure("$(MBSPC_PREFIX=)", 15, 60)

# Labels appear in PV names. Configure the interface that carries DAQ traffic.
# mbspcAddInterface("DAQ", "enp2s0")

# Label, absolute path, and whether that path must be a mount point (0 or 1).
# For an immutable boot filesystem, use "off" as the fourth argument to disable space alarms.
mbspcAddFilesystem("ROOT", "/", 0)
mbspcAddFilesystem("LOG", "/var/log", 0)
# mbspcAddFilesystem("DATA", "/mnt/daq", 1)

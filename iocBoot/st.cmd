# Loads the host configuration and starts the EPICS IOC.
# Author: Irakli Keshelashvili <i.keshelashvili@gsi.de>

on error break

dbLoadDatabase("dbd/mbspc.dbd")
mbspc_registerRecordDeviceDriver(pdbbase)

< "$(MBSPC_CONFIG=iocBoot/host.example.cmd)"
mbspcPrepare
iocInit

on error break

dbLoadDatabase("dbd/mbspc.dbd")
mbspc_registerRecordDeviceDriver(pdbbase)

< "$(MBSPC_CONFIG=iocBoot/host.example.cmd)"
mbspcPrepare
iocInit

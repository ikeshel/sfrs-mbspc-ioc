# Build the MBS PC monitoring IOC and its database definitions.
# Author: Irakli Keshelashvili <i.keshelashvili@gsi.de>

TOP = ../..
include $(TOP)/configure/CONFIG

USR_CXXFLAGS += -std=c++17
USR_CPPFLAGS += -DUSE_TYPED_RSET -DUSE_TYPED_DSET
PROD_IOC = mbspc
DBD += mbspc.dbd
mbspc_DBD += base.dbd mbspcSupport.dbd
mbspc_SRCS += mbspc_registerRecordDeviceDriver.cpp
mbspc_SRCS += mbspcMain.cpp devMbspc.cpp cpuMemory.cpp networkTemperature.cpp filesystem.cpp
mbspc_LIBS += $(EPICS_BASE_IOC_LIBS)

include $(CONFIG)/RULES

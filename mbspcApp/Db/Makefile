# Builds and installs the EPICS record databases and access rules.
# Author: Irakli Keshelashvili <i.keshelashvili@gsi.de>

TOP = ../..
include $(TOP)/configure/CONFIG

DB += host.db network.db filesystem.db
DB_INSTALLS += ../mbspc.acf
USR_DBFLAGS += -I..

include $(CONFIG)/RULES

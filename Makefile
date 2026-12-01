# Build the IOC application and its EPICS configuration.
# Author: Irakli Keshelashvili <i.keshelashvili@gsi.de>

TOP = .
include $(TOP)/configure/CONFIG

DIRS += configure mbspcApp
mbspcApp_DEPEND_DIRS = configure

include $(CONFIG)/RULES_TOP

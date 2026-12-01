TOP = .
include $(TOP)/configure/CONFIG

DIRS += configure mbspcApp
mbspcApp_DEPEND_DIRS = configure

include $(CONFIG)/RULES_TOP

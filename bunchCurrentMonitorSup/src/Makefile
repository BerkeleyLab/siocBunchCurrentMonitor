TOP=../..

include $(TOP)/configure/CONFIG
#----------------------------------------
#  ADD MACRO DEFINITIONS AFTER THIS LINE
#=============================

#==================================================
# build a support library

LIBRARY_IOC += bunchCurrentMonitorSup

# xxxRecord.h will be created from xxxRecord.dbd
#DBDINC += xxxRecord
# install bunchCurrentMonitorSup.dbd into <top>/dbd
DBD += bunchCurrentMonitorSup.dbd

# specify all source files to be compiled and added to the library
bunchCurrentMonitorSup_SRCS += bunchCurrentMonitorSup.c

bunchCurrentMonitorSup_LIBS += $(EPICS_BASE_IOC_LIBS)

#===========================

include $(TOP)/configure/RULES
#----------------------------------------
#  ADD RULES AFTER THIS LINE


TOP=../..

include $(TOP)/configure/CONFIG
#----------------------------------------
#  ADD MACRO DEFINITIONS AFTER THIS LINE
#=============================

#=============================
# Build the IOC application

PROD_IOC = bunchCurrentMonitor
# bunchCurrentMonitor.dbd will be created and installed
DBD += bunchCurrentMonitor.dbd

# bunchCurrentMonitor.dbd will be made up from these files:
bunchCurrentMonitor_DBD += base.dbd

# Include dbd files from all support applications:
bunchCurrentMonitor_DBD += bunchCurrentMonitorSup.dbd
bunchCurrentMonitor_DBD += drvAsynIPPort.dbd
bunchCurrentMonitor_DBD += asyn.dbd
bunchCurrentMonitor_DBD += asSupport.dbd
bunchCurrentMonitor_DBD += devIocStats.dbd
bunchCurrentMonitor_DBD += bcmCamCurrent.dbd
bunchCurrentMonitor_DBD += aSubOverChargeDetect.dbd
bunchCurrentMonitor_DBD += caPutLog.dbd

# Add all the support libraries needed by this IOC
bunchCurrentMonitor_LIBS += bunchCurrentMonitorSup
bunchCurrentMonitor_LIBS += asyn
bunchCurrentMonitor_LIBS += autosave
bunchCurrentMonitor_LIBS += caPutLog

ifneq ($(RECCASTER),)
    bunchCurrentMonitor_DBD += reccaster.dbd
    bunchCurrentMonitor_LIBS += reccaster
endif

# bunchCurrentMonitor_registerRecordDeviceDriver.cpp derives from bunchCurrentMonitor.dbd
bunchCurrentMonitor_SRCS += bunchCurrentMonitor_registerRecordDeviceDriver.cpp
bunchCurrentMonitor_SRCS += bcmCamCurrent.c
bunchCurrentMonitor_SRCS += aSubOverChargeDetect.c
# Build the main IOC entry point on workstation OSs.
bunchCurrentMonitor_SRCS_DEFAULT += bunchCurrentMonitorMain.cpp
bunchCurrentMonitor_SRCS_vxWorks += -nil-

# Add support from base/src/vxWorks if needed
#bunchCurrentMonitor_OBJS_vxWorks += $(EPICS_BASE_BIN)/vxComLibrary

ifdef EPICS_QSRV_MAJOR_VERSION
    bunchCurrentMonitor_LIBS += qsrv
bunchCurrentMonitor_LIBS += calc
bunchCurrentMonitor_LIBS += seq
bunchCurrentMonitor_LIBS += devIocStats
bunchCurrentMonitor_LIBS += sscan
bunchCurrentMonitor_LIBS += pv
    bunchCurrentMonitor_LIBS += $(EPICS_BASE_PVA_CORE_LIBS)
    bunchCurrentMonitor_DBD += PVAServerRegister.dbd
    bunchCurrentMonitor_DBD += qsrv.dbd
bunchCurrentMonitor_DBD += calc.dbd
endif

# Finally link to the EPICS Base libraries
bunchCurrentMonitor_LIBS += $(EPICS_BASE_IOC_LIBS)

#===========================

include $(TOP)/configure/RULES
#----------------------------------------
#  ADD RULES AFTER THIS LINE


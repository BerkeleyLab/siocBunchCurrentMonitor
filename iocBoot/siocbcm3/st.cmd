#!../../bin/RL8-x86_64/bunchCurrentMonitor
##!../../bin/linux-x86_64/bunchCurrentMonitor

###############################################################################
# Set up environment
epicsEnvSet "P"                     "$(BCM_P=SR:)"
epicsEnvSet "R"                     "$(BCM_R=BCM2:)"
epicsEnvSet "ADDRESS"               "$(BCM_ADDRESS=131.243.93.167)"
epicsEnvSet "FIRST_BUNCH_NUMBER"    "$(BCM_FIRST_BUNCH_NUMBER=1)"
epicsEnvSet "BUNCHES_PER_TURN"      "$(BCM_BUNCHES_PER_TURN=328)"
epicsEnvSet "EVR_CLOCKS_PER_TURN"   "$(BCM_EVR_CLOCKS_PER_TURN=82)"
epicsEnvSet "SAMPLES_PER_TURN"      "$(BCM_SAMPLES_PER_TURN=26240)"
epicsEnvSet "INTERLEAVE_STRIDE"     "$(BCM_INTERLEAVE_STRIDE=11)"
epicsEnvSet "EVENT_TRIGGER"         "$(BCM_EVENT_TRIGGER=70)"
epicsEnvSet "EVENT_INJECTION"       "$(BCM_EVENT_INJECTION=68)"
epicsEnvSet "NOMINAL_EVR_TICK_RATE" "$(BCM_NOMINAL_EVR_TICK_RATE=124.91e6)"
< envPaths
epicsEnvSet "EPICS_CA_MAX_ARRAY_BYTES" "270000"
epicsEnvSet "IOCSH_PS1" "$(IOC)> "
epicsEnvSet "AUTOSAVE_PATH" "$(BCM_AUTOSAVE_PATH=/vxboot/ioc_data/$(IOC)/autosave)"

epicsEnvSet("DB_TOP", "$(TOP)/db")
epicsEnvSet("IOCSH_TOP","$(EPICS_BASE)/../modules/soft/iocsh")
epicsEnvSet("ENGINEER", "wenorum")
epicsEnvSet("LOCATION", "SoftIOC")
epicsEnvSet("WIKI", "")
epicsEnvSet("IOCNAME", "$(BCM_IOCNAME=bcm3)")

###############################################################################
# Register all support components
cd "$(TOP)"
dbLoadDatabase "dbd/bunchCurrentMonitor.dbd"
bunchCurrentMonitor_registerRecordDeviceDriver pdbbase
#pid_check("/vxboot/run/$(IOC).pid")

###############################################################################
# Set up ASYN ports
# Port name, IP address, priority,
# firstBunch, bunchesPerTurn, samplesPerTurn,
# evrTicksPerTurn, interleaveStride, triggerEventCode,
# injectionEventCode, evrTicksPerSecond
bunchCurrentMonitorConfigure("BCM", "$(ADDRESS)", 0, "$(FIRST_BUNCH_NUMBER)", "$(BUNCHES_PER_TURN)", "$(SAMPLES_PER_TURN)",  "$(EVR_CLOCKS_PER_TURN)", "$(INTERLEAVE_STRIDE)", "$(EVENT_TRIGGER)", "$(EVENT_INJECTION)", "$(NOMINAL_EVR_TICK_RATE)")
asynSetTraceIOMask("BCM_CMD",-1,0x4)
asynSetTraceMask("BCM_CMD",-1,0x1)

###############################################################################
# Load record instances
dbLoadRecords("db/bunchCurrentMonitorSup.db","P=$(P),R=$(R),BUNCHES_PER_TURN=$(BUNCHES_PER_TURN),SAMPLES_PER_TURN=$(SAMPLES_PER_TURN),PORT=BCM")
dbLoadRecords("db/bcmCamCurrent.db","P=$(P),R=$(R)")
dbLoadRecords("db/bcm.db","P=$(P),R=$(R)")
#dbLoadRecords("db/highest_current_bunch.db","P=$(P),R=$(R)")
#dbLoadRecords("db/bcmWatchDog.db","P=$(P),R=$(R)")
###############################################################################
# Load support records
iocshLoad("$(IOCSH_TOP)/als_default.iocsh")
dbLoadRecords("db/asynRecord.db","P=$(IOC),R=:asyn,PORT=BCM,ADDR=0,OMAX=0,IMAX=0")

#############################################################################
# Autosave/restore
#var save_restoreDebug 6
set_savefile_path("$(AUTOSAVE_PATH)")
set_requestfile_path("$(AUTOSAVE_PATH)")
set_pass0_restoreFile("autosave.sav")
set_pass1_restoreFile("autosave.sav")
save_restoreSet_status_prefix("$(IOC):")
dbLoadRecords("db/save_restoreStatus.db", "P=$(IOC):")

###############################################################################
# Start IOC
cd "${TOP}/iocBoot/${IOC}"
iocInit

###############################################################################
# Configure some modules after iocInit
iocshLoad("$(IOCSH_TOP)/als_after_iocInit.iocsh")

###############################################################################
# Update IOC data
dbl > /vxboot/PVnames/${IOCNAME}
epicsEnvShow > /vxboot/PVenv/${IOCNAME}.softioc

###############################################################################
# Autosave/restore
makeAutosaveFileFromDbInfo("$(AUTOSAVE_PATH)/autosave.req", "autosaveFields_pass0")
create_monitor_set("autosave.req", 300, "")
#epicsThreadSleep 20
#dbpf "$(P)$(R)OverChargeWatchDogActive" 0
###############################################################################
# Update IOC data
dbl >"/vxboot/PVnames/$(IOC)"
epicsEnvShow >"/vxboot/PVenv/$(IOC).softioc"

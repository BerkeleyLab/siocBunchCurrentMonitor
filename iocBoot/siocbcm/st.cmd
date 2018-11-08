#!../../bin/linux-x86_64/bunchCurrentMonitor

###############################################################################
# Set up environment
# BCM_CONFIG
epicsEnvSet "P" "$(P=SR1:)"
epicsEnvSet "R" "$(R=BCM:)"
epicsEnvSet "BCM_ADDRESS" "$(BCM_ADDRESS=131.243.196.168)"
epicsEnvSet "BCM_BUNCHES_PER_TURN" "$(BCM_BUNCHES_PER_TURN=328)"
epicsEnvSet "BCM_SAMPLES_PER_TURN" "$(BCM_SAMPLES_PER_TURN=26240)"
< envPaths
epicsEnvSet "EPICS_CA_MAX_ARRAY_BYTES" "140000"
epicsEnvSet "IOCSH_PS1" "$(IOC)> "
epicsEnvSet "AUTOSAVE_PATH" "$(BCM_AUTOSAVE_PATH=/home/crconfs1/prod/ioc_data/siocbcm/autosave)"

###############################################################################
# Register all support components
cd "$(TOP)"
dbLoadDatabase "dbd/bunchCurrentMonitor.dbd"
bunchCurrentMonitor_registerRecordDeviceDriver pdbbase
#pid_check("/vxboot/run/$(IOC).pid")

###############################################################################
# Set up ASYN ports
# Port name, IP address, priority, bunchesPerTurn, samplesPerTurn, options
bunchCurrentMonitorConfigure("BCM", "$(BCM_ADDRESS)", 0, $(BCM_BUNCHES_PER_TURN), $(BCM_SAMPLES_PER_TURN), 1)
asynSetTraceIOMask("BCM_CMD",-1,0x4)
asynSetTraceMask("BCM_CMD",-1,0x1)

###############################################################################
# Load record instances
dbLoadRecords("db/bunchCurrentMonitorSup.db","P=$(P),R=$(R),BCM_BUNCHES_PER_TURN=$(BCM_BUNCHES_PER_TURN),BCM_SAMPLES_PER_TURN=$(BCM_SAMPLES_PER_TURN),PORT=BCM")
#dbLoadRecords("db/bcmCamCurrent.db","P=$(P),R=$(R),CAM=Cam")
#dbLoadRecords("db/iocExit.db","IOC=$(IOC)")
dbLoadRecords("db/asynRecord.db","P=$(IOC),R=:asyn,PORT=BCM,ADDR=0,OMAX=0,IMAX=0")

#############################################################################
# Autosave/restore
#var save_restoreDebug 6
set_savefile_path("$(AUTOSAVE_PATH)")
set_requestfile_path("$(AUTOSAVE_PATH)")
set_pass0_restoreFile("autosave.sav")
save_restoreSet_status_prefix("$(IOC):")
dbLoadRecords("db/save_restoreStatus.db", "P=$(IOC):")

###############################################################################
# Start IOC
cd "${TOP}/iocBoot/${IOC}"
iocInit

###############################################################################
# Autosave/restore
makeAutosaveFileFromDbInfo("$(AUTOSAVE_PATH)/autosave.req", "autosaveFields_pass0")
create_monitor_set("autosave.req", 300, "")

###############################################################################
# Update IOC data
dbl >"/vxboot/PVnames/$(IOC)"
epicsEnvShow >"/vxboot/PVenv/$(IOC).softioc"

epicsThreadSleep(12)

dbpr $(P)$(R)Cmd0RetryCount
dbpr $(P)$(R)Cmd1RetryCount
dbpr $(P)$(R)Cmd2RetryCount
dbpr $(P)$(R)Cmd3RetryCount
dbpr $(P)$(R)Cmd4RetryCount
dbpr $(P)$(R)CmdFailedCount

/*
 * Bunch current monitor device support
 */
#include <limits.h>
#include <string.h>
#include <epicsStdio.h>
#include <epicsString.h>
#include <epicsEvent.h>
#include <epicsThread.h>
#include <epicsTime.h>
#include <epicsMutex.h>
#include <epicsExport.h>
#include <epicsMath.h>
#include <cantProceed.h>
#include <errlog.h>
#include <iocsh.h>
#include <drvAsynIPPort.h>
#include <asynCommonSyncIO.h>
#include <asynStandardInterfaces.h>
#include "hsdProtocol.h"
#include "bcmProtocol.h"

#define ACQ_CHANNEL_COUNT 2

#define AFE_COUPLING_DC         0
#define AFE_COUPLING_AC         1
#define AFE_COUPLING_CALIBRATE  2
#define AFE_COUPLING_TRAINING   3

/*
 * Local ASYN subaddress
 * Augments values in bcmProtocol.h and hsdProtocol.h
 */
#define A_HI_IOC                0xF000
# define A_IOC_LO_STATISTICS                0x000
# define A_IOC_LO_INTERNAL_VALUE            0x100
#  define A_INTERNAL_VALUE_IDX_TRIGGER_LEVEL    0x00
#  define A_INTERNAL_VALUE_IDX_TRIGGER_DELAY    0x01
#  define A_INTERNAL_VALUE_IDX_RELATIVE_SQUELCH 0x02
#  define A_INTERNAL_VALUE_IDX_SET_BEAM_CURRENT 0x03
#  define A_INTERNAL_VALUE_IDX_NO_INTERLEAVE    0x04
#  define A_INTERNAL_VALUE_IDX_NEGATE_DATA      0x05
#  define A_INTERNAL_VALUE_IDX_NEGATE_TRIGGER   0x06
#  define A_INTERNAL_VALUE_IDX_FILTER_DELAY     0x07
#  define A_INTERNAL_VALUE_IDX_MAXIMUM_ADC      0x09
#  define A_INTERNAL_VALUE_IDX_MAXIMUM_V        0x0A
#  define A_INTERNAL_VALUE_IDX_MAXIMUM_CHARGE   0x0B
#  define A_INTERNAL_VALUE_IDX_IGNORE_CALIB     0x0C
#  define A_INTERNAL_VALUE_IDX_ABSOLUTE_SQUELCH 0x0D
# define A_IOC_LO_POLL_WAVEFORMS            0x200
#  define A_WAVEFORMS_IDX_DATA_RAW              0x00
#  define A_WAVEFORMS_IDX_TRIG_RAW              0x01
#  define A_WAVEFORMS_IDX_DATA_FILTERED         0x02
#  define A_WAVEFORMS_IDX_TRIG_FILTERED         0x03
#  define A_WAVEFORMS_IDX_PEAK_LOCATION         0x04
#  define A_WAVEFORMS_IDX_BUNCH_Q               0x05
#  define A_WAVEFORMS_IDX_BUNCH_Q_DELTA         0x06
#  define A_WAVEFORMS_IDX_BUNCH_Q_INJ           0x07
# define A_IOC_LO_ACQ_STATUS_CLIPPING       0x300
# define A_IOC_LO_ACQ_STATUS_OVER_VOLTAGE   0x400
# define A_IOC_LO_ACQ_STATUS_PLL_LOCKED     0x500
# define A_IOC_LO_TRIGGER_STATUS            0x600
# define A_IOC_LO_FILTER_COEFFICIENTS       0x700

/*
 * Number of times to retry a command
 */
#define COMMAND_RETRY_LIMIT 4

/*
 * POSIX time to EPICS time
 */
#define POSIX_SECONDS_AT_EPICS_EPOCH 631152000

/*
 * Trigger processing -- perhaps this should be a record?
 */
#define TRIGGER_HYSTERESIS  256

/*
 * Constrain index to value range
 */
#define WRAP_SAMPLE_INDEX(ix) (((ix)+pdpvt->samplesPerPass)%pdpvt->samplesPerPass)

/*
 * Bits in acqStatus
 */
#define ACQ_STATUS_CLIPPING(a)          (0x1 << (2*(a)))
#define ACQ_STATUS_OVER_VOLTAGE(a)      (0x2 << (2*(a)))
#define ACQ_STATUS_TILE_PLL_LOCKED(t)   (0x1 << (16+(t)))

/*
 * Links to lower port
 */
typedef struct portLink {
    char             *portName;
    char             *hostInfo;
    asynUser         *pasynUserCommon;
    asynUser         *pasynUserOctet;
    asynInterface    *poctet;
    int               isCommunicating;
} portLink;

#define SAMPLES_PER_BUCKET (pdpvt->samplesPerPass / pdpvt->bunchesPerTurn)

/*
 * Driver private storage
 */
typedef struct drvPvt {
    /*
     * Link to lower-level port driver
     */
    portLink        cmdLink;

    /*
     * Asyn interfaces we provide
     */
    char           *portName;
    asynUser       *pasynUser;  /* For controlling diagnostic messages */
    asynStandardInterfaces asynInterfaces;

    /*
     * Configuration
     */
    int             firstBunchNumber;
    int             samplesPerPass;
    int             bunchesPerTurn;
    int             evrTicksPerTurn;
    int             interleaveStride;
    int             evrTriggerCode;
    int             evrInjectionCode;
    int             evr_nsPerTick;

    /*
     * Local state
     */
    int             ignoreCalibration;
    int             relativeSquelch;
    int             absoluteSquelch;
    int             triggerDelay;
    int             triggerLevel;
    int             acqStatus;
    int             triggerPresent;

    /*
     * I/O buffers
     */
    struct hsdPacket commandPacket;
    struct hsdPacket replyPacket;

    /*
     * AFE calibration
     */
    struct calibration{
        int coupling;
        int dac;
        int gnd;
        int cal;
        int open;
        int offset;
    }               cal[ACQ_CHANNEL_COUNT];

    /*
     * Waveforms
     */
    int             noInterleave;
    int             negateChannel[ACQ_CHANNEL_COUNT];
    epicsUInt16     waveformNumber;
    epicsTimeStamp  whenAcquired;
    epicsInt16     *dataRaw;
    epicsInt16     *trigRaw;
    epicsFloat32   *dataFiltered;
    epicsFloat32   *trigFiltered;
    epicsInt16     *peakLocation;
    epicsFloat32   *bunchQ;
    epicsFloat32   *bunchQprev;
    epicsFloat32   *bunchQdelta;
    epicsInt16      peakADC;
    double          peakV;
    double          maxQ;

    /*
     * FIR filter coefficients
     */
    int             filterCoefficientCount;
    double         *filterCoefficients;
    int             filterDelay;

    /*
     * Statistics
     */
    unsigned long   commandCount[COMMAND_RETRY_LIMIT+1];
    unsigned long   commandFailedCount;
    int             timeDifferenceWarned;
    int             timeDifferenceWarnCount;


    /*
     * Scaling
     */
    int             beamCurrent; /* RVAL, since we use asynInt32 */
    epicsTimeStamp  whenCurrentUpdated;
} drvPvt;

/*
 * asynCommon methods
 */
static void
report(void *pvt, FILE *fp, int details)
{
    drvPvt *pdpvt = (drvPvt *)pvt;

    fprintf(fp, " %s %scommunicating\n", pdpvt->cmdLink.portName,
                                pdpvt->cmdLink.isCommunicating ? "" : "NOT ");
}

static asynStatus
connect(void *pvt, asynUser *pasynUser)
{
    pasynManager->exceptionConnect(pasynUser);
    return asynSuccess;
}

static asynStatus
disconnect(void *pvt, asynUser *pasynUser)
{
    pasynManager->exceptionDisconnect(pasynUser);
    return asynSuccess;
}
static asynCommon commonMethods = { report, connect, disconnect };

/*
 * All communication with the FPGA takes place through here
 */
static asynStatus
cmdWriteRead(drvPvt *pdpvt, asynUser *pasynUser, int cmdArgCount, int *replyArgCount)
{
    int retryCount;
    size_t cmdSize = HSD_PROTOCOL_ARG_COUNT_TO_SIZE(cmdArgCount);
    size_t nTrans;
    int eom;
    asynOctet *pasynOctet = pdpvt->cmdLink.poctet->pinterface;
    int omitSend = 0;
    asynStatus status;

    pdpvt->commandPacket.magic = HSD_PROTOCOL_MAGIC;
    if (pdpvt->commandPacket.nonce == 0) {
        epicsTimeStamp now;
        epicsTimeGetCurrent(&now);
        pdpvt->commandPacket.nonce = now.secPastEpoch;
    }
    else {
        pdpvt->commandPacket.nonce++;
    }
    if (!pdpvt->cmdLink.isCommunicating) {
        status = pasynCommonSyncIO->connectDevice(pdpvt->cmdLink.pasynUserCommon);
        if (status != asynSuccess) {
            asynPrint(pasynUser, ASYN_TRACE_ERROR,
                                    "%s failed to connect to %s: %s\n",
                                        pdpvt->cmdLink.portName,
                                        pdpvt->cmdLink.hostInfo,
                                        pdpvt->cmdLink.pasynUserOctet->errorMessage);
            pdpvt->commandFailedCount++;
            return status;
        }
    }
    pdpvt->cmdLink.pasynUserOctet->timeout = 0.3;
    for (retryCount = 0 ; ; ) {
        pasynManager->lockPort(pdpvt->cmdLink.pasynUserOctet);
        if (omitSend) {
            status = asynSuccess;
            omitSend = 0;
        }
        else {
            status = pasynOctet->write(pdpvt->cmdLink.poctet->drvPvt,
                                                  pdpvt->cmdLink.pasynUserOctet,
                                                  (char *)&pdpvt->commandPacket,
                                                  cmdSize, &nTrans);
        }
        if (status == asynSuccess) {
            status = pasynOctet->read(pdpvt->cmdLink.poctet->drvPvt,
                                      pdpvt->cmdLink.pasynUserOctet,
                                      (char *)&pdpvt->replyPacket,
                                      sizeof pdpvt->replyPacket, &nTrans, &eom);
        }
        pasynManager->unlockPort(pdpvt->cmdLink.pasynUserOctet);
        if (status == asynSuccess) {
            if (nTrans >= HSD_PROTOCOL_ARG_COUNT_TO_SIZE(0)) {
                if ((pdpvt->replyPacket.nonce == pdpvt->commandPacket.nonce)
                 && (pdpvt->replyPacket.magic == pdpvt->commandPacket.magic)) {
                    pdpvt->cmdLink.isCommunicating = 1;
                    pdpvt->commandCount[retryCount]++;
                    if (replyArgCount != NULL) {
                        *replyArgCount = HSD_PROTOCOL_SIZE_TO_ARG_COUNT(nTrans);
                    }
                    return asynSuccess;
                }
                epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize,
                            "Sent command %08x:%08X, got reply %08X:%08X",
                                       (unsigned int)pdpvt->commandPacket.magic,
                                       (unsigned int)pdpvt->commandPacket.nonce,
                                       (unsigned int)pdpvt->replyPacket.magic,
                                       (unsigned int)pdpvt->replyPacket.nonce);
                status = asynError;
                omitSend = 1;
            }
            else {
                epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize,
                               "Reply packet length %u, need at least %u",
                               (unsigned int)nTrans,
                               (unsigned int)HSD_PROTOCOL_ARG_COUNT_TO_SIZE(0));
                status = asynError;
            }
        }
        if (++retryCount > COMMAND_RETRY_LIMIT)
            break;
        asynPrint(pasynUser, ASYN_TRACEIO_DRIVER, "%s retry: %s\n",
                   pdpvt->cmdLink.portName,
                   status == asynTimeout ? "Timeout" : pasynUser->errorMessage);
        pdpvt->cmdLink.pasynUserOctet->timeout = 2.0;
    }
    if (status == asynTimeout)
        epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize,
                                                                    "Timeout");
    if (pasynCommonSyncIO->disconnectDevice(pdpvt->cmdLink.pasynUserCommon) != asynSuccess)
        errlogPrintf("%s can't disconnect: %s\n",
                                pdpvt->cmdLink.portName,
                                pdpvt->cmdLink.pasynUserCommon->errorMessage);
    pdpvt->cmdLink.isCommunicating = 0;
    pdpvt->commandFailedCount++;
    return status;
}

/*
 * Waveform callback support
 */
static void
pushWaveforms(drvPvt *pdpvt, asynStatus status)
{
    ELLLIST *pclientList;
    interruptNode *pnode;

    pasynManager->interruptStart(pdpvt->asynInterfaces.float32ArrayInterruptPvt, &pclientList);
    pnode = (interruptNode *)ellFirst(pclientList);
    while (pnode) {
        asynFloat32ArrayInterrupt *float32ArrayInterrupt = pnode->drvPvt;
        int idx = float32ArrayInterrupt->addr & HSD_PROTOCOL_CMD_MASK_IDX;
        int n;
        epicsFloat32 *buf;

        pnode = (interruptNode *)ellNext(&pnode->node);
        switch (idx) {
        case A_WAVEFORMS_IDX_DATA_FILTERED:
            buf = pdpvt->dataFiltered;
            n = pdpvt->samplesPerPass;
            break;
        case A_WAVEFORMS_IDX_TRIG_FILTERED:
            buf = pdpvt->trigFiltered;
            n = pdpvt->samplesPerPass;
            break;
        case A_WAVEFORMS_IDX_BUNCH_Q:
            buf = pdpvt->bunchQ;
            n = pdpvt->bunchesPerTurn;
            break;
        case A_WAVEFORMS_IDX_BUNCH_Q_DELTA:
            buf = pdpvt->bunchQdelta;
            n = pdpvt->bunchesPerTurn;
            break;
        case A_WAVEFORMS_IDX_BUNCH_Q_INJ:
            if (!(pdpvt->acqStatus & BCM_PROTOCOL_ACQ_FOLLOWS_INJECTION)) {
                continue;
            }
            buf = pdpvt->bunchQdelta;
            n = pdpvt->bunchesPerTurn;
            break;
        default: continue;
        }
        float32ArrayInterrupt->pasynUser->auxStatus = status;
        float32ArrayInterrupt->pasynUser->timestamp = pdpvt->whenAcquired;
        float32ArrayInterrupt->callback(float32ArrayInterrupt->userPvt,
                                        float32ArrayInterrupt->pasynUser,
                                        buf, n);
    }
    pasynManager->interruptEnd(pdpvt->asynInterfaces.float32ArrayInterruptPvt);

    pasynManager->interruptStart(pdpvt->asynInterfaces.int16ArrayInterruptPvt, &pclientList);
    pnode = (interruptNode *)ellFirst(pclientList);
    while (pnode) {
        asynInt16ArrayInterrupt *int16ArrayInterrupt = pnode->drvPvt;
        int idx = int16ArrayInterrupt->addr & HSD_PROTOCOL_CMD_MASK_IDX;
        epicsInt16 *buf;

        pnode = (interruptNode *)ellNext(&pnode->node);
        switch (idx) {
        case A_WAVEFORMS_IDX_DATA_RAW:      buf = pdpvt->dataRaw;      break;
        case A_WAVEFORMS_IDX_TRIG_RAW:      buf = pdpvt->trigRaw;      break;
        case A_WAVEFORMS_IDX_PEAK_LOCATION: buf = pdpvt->peakLocation; break;
        default:                                                       continue;
        }
        int16ArrayInterrupt->pasynUser->auxStatus = status;
        int16ArrayInterrupt->pasynUser->timestamp = pdpvt->whenAcquired;
        int16ArrayInterrupt->callback(int16ArrayInterrupt->userPvt,
                                      int16ArrayInterrupt->pasynUser,
                                      buf, pdpvt->samplesPerPass);
    }
    pasynManager->interruptEnd(pdpvt->asynInterfaces.int16ArrayInterruptPvt);

    /*
     * Push useful scalars, too
     */
    pasynManager->interruptStart(pdpvt->asynInterfaces.float64InterruptPvt, &pclientList);
    pnode = (interruptNode *)ellFirst(pclientList);
    while (pnode) {
        asynFloat64Interrupt *float64Interrupt = pnode->drvPvt;
        epicsFloat64 x;

        pnode = (interruptNode *)ellNext(&pnode->node);
        switch (float64Interrupt->addr) {
        case A_HI_IOC|A_IOC_LO_INTERNAL_VALUE|A_INTERNAL_VALUE_IDX_MAXIMUM_ADC:
            x = pdpvt->peakADC;
            break;
        case A_HI_IOC|A_IOC_LO_INTERNAL_VALUE|A_INTERNAL_VALUE_IDX_MAXIMUM_V:
            x = pdpvt->peakV;
            break;
        case A_HI_IOC|A_IOC_LO_INTERNAL_VALUE|A_INTERNAL_VALUE_IDX_MAXIMUM_CHARGE:
            x = pdpvt->maxQ;
            break;
        default:                                                     continue;
        }
        float64Interrupt->pasynUser->auxStatus = status;
        float64Interrupt->pasynUser->timestamp = pdpvt->whenAcquired;
        float64Interrupt->callback(float64Interrupt->userPvt,
                                      float64Interrupt->pasynUser, x);
    }
    pasynManager->interruptEnd(pdpvt->asynInterfaces.float64InterruptPvt);

    pasynManager->interruptStart(pdpvt->asynInterfaces.int32InterruptPvt, &pclientList);
    pnode = (interruptNode *)ellFirst(pclientList);
    while (pnode) {
        asynInt32Interrupt *int32Interrupt = pnode->drvPvt;
        int ahi, alo, idx;
        epicsUInt32 v;
        pnode = (interruptNode *)ellNext(&pnode->node);
        ahi = int32Interrupt->addr & HSD_PROTOCOL_CMD_MASK_HI;
        alo = int32Interrupt->addr & HSD_PROTOCOL_CMD_MASK_LO;
        idx = int32Interrupt->addr & HSD_PROTOCOL_CMD_MASK_IDX;
        if (ahi == A_HI_IOC) {
            switch (alo) {
            case A_IOC_LO_ACQ_STATUS_CLIPPING:
                v = (pdpvt->acqStatus & ACQ_STATUS_CLIPPING(idx)) != 0;
                break;

            case A_IOC_LO_ACQ_STATUS_OVER_VOLTAGE:
                v = (pdpvt->acqStatus & ACQ_STATUS_OVER_VOLTAGE(idx)) != 0;
                break;

            case A_IOC_LO_ACQ_STATUS_PLL_LOCKED:
                v = (pdpvt->acqStatus & ACQ_STATUS_TILE_PLL_LOCKED(idx)) != 0;
                break;

            case A_IOC_LO_TRIGGER_STATUS:
                switch (idx) {
                case 0:
                    v = pdpvt->triggerPresent;
                    break;
                case 1:
                    v = (pdpvt->acqStatus&BCM_PROTOCOL_ACQ_SOFTWARE_TRIGGER)!=0;
                    break;
                default:
                    continue;
                }
                break;

            default:
                continue;
            }
            int32Interrupt->pasynUser->auxStatus = status;
            int32Interrupt->pasynUser->timestamp = pdpvt->whenAcquired;
            int32Interrupt->callback(int32Interrupt->userPvt,
                                     int32Interrupt->pasynUser, v);
        }
    }
    pasynManager->interruptEnd(pdpvt->asynInterfaces.int32InterruptPvt);
}

static void
determineBunchCharges(drvPvt *pdpvt, asynUser *pasynUser)
{
    epicsFloat32 peakValue = -100000, totalCount = 0;
    int indexOfPeak = 0;
    int halfWidthMax = SAMPLES_PER_BUCKET / 3;
    int searchHalfwidth = halfWidthMax / 2;
    int i;
    double voltsPerCount;

    /* Find peak */
    pdpvt->peakADC = 0;
    for (i = 0 ; i < pdpvt->samplesPerPass ; i++) {
        epicsFloat32 v = pdpvt->dataFiltered[i];
        int r = pdpvt->dataRaw[i];
        if (abs(r) > pdpvt->peakADC) pdpvt->peakADC = r;
        if (v > peakValue) {
            peakValue = v;
            indexOfPeak = i;
        }
    }
    if (pdpvt->ignoreCalibration) {
        voltsPerCount = 1.0;
    }
    else {
        double dacVoltage = (pdpvt->cal[0].dac * 2.5) / 65536;
        voltsPerCount = dacVoltage / (pdpvt->cal[0].cal - pdpvt->cal[0].gnd);
    }
    pdpvt->peakV = pdpvt->peakADC * voltsPerCount;
    memset (pdpvt->peakLocation, 0, sizeof(*pdpvt->peakLocation) * pdpvt->samplesPerPass);
    asynPrint(pasynUser, ASYN_TRACEIO_DRIVER, "peakValue: %g  Index: %d\n",
                                                        peakValue, indexOfPeak);
    if (peakValue < pdpvt->absoluteSquelch) {
        for (i = 0 ; i < pdpvt->bunchesPerTurn ; i++) {
            pdpvt->bunchQ[i] = 0;
        }
        pdpvt->maxQ = 1;

    }
    else {
        int bucketOfPeak = indexOfPeak / SAMPLES_PER_BUCKET;
        epicsFloat32 cutoff = peakValue * (pdpvt->relativeSquelch / 1.0e6);
        epicsFloat32 maxSum = 0;
        epicsTimeStamp now;
        double elapsed;
        double scaleFactor;

        /*
         * Sum samples around peaks
         */
        for (i = 0 ; i < pdpvt->bunchesPerTurn ; i++) {
            int ix, j;
            int b = (i + bucketOfPeak) % pdpvt->bunchesPerTurn;
            int nominalCenter = WRAP_SAMPLE_INDEX(indexOfPeak +
                                                       (i * SAMPLES_PER_BUCKET));
            int actualCenter = nominalCenter;
            epicsFloat32 s, sum = 0;
            int flatTop = 0;
            peakValue = -100000;
            for (j = -searchHalfwidth ; j <= searchHalfwidth ; j++) {
                ix = WRAP_SAMPLE_INDEX(nominalCenter + j);
                s = pdpvt->dataFiltered[ix];
                if (s == peakValue) {
                    flatTop++;
                    if ((flatTop & 0x1) == 0)
                        actualCenter++;
                }
                else {
                    flatTop = 0;
                    if (s > peakValue) {
                        actualCenter = ix;
                        peakValue = s;
                    }
                }
            }
            if ((abs(nominalCenter - actualCenter) < (searchHalfwidth-1))
             && (peakValue >= pdpvt->absoluteSquelch)
             && (peakValue >= cutoff)) {
                pdpvt->peakLocation[actualCenter] = 5000;
                sum = peakValue;

                /*
                 * Accumulate on left side of peak until below threshold.
                 */
                for (j = 1 ; j <= halfWidthMax ; j++) {
                    ix = WRAP_SAMPLE_INDEX(actualCenter - j);
                    s = pdpvt->dataFiltered[ix];
                    if (s < cutoff)
                        break;
                    sum += s;
                    pdpvt->peakLocation[ix] = cutoff;
                }

                /*
                 * Accumulate on right side of peak until below threshold.
                 */
                for (j = 1 ; j <= halfWidthMax ; j++) {
                    ix = WRAP_SAMPLE_INDEX(actualCenter + j);
                    s = pdpvt->dataFiltered[ix];
                    if (s < cutoff)
                        break;
                    sum += s;
                    pdpvt->peakLocation[ix] = cutoff;
                }
            }
            pdpvt->bunchQ[b] = sum;
            totalCount += sum;
            if (sum > maxSum) maxSum = sum;
        }

        /*
         * Normalize
         * Convert sum to current
         *     1e6 -- Account for $(P)$(R):beamCurrent.ESLO
         *            We fetch the raw value, in nA.
         * Revert to default scaling if beam current measurement is stale.
         */
        epicsTimeGetCurrent(&now);
        elapsed = epicsTimeDiffInSeconds(&now, &pdpvt->whenCurrentUpdated);
        if ((elapsed < 0)
         || (elapsed > 30)
         || (pdpvt->beamCurrent <=   1000000)
         || (pdpvt->beamCurrent > 1000000000)) {
                scaleFactor = 1.0 / maxSum;
        }
        else {
            scaleFactor = pdpvt->beamCurrent / (totalCount * 1e6);
        }
        pdpvt->maxQ = maxSum * scaleFactor;
        for (i = 0 ; i < pdpvt->bunchesPerTurn ; i++) {
            pdpvt->bunchQ[i] *= scaleFactor;
            pdpvt->bunchQdelta[i] = (pdpvt->bunchQ[i] - pdpvt->bunchQprev[i]);
            pdpvt->bunchQprev[i] = pdpvt->bunchQ[i];
        }
    }
}

/*
 * Apply calibration offset and clip to short limits
 */
static int
applyOffset(int rawValue, int offset, int negate)
{
    int v = rawValue - offset;
    if (negate) v = -v;
    if (v > SHRT_MAX) return SHRT_MAX;
    if (v < SHRT_MIN) return SHRT_MIN;
    return v;
}

/*
 * Get time from data or system
 */
static void
setTimestamp(drvPvt *pdpvt, int isValid,
              epicsUInt32 posixXeconds, epicsUInt32 ticks, epicsTimeStamp *ts)
{
    double x;
    epicsTimeStamp iocTime;

    epicsTimeGetCurrent(&iocTime);
    if (isValid && (posixXeconds != 0)
     && ((x = ticks * pdpvt->evr_nsPerTick) < 3.5e9)) {
        int diff;
        if (posixXeconds > POSIX_TIME_AT_EPICS_EPOCH)
            ts->secPastEpoch = posixXeconds - POSIX_TIME_AT_EPICS_EPOCH;
        else
            ts->secPastEpoch = posixXeconds;
        if (x < 1e9) {
            ts->nsec = x;
        }
        else {
            epicsUInt64 n = x;
            ts->secPastEpoch += n / 1000000000;
            ts->nsec = n % 1000000000;
        }
        diff = ts->secPastEpoch - iocTime.secPastEpoch;
        if (abs(diff) > 5) {
            if (!pdpvt->timeDifferenceWarned) {
                if (pdpvt->timeDifferenceWarnCount < 100) {
                    asynPrint(pdpvt->cmdLink.pasynUserOctet, ASYN_TRACE_ERROR,
                               "%s: FPGA - IOC seconds: %d.\n",
                                                         pdpvt->portName, diff);
                    pdpvt->timeDifferenceWarned = 1;
                    pdpvt->timeDifferenceWarnCount++;
                }
            }
        }
        else {
            if (pdpvt->timeDifferenceWarned) {
                asynPrint(pdpvt->cmdLink.pasynUserOctet, ASYN_TRACE_ERROR,
                          "%s: FPGA/IOC time stamps agree.\n", pdpvt->portName);
                pdpvt->timeDifferenceWarned = 0;
            }
        }
    }
    else {
        if (!pdpvt->timeDifferenceWarned) {
            asynPrint(pdpvt->cmdLink.pasynUserOctet, ASYN_TRACE_ERROR,
                     "%s: FPGA time bad -- using IOC time.\n", pdpvt->portName);
            pdpvt->timeDifferenceWarned = 1;
        }
        *ts = iocTime;
    }
}

/*
 * Read back waveforms
 */
static asynStatus
readWaveforms(drvPvt *pdpvt, asynUser *pasynUser, int nRead)
{
    asynStatus status;
    int readOffset = 0, destIdx = 0;
    int i, idx = 3;

    setTimestamp(pdpvt, 1, pdpvt->replyPacket.args[0],
                           pdpvt->replyPacket.args[1], &pdpvt->whenAcquired);
    pdpvt->acqStatus = pdpvt->replyPacket.args[2];
    for (i = 0 ; i < ACQ_CHANNEL_COUNT ; i++) {
        struct calibration *cp = &pdpvt->cal[i];
        if (idx > (nRead - 3)) {
            epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize,
                                          "Reply packet too small (%d)", nRead);
            return asynError;
        }
        cp->coupling = pdpvt->replyPacket.args[idx++];
        cp->gnd = (epicsInt16)(pdpvt->replyPacket.args[idx] & 0xFFFF);
        cp->open = (epicsInt16)(pdpvt->replyPacket.args[idx++] >> 16);
        cp->dac = pdpvt->replyPacket.args[idx] & 0xFFFF;
        cp->cal = pdpvt->replyPacket.args[idx++] >> 16;
        if (pdpvt->ignoreCalibration) {
            cp->offset = 0;
        }
        else if ((cp->coupling == AFE_COUPLING_AC)
              || (cp->coupling == AFE_COUPLING_TRAINING)) {
            cp->offset = cp->open;
        }
        else {
            cp->offset = cp->gnd;
        }
    }
    for (;;) {
        while ((idx < nRead) && (readOffset < pdpvt->samplesPerPass)) {
            epicsUInt32 v = pdpvt->replyPacket.args[idx++];
            pdpvt->dataRaw[destIdx] = applyOffset((epicsInt16)(v & 0xFFFF),
                                 pdpvt->cal[0].offset, pdpvt->negateChannel[0]);
            pdpvt->trigRaw[destIdx] = applyOffset((epicsInt16)(v >> 16),
                                 pdpvt->cal[1].offset, pdpvt->negateChannel[1]);
            readOffset++;
            destIdx += pdpvt->noInterleave ? 1 : pdpvt->interleaveStride;
            destIdx = WRAP_SAMPLE_INDEX(destIdx);
        }
        if (readOffset == pdpvt->samplesPerPass) {
            break;
        }
        pdpvt->commandPacket.args[0] = readOffset;
        status = cmdWriteRead(pdpvt, pasynUser, 2, &nRead);
        if (status != asynSuccess) return status;
        if (nRead < 1) {
            epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize,
                                       "Waveform disappeared while being read");
            return asynError;
        }
        idx = 0;
    }
    return asynSuccess;
}

/*
 * Rotate acquisition buffers to get trigger in desired location
 */
static void
reverseBufferInt16(epicsInt16 *buf, int size)
{
    epicsInt16 *lo = buf;
    epicsInt16 *hi = buf + size - 1;

    while (lo < hi) {
        epicsInt16 t = *lo;
        *lo = *hi;
        *hi = t;
        lo++;
        hi--;
    }
}
static void
rotateBufferInt16(epicsInt16 *buf, int shift, int size)
{
    reverseBufferInt16(buf, shift);
    reverseBufferInt16(buf +  shift, size - shift);
    reverseBufferInt16(buf, size);
}
static void
reverseBufferFloat32(epicsFloat32 *buf, int size)
{
    epicsFloat32 *lo = buf;
    epicsFloat32 *hi = buf + size - 1;

    while (lo < hi) {
        epicsFloat32 t = *lo;
        *lo = *hi;
        *hi = t;
        lo++;
        hi--;
    }
}
static void
rotateBufferFloat32(epicsFloat32 *buf, int shift, int size)
{
    reverseBufferFloat32(buf, shift);
    reverseBufferFloat32(buf +  shift, size - shift);
    reverseBufferFloat32(buf, size);
}
static void
rotateBuffers(drvPvt *pdpvt, int shift)
{
    rotateBufferInt16(pdpvt->dataRaw, shift, pdpvt->samplesPerPass);
    rotateBufferInt16(pdpvt->trigRaw, shift, pdpvt->samplesPerPass);
    rotateBufferFloat32(pdpvt->dataFiltered, shift, pdpvt->samplesPerPass);
    rotateBufferFloat32(pdpvt->trigFiltered, shift, pdpvt->samplesPerPass);
}

/*
 * Find trigger location -- pretty simple-minded for now
 * Must set pass limit fairly high to handle the case where the first samples
 * in the buffer are above the hysteresis level but below the trigger level.
 */
static int
findTrigger(drvPvt *pdpvt)
{
    int idx = 0, limit = pdpvt->samplesPerPass + (pdpvt->samplesPerPass / 2);
    epicsFloat32 threshold = pdpvt->triggerLevel - TRIGGER_HYSTERESIS;

    while (pdpvt->trigFiltered[WRAP_SAMPLE_INDEX(idx)] > threshold) {
        if (idx >= limit) {
            return -1;
        }
        idx++;
    }
    while (pdpvt->trigFiltered[WRAP_SAMPLE_INDEX(idx)] < pdpvt->triggerLevel) {
        if (idx >= limit) {
            return -1;
        }
        idx++;
    }
    idx = WRAP_SAMPLE_INDEX(idx);
    return idx;
}

/*
 * Apply digital filter and remove DC offset
 */
static void
applyFilter(drvPvt *pdpvt, const epicsInt16 *src, epicsFloat32 *dest)
{
    int i, offset;
    double sampleSum = 0;

    /* Avoid modulus of negative number */
    if (pdpvt->filterDelay < 0) {
        offset = pdpvt->samplesPerPass -
                           (-pdpvt->samplesPerPass % pdpvt->samplesPerPass);
    }
    else {
        offset = pdpvt->filterDelay % pdpvt->samplesPerPass;
    }
    for (i = 0 ; i < pdpvt->samplesPerPass ; i++) {
        double filteredValue;
        if (pdpvt->filterCoefficientCount > 0) {
            int j;
            filteredValue = 0.0;
            for (j = 0 ; j < pdpvt->filterCoefficientCount ; j++) {
                filteredValue += src[WRAP_SAMPLE_INDEX(i+j)] *
                                                   pdpvt->filterCoefficients[j];
            }
        }
        else {
            filteredValue = src[i];
        }
        dest[WRAP_SAMPLE_INDEX(i+offset)] = filteredValue;
        sampleSum += filteredValue;
    }
    sampleSum /= pdpvt->samplesPerPass;
    for (i = 0 ; i < pdpvt->samplesPerPass ; i++) {
        dest[i] -= sampleSum;
    }
}

/*
 * Process a new set of acquired waveforms
 */
static asynStatus
processWaveforms(drvPvt *pdpvt, asynUser *pasynUser)
{
    int triggerLocation, shift;

    applyFilter(pdpvt, pdpvt->dataRaw, pdpvt->dataFiltered);
    applyFilter(pdpvt, pdpvt->trigRaw, pdpvt->trigFiltered);
    triggerLocation = findTrigger(pdpvt);
    if (triggerLocation >= 0) {
        pdpvt->triggerPresent = 1;
        shift = WRAP_SAMPLE_INDEX(triggerLocation - pdpvt->triggerDelay);
        if (shift != 0) {
            rotateBuffers(pdpvt, shift);
        }
        determineBunchCharges(pdpvt, pasynUser);
    }
    else {
        pdpvt->triggerPresent = 0;
    }
    return asynSuccess;
}

/*
 * asynInt32 methods
 */
static void
processMonitorPacket(drvPvt *pdpvt, asynStatus status, int replyArgCount)
{
    ELLLIST *pclientList;
    interruptNode *pnode;
    epicsTimeStamp when;

    if ((status == asynSuccess) && (replyArgCount < 2)) {
        status = asynError;
    }
    setTimestamp(pdpvt, (status == asynSuccess),
                 pdpvt->replyPacket.args[0], pdpvt->replyPacket.args[1], &when);
    pasynManager->interruptStart(pdpvt->asynInterfaces.int32InterruptPvt, &pclientList);
    pnode = (interruptNode *)ellFirst(pclientList);
    while (pnode) {
        asynInt32Interrupt *int32Interrupt = pnode->drvPvt;
        int ahi, alo, idx;
        pnode = (interruptNode *)ellNext(&pnode->node);
        ahi = int32Interrupt->addr & HSD_PROTOCOL_CMD_MASK_HI;
        alo = int32Interrupt->addr & HSD_PROTOCOL_CMD_MASK_LO;
        idx = int32Interrupt->addr & HSD_PROTOCOL_CMD_MASK_IDX;
        if (ahi == HSD_PROTOCOL_CMD_HI_SYSMON) {
            int32_t v = 0;
            int32Interrupt->pasynUser->auxStatus = status;
            int32Interrupt->pasynUser->timestamp = when;
            if (status == asynSuccess) {
                if ((idx < 2) || (idx >= replyArgCount)) {
                    int32Interrupt->pasynUser->auxStatus = asynError;
                }
                else if (alo == HSD_PROTOCOL_CMD_SYSMON_LO_INT32) {
                    v = pdpvt->replyPacket.args[idx];
                    }
                else if (alo == HSD_PROTOCOL_CMD_SYSMON_LO_UINT16_LO) {
                    v = pdpvt->replyPacket.args[idx] & 0xFFFF;
                }
                else if (alo == HSD_PROTOCOL_CMD_SYSMON_LO_UINT16_HI) {
                    v = (pdpvt->replyPacket.args[idx] >> 16) & 0xFFFF;
                }
                else if (alo == HSD_PROTOCOL_CMD_SYSMON_LO_INT16_LO) {
                    v = pdpvt->replyPacket.args[idx] & 0xFFFF;
                    if (v & 0x8000) v -= 0x10000;
                }
                else if (alo == HSD_PROTOCOL_CMD_SYSMON_LO_INT16_HI) {
                    v = (pdpvt->replyPacket.args[idx] >> 16) & 0xFFFF;
                    if (v & 0x8000) v -= 0x10000;
                }
                else {
                    int32Interrupt->pasynUser->auxStatus = asynError;
                }
            }
            int32Interrupt->callback(int32Interrupt->userPvt,
                                     int32Interrupt->pasynUser, v);
        }
    }
    pasynManager->interruptEnd(pdpvt->asynInterfaces.int32InterruptPvt);
}

static asynStatus
int32Write(void *pvt, asynUser *pasynUser, epicsInt32 value)
{
    drvPvt *pdpvt = (drvPvt *)pvt;
    int address;
    asynStatus status;
    int ahi, alo, idx;

    if ((status = pasynManager->getAddr(pasynUser, &address)) != asynSuccess)
        return status;
    ahi = address & HSD_PROTOCOL_CMD_MASK_HI;
    alo = address & HSD_PROTOCOL_CMD_MASK_LO;
    idx = address & HSD_PROTOCOL_CMD_MASK_IDX;
    switch (address) {
    case A_HI_IOC|A_IOC_LO_INTERNAL_VALUE|A_INTERNAL_VALUE_IDX_TRIGGER_LEVEL:
        pdpvt->triggerLevel = value;
        break;

    case A_HI_IOC|A_IOC_LO_INTERNAL_VALUE|A_INTERNAL_VALUE_IDX_TRIGGER_DELAY:
        if (value < 0)
            value = pdpvt->samplesPerPass - (-value % pdpvt->samplesPerPass);
        pdpvt->triggerDelay = WRAP_SAMPLE_INDEX(value);
        break;

    case A_HI_IOC|A_IOC_LO_INTERNAL_VALUE|A_INTERNAL_VALUE_IDX_RELATIVE_SQUELCH:
        pdpvt->relativeSquelch = value;
        break;

    case A_HI_IOC|A_IOC_LO_INTERNAL_VALUE|A_INTERNAL_VALUE_IDX_ABSOLUTE_SQUELCH:
        pdpvt->absoluteSquelch = value;
        break;

    case A_HI_IOC|A_IOC_LO_INTERNAL_VALUE|A_INTERNAL_VALUE_IDX_SET_BEAM_CURRENT:
        pdpvt->beamCurrent = value;
        epicsTimeGetCurrent(&pdpvt->whenCurrentUpdated);
        break;

    case A_HI_IOC|A_IOC_LO_INTERNAL_VALUE|A_INTERNAL_VALUE_IDX_NO_INTERLEAVE:
        pdpvt->noInterleave = (value != 0);
        break;

    case A_HI_IOC|A_IOC_LO_INTERNAL_VALUE|A_INTERNAL_VALUE_IDX_NEGATE_DATA:
        pdpvt->negateChannel[0] = (value != 0);
        break;

    case A_HI_IOC|A_IOC_LO_INTERNAL_VALUE|A_INTERNAL_VALUE_IDX_NEGATE_TRIGGER:
        pdpvt->negateChannel[1] = (value != 0);
        break;

    case A_HI_IOC|A_IOC_LO_INTERNAL_VALUE|A_INTERNAL_VALUE_IDX_FILTER_DELAY:
        pdpvt->filterDelay = value;
        break;

    case A_HI_IOC|A_IOC_LO_INTERNAL_VALUE|A_INTERNAL_VALUE_IDX_IGNORE_CALIB:
        pdpvt->ignoreCalibration = value;
        break;

    default:
        if ((ahi == HSD_PROTOCOL_CMD_HI_LONGOUT)
         && (alo == HSD_PROTOCOL_CMD_LONGOUT_LO_GENERIC)) {
            /* Override value for some addresses */
            switch (idx) {
            case BCM_PROTOCOL_CMD_LONGOUT_ACQUISITION_SIZE:
                value = pdpvt->samplesPerPass;
                break;
            case HSD_PROTOCOL_CMD_LONGOUT_GENERIC_EVR_CLK_PER_TURN:
                value = pdpvt->evrTicksPerTurn;
                break;
            case BCM_PROTOCOL_CMD_LONGOUT_EVENT_TRIGGER:
                value = pdpvt->evrTriggerCode;
                break;
            case BCM_PROTOCOL_CMD_LONGOUT_EVENT_INJECTION:
                value = pdpvt->evrInjectionCode;
                break;
            }
        }
        pdpvt->commandPacket.command = address;
        pdpvt->commandPacket.args[0] = value;
        status = cmdWriteRead(pdpvt, pasynUser, 1, NULL);
        break;
    }
    return status;
}

static asynStatus
int32Read(void *pvt, asynUser *pasynUser, epicsInt32 *value)
{
    drvPvt *pdpvt = (drvPvt *)pvt;
    asynStatus status;
    int address, ahi, alo, idx;
    int nRead;

    if ((status = pasynManager->getAddr(pasynUser, &address)) != asynSuccess)
        return status;
    ahi = address & HSD_PROTOCOL_CMD_MASK_HI;
    alo = address & HSD_PROTOCOL_CMD_MASK_LO;
    idx = address & HSD_PROTOCOL_CMD_MASK_IDX;
    switch (ahi) {
    case HSD_PROTOCOL_CMD_HI_SYSMON:
        pdpvt->commandPacket.command = address;
        status = cmdWriteRead(pdpvt, pasynUser, 0, &nRead);
        processMonitorPacket(pdpvt, status, nRead);
        if ((status == asynSuccess) && (nRead >= 1)) {
            /* Channel count and power-up status are in last word */
            *value = pdpvt->replyPacket.args[nRead-1] & 0xFFFF;
        }
        break;

    case HSD_PROTOCOL_CMD_HI_LONGIN:
        pdpvt->commandPacket.command = address;
        status = cmdWriteRead(pdpvt, pasynUser, 0, &nRead);
        if ((status == asynSuccess) && (nRead != 1)) {
            epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize,
                                                               "Bad read size");
            status = asynError;
            break;
        }
        *value = pdpvt->replyPacket.args[0];
        break;

    case A_HI_IOC:
        if (alo == A_IOC_LO_STATISTICS) {
            if (idx <= COMMAND_RETRY_LIMIT)
                *value = pdpvt->commandCount[idx];
            else
                *value = pdpvt->commandFailedCount;
            break;
        }
        else if (alo == A_IOC_LO_POLL_WAVEFORMS) {
            pdpvt->commandPacket.command = HSD_PROTOCOL_CMD_HI_WAVEFORM;
            pdpvt->commandPacket.args[0] = 0;
            pdpvt->commandPacket.args[1] = 0;
            status = cmdWriteRead(pdpvt, pasynUser, 2, &nRead);
            *value = nRead;
            if (status == asynSuccess) {
                if (nRead < 8) {
                    /* New waveform not available */
                    break;
                }
                status = readWaveforms(pdpvt, pasynUser, nRead);
                if (status == asynSuccess) {
                    status = processWaveforms(pdpvt, pasynUser);
                }
            }
            pushWaveforms(pdpvt, status);
            break;
        }
        /* Fall through to default case */

    default:
        epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize,
                                                        "Invalid read address");
        return asynError;
    }
    return status;
}
static asynInt32 int32Methods = { int32Write, int32Read };

/*
 * asynUInt32Digital methods
 * Just call on asynInt32 to do the work
 */
asynStatus
uint32DigitalWrite(void *pvt, asynUser *pasynUser, epicsUInt32 value,
                                                   epicsUInt32 mask)
{
    return int32Write(pvt, pasynUser, value);
}

asynStatus
uint32DigitalRead(void *pvt, asynUser *pasynUser, epicsUInt32 *value,
                                                  epicsUInt32 mask)
{
    asynStatus status;
    epicsInt32 v = 0;

    status = int32Read(pvt, pasynUser, &v);
    if (status == asynSuccess) *value = v;
    return status;
}
static asynUInt32Digital uint32DigitalMethods = { uint32DigitalWrite,
                                                  uint32DigitalRead };

/*
 * asynFloat64 methods
 * There are none.  Everything is handled through interrupt callbacks.
 */
static asynFloat64 float64Methods = { NULL, NULL };

/*
 * asynFloat32Array methods
 * There are none.  Everything is handled through interrupt callbacks.
 */
static asynFloat32Array float32ArrayMethods = { NULL, NULL };

/*
 * asynInt32Array methods
 * RF clock PLL configuration
 */
static asynStatus
int32ArrayWrite(void *pvt, asynUser *pasynUser, epicsInt32 *value, size_t n)
{
    drvPvt *pdpvt = (drvPvt *)pvt;
    asynStatus status;
    int address, ahi, idx;
    int i, nRead;

    if ((status = pasynManager->getAddr(pasynUser, &address)) != asynSuccess)
        return status;
    ahi = address & HSD_PROTOCOL_CMD_MASK_HI;
    idx = address & HSD_PROTOCOL_CMD_MASK_IDX;
    switch (ahi) {
    case HSD_PROTOCOL_CMD_HI_PLL_CONFIG:
        if (idx == 0) {
            pdpvt->commandPacket.command = address;
            if (n > HSD_PROTOCOL_ARG_CAPACITY) n = HSD_PROTOCOL_ARG_CAPACITY;
            for (i = 0 ; i < n ; i++) {
                pdpvt->commandPacket.args[i] = value[i];
            }
            status = cmdWriteRead(pdpvt, pasynUser, n, &nRead);
            break;
        }
        /* Fall through to default */
    default:
        epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize,
                                                             "Invalid address");
        return asynError;
    }
    return asynSuccess;
}
static asynStatus
int32ArrayRead(void *pvt, asynUser *pasynUser, epicsInt32 *value, size_t n, size_t *nIn)
{
    drvPvt *pdpvt = (drvPvt *)pvt;
    asynStatus status;
    int address, ahi, idx;
    int i, nRead;

    if ((status = pasynManager->getAddr(pasynUser, &address)) != asynSuccess)
        return status;
    ahi = address & HSD_PROTOCOL_CMD_MASK_HI;
    idx = address & HSD_PROTOCOL_CMD_MASK_IDX;
    switch (ahi) {
    case HSD_PROTOCOL_CMD_HI_PLL_CONFIG:
        if (idx == 0) {
            pdpvt->commandPacket.command = address;
            status = cmdWriteRead(pdpvt, pasynUser, 0, &nRead);
            if (status == asynSuccess) {
                if (n > nRead) n = nRead;
                for (i = 0 ; i < n ; i++) {
                    value[i] = pdpvt->replyPacket.args[i];
                }
                *nIn = n;
            }
            break;
        }
        /* Fall through to default */
    default:
        epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize,
                                                             "Invalid address");
        return asynError;
    }
    return asynSuccess;
}
static asynInt32Array int32ArrayMethods = { int32ArrayWrite, int32ArrayRead };

/*
 * asynInt16Array methods
 * Only use is to fill x-axis waveform on startup
 */
static asynStatus
int16ArrayRead(void *pvt, asynUser *pasynUser, epicsInt16 *value, size_t n, size_t *nIn)
{
    drvPvt *pdpvt = (drvPvt *)pvt;
    int i;
    int address;
    asynStatus status;

    if (n != pdpvt->bunchesPerTurn) {
        epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize,
                       "Incorrect NELM -- should be %d", pdpvt->bunchesPerTurn);
        return asynError;
    }
    if ((status = pasynManager->getAddr(pasynUser, &address)) != asynSuccess)
        return status;
    if (address != A_HI_IOC) {
        epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize,
                     "Invalid address %#x -- should be %#x", address, A_HI_IOC);
        return asynError;
    }
    for (i = 0 ; i < pdpvt->bunchesPerTurn ; i++) {
        *value++ = i + pdpvt->firstBunchNumber;
    }
    *nIn = n;
    return asynSuccess;
}
static asynInt16Array int16ArrayMethods = { NULL, int16ArrayRead };

/*
 * asynFloat64Array methods
 * Filter coefficients.
 */
static asynStatus
asynFloat64ArrayWrite(void *pvt, asynUser *pasynUser, epicsFloat64 *value, size_t n)
{
    drvPvt *pdpvt = (drvPvt *)pvt;
    size_t l = n * sizeof *value;

    pdpvt->filterCoefficients = realloc(pdpvt->filterCoefficients, l);
    if (pdpvt->filterCoefficients == NULL) {
        pdpvt->filterCoefficientCount = 0;
        epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize,
                        "Unable to allocate memory for %u filter coefficients",
                                                               (unsigned int)n);
        return asynError;
    }
    pdpvt->filterCoefficientCount = n;
    memcpy(pdpvt->filterCoefficients, value, l);
    return asynSuccess;
}
static asynStatus
asynFloat64ArrayRead(void *pvt, asynUser *pasynUser, epicsFloat64 *value, size_t n, size_t *nIn)
{
    drvPvt *pdpvt = (drvPvt *)pvt;

    if (n > pdpvt->filterCoefficientCount) {
        n = pdpvt->filterCoefficientCount;
    }
    if (n) {
        memcpy(value, pdpvt->filterCoefficients, n * sizeof *value);
    }
    *nIn = n;
    return asynSuccess;
}
static asynFloat64Array float64ArrayMethods =
                                { asynFloat64ArrayWrite, asynFloat64ArrayRead };

/*
 * asynOctet methods
 */
static asynStatus
octetRead(void *pvt, asynUser *pasynUser, char *data, size_t maxchars, size_t *nTransferred, int *eomReason)
{
    drvPvt *pdpvt = (drvPvt *)pvt;
    asynStatus status;
    int address, nRead;
    int len;
    time_t tBuf;

    if ((status = pasynManager->getAddr(pasynUser, &address)) != asynSuccess)
        return status;
    switch (address) {
    case HSD_PROTOCOL_CMD_HI_LONGIN|HSD_PROTOCOL_CMD_LONGIN_IDX_FIRMWARE_BUILD_DATE:
    case HSD_PROTOCOL_CMD_HI_LONGIN|HSD_PROTOCOL_CMD_LONGIN_IDX_SOFTWARE_BUILD_DATE:
        break;

    default:
        epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize,
                                                             "Invalid address");
        return asynError;
    }
    pdpvt->commandPacket.command = address;
    status = cmdWriteRead(pdpvt, pasynUser, 0, &nRead);
    if (status != asynSuccess) return status;
    if (nRead != 1) {
        epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize,
                                                               "Bad read size");
        return asynError;
    }
    tBuf = pdpvt->replyPacket.args[0];
    len = strftime(data, maxchars, "%F %T", localtime(&tBuf));
    if (len == 0) {
        epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize,
                                            "Target string buffer too small");
        return asynError;
    }
    *nTransferred = len;
    if (eomReason) {
        *eomReason = ASYN_EOM_END;
        if (len == maxchars) *eomReason |= ASYN_EOM_CNT;
    }
    return asynSuccess;
}
static asynOctet octetMethods = { NULL, octetRead };

/*
 * Create a new lower port and set up a link to it
 */
static asynStatus
setLink(portLink *link, drvPvt *pdpvt, const char *ext, const char *hostInfo, int priority)
{
    asynStatus status;

    link->portName = callocMustSucceed(1, strlen(pdpvt->portName)+strlen(ext)+1, "bcm");
    sprintf(link->portName, "%s%s", pdpvt->portName, ext);
    link->hostInfo = epicsStrDup(hostInfo);
    /* No autoconnect, No process EOS */
    drvAsynIPPortConfigure(link->portName, link->hostInfo, priority, 1, 1);
    status = pasynCommonSyncIO->connect(link->portName, -1,
                                       &link->pasynUserCommon, NULL);
    if (status != asynSuccess) {
        errlogPrintf("Can't set asynCommonSyncIO for port \"%s\".\n", link->portName);
        return asynError;
    }
    link->pasynUserOctet= pasynManager->createAsynUser(NULL, NULL);
    status = pasynManager->connectDevice(link->pasynUserOctet, link->portName, -1);
    if (status != asynSuccess) {
        errlogPrintf("Can't find asyn port \"%s\".\n", link->portName);
        return asynError;
    }
    link->poctet = pasynManager->findInterface(link->pasynUserOctet, asynOctetType, 0);
    if (link->poctet == NULL) {
        errlogPrintf("Can't find octet interface for \"%s\".\n", link->portName);
        return asynError;
    }
    link->pasynUserOctet->timeout = 5.0;
    return asynSuccess;
}

static void
bunchCurrentMonitorConfigure(
          const char *portName, const char *hostName, int priority,
          int firstBunchNumber, int bunchesPerTurn, int samplesPerPass,
          int evrTicksPerTurn, int interleaveStride, int evrTriggerCode,
          int evrInjectionCode, double evrTicksPerSecond)
{
    drvPvt *pdpvt;
    asynStandardInterfaces *pInterfaces;
    asynStatus status;
    char *host;
    int hostNameLen;

    /*
     * Set configuration parameters
     */
    pdpvt = (drvPvt *)callocMustSucceed(1, sizeof(drvPvt), portName);
    pdpvt->firstBunchNumber = firstBunchNumber;
    pdpvt->samplesPerPass = samplesPerPass;
    pdpvt->bunchesPerTurn = bunchesPerTurn;
    pdpvt->evrTicksPerTurn = evrTicksPerTurn;
    pdpvt->interleaveStride = interleaveStride;
    pdpvt->evrTriggerCode = evrTriggerCode;
    pdpvt->evrInjectionCode = evrInjectionCode;
    pdpvt->evr_nsPerTick = 1.0e9 / evrTicksPerSecond;
    if ((samplesPerPass < 10)
     || (samplesPerPass > (1<<17))
     || (interleaveStride < 1)
     || (interleaveStride >= samplesPerPass)) {
        printf("Invalid argument(s).\n");
        return;
    }

    if ((samplesPerPass % bunchesPerTurn) != 0) {
        printf("Warning -- Number of samples per turn is not a multiple of "
               "the number of bunches per turn\n");
    }

    /*
     * Set up local storage
     */
    pdpvt->portName = epicsStrDup(portName);
    if (priority == 0) priority = epicsThreadPriorityMedium;
    pdpvt->dataRaw = (epicsInt16 *)callocMustSucceed(pdpvt->samplesPerPass,
                                                sizeof(epicsInt16), portName);
    pdpvt->trigRaw = (epicsInt16 *)callocMustSucceed(pdpvt->samplesPerPass,
                                                sizeof(epicsInt16), portName);
    pdpvt->dataFiltered = (epicsFloat32 *)callocMustSucceed(pdpvt->samplesPerPass,
                                                sizeof(epicsFloat32), portName);
    pdpvt->trigFiltered = (epicsFloat32 *)callocMustSucceed(pdpvt->samplesPerPass,
                                                sizeof(epicsFloat32), portName);
    pdpvt->peakLocation = (epicsInt16*)callocMustSucceed(pdpvt->samplesPerPass,
                                                sizeof(epicsInt16), portName);
    pdpvt->bunchQ = (epicsFloat32*)callocMustSucceed(pdpvt->bunchesPerTurn,
                                                sizeof(epicsFloat32), portName);
    pdpvt->bunchQprev = (epicsFloat32*)callocMustSucceed(pdpvt->bunchesPerTurn,
                                                sizeof(epicsFloat32), portName);
    pdpvt->bunchQdelta = (epicsFloat32*)callocMustSucceed(pdpvt->bunchesPerTurn,
                                                sizeof(epicsFloat32), portName);
    pdpvt->pasynUser= pasynManager->createAsynUser(NULL, NULL);

    /*
     * Set up full information for connection to FPGA
     */
    if (strchr(hostName, ':') != NULL) {
        errlogPrintf("Host info must not specify port.\n");
        return;
    }
    hostNameLen = strlen(hostName);
    if (hostName[hostNameLen - 1] == '*') {
        hostNameLen--;
        errlogPrintf("Warning -- Broadcast designator ignored.\n");
    }
    host = (char *)callocMustSucceed(1, hostNameLen + 30, "bcmConf");
    sprintf(host, "%.*s:%d UDP", hostNameLen, hostName, HSD_PROTOCOL_UDP_PORT);

    /*
     * Create the port that we'll use to communicate with the FPGA
     */
    status = setLink(&pdpvt->cmdLink, pdpvt, "_CMD", host, priority);
    if (status != asynSuccess)
        return;

    /*
     * Create our port
     */
    status = pasynManager->registerPort(pdpvt->portName,
                                        ASYN_CANBLOCK|ASYN_MULTIDEVICE,
                                        1, priority, 0);
    if(status != asynSuccess) {
        errlogPrintf("registerPort failed\n");
        return;
    }

    /*
     * Register ASYN interfaes
     */
    pInterfaces = &pdpvt->asynInterfaces;
    pInterfaces->common.pinterface        = &commonMethods;
    pInterfaces->int32.pinterface         = &int32Methods;
    pInterfaces->uInt32Digital.pinterface = &uint32DigitalMethods;
    pInterfaces->float64.pinterface       = &float64Methods;
    pInterfaces->int16Array.pinterface    = &int16ArrayMethods;
    pInterfaces->int32Array.pinterface    = &int32ArrayMethods;
    pInterfaces->float32Array.pinterface  = &float32ArrayMethods;
    pInterfaces->float64Array.pinterface  = &float64ArrayMethods;
    pInterfaces->octet.pinterface         = &octetMethods;
    pInterfaces->int32CanInterrupt        = 1;
    pInterfaces->int16ArrayCanInterrupt   = 1;
    pInterfaces->float32ArrayCanInterrupt = 1;
    pInterfaces->float64CanInterrupt      = 1;
    status = pasynStandardInterfacesBase->initialize(pdpvt->portName,
                                                     pInterfaces,
                                                     pdpvt->pasynUser, pdpvt);
    if (status != asynSuccess) {
        errlogPrintf("Can't register interfaces: %s.\n",
                                                pdpvt->pasynUser->errorMessage);
        return;
    }
}

/*
 * IOC shell command registration
 */
static const iocshArg bcmConfigArg0 = { "port",iocshArgString};
static const iocshArg bcmConfigArg1 = { "host",iocshArgString};
static const iocshArg bcmConfigArg2 = { "priority",iocshArgInt};
static const iocshArg bcmConfigArg3 = { "firstBunch",iocshArgInt};
static const iocshArg bcmConfigArg4 = { "bunchesPerTurn",iocshArgInt};
static const iocshArg bcmConfigArg5 = { "samplesPerTurn",iocshArgInt};
static const iocshArg bcmConfigArg6 = { "evrTicksPerTurn",iocshArgInt};
static const iocshArg bcmConfigArg7 = { "interleaveStride",iocshArgInt};
static const iocshArg bcmConfigArg8 = { "triggerEventCode",iocshArgInt};
static const iocshArg bcmConfigArg9 = { "injectionEventCode",iocshArgInt};
static const iocshArg bcmConfigArg10= { "evrTicksPerSecond",iocshArgDouble};
static const iocshArg *bcmConfigArgs[] = {
                    &bcmConfigArg0, &bcmConfigArg1, &bcmConfigArg2,
                    &bcmConfigArg3, &bcmConfigArg4, &bcmConfigArg5,
                    &bcmConfigArg6, &bcmConfigArg7, &bcmConfigArg8,
                    &bcmConfigArg9, &bcmConfigArg10 };
static const iocshFuncDef bcmConfigFuncDef =
      {"bunchCurrentMonitorConfigure", 11, bcmConfigArgs};
static void bcmConfigCallFunc(const iocshArgBuf *args)
{
    bunchCurrentMonitorConfigure(args[0].sval, args[1].sval, args[2].ival,
              args[3].ival, args[4].ival, args[5].ival,
              args[6].ival, args[7].ival, args[8].ival,
              args[9].ival, args[10].dval);
}

static void
bunchCurrentMonitor_RegisterCommands(void)
{
    iocshRegister(&bcmConfigFuncDef,bcmConfigCallFunc);
}
epicsExportRegistrar(bunchCurrentMonitor_RegisterCommands);

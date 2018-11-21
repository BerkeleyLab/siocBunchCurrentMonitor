#
# Check for proper arrival of triggers and setting of time stamps
#

import epics
import argparse
import math
import sys
import time

parser = argparse.ArgumentParser( \
        description='Confirm that acquisition is occurring when it should.', \
        formatter_class=argparse.ArgumentDefaultsHelpFormatter, \
        epilog='If everything is working as it should the only output will\n' \
               'be a single line showing the final time stamp.')
parser.add_argument('-r', '--runtime', type=float, default=60, help='Length of time to run (seconds)')
parser.add_argument('-l', '--limit', type=float, default=200e-6, help='Report limit (seconds)')
parser.add_argument('-v', '--verbose', action='store_true', help='Show operations as they take place')

args = parser.parse_args()
if (args.runtime <= 1):
    sys.stderr.write('Run time too small.\n');
    sys.exit(1)

previous = 0
intervalInfo = [0, 0, 0, float('inf'), float('-inf')];

def checkTimestamp(pvname=None, timestamp=None, **kws):
    global args
    global previous
    global intervalInfo
    if (args.verbose):
        print '%s: %.16g' % (pvname, timestamp)
    if (previous != 0):
        diff = timestamp - previous
        if (diff != 0):
            intervalInfo[0] += 1;
            intervalInfo[1] += diff;
            intervalInfo[2] += diff * diff;
            if (diff < intervalInfo[3]):
                intervalInfo[3] = diff
            if (diff > intervalInfo[4]):
                intervalInfo[4] = diff
            mean = intervalInfo[1] / intervalInfo[0]
            if ((diff < (mean - args.limit)) or (diff > (mean + args.limit))):
                print '%s: %.6f  prev: %.6f  diff: %.6f' % (pvname, timestamp, previous, diff)
    previous = timestamp
    time.sleep(0.02) # Add some delay to confirm that client isn't supplying time stamps!

def pv(name):
    pv = epics.PV(name, form='time')
    if (pv == None):
        sys.stderr.write('Can\'t connect to "%s".\n' %(name))
        sys.exit(2)
    if (pv.get_ctrlvars() == None):
        sys.stderr.write('Can\'t read from "%s".\n' %(name))
        sys.exit(2)
    pv.add_callback(callback=checkTimestamp)
    return pv

pvADC = pv('SR1:BCM:ADC_WF')
pvSROC = pv('SR1:BCM:SROC_WF')
pvBunchQ = pv('SR1:BCM:BunchQ_WF')
pvBunchQ_SI = pv('SR1:BCM:BunchQ_SI')

time.sleep(args.runtime)

if (previous):
    ts = pvADC.timestamp
    sec = math.floor(ts)
    fs = math.floor(((ts - sec) * 10000) + 0.5)
    if (fs > 9999):
        fs = 0
        sec += 1
    tm = time.localtime(sec)
    tz = time.tzname[tm.tm_isdst]
    print 'Final ADC waveform timestamp: %4.4d-%2.2d-%2.2d %2.2d:%2.2d:%2.2d.%4.4d %s' % (tm.tm_year, tm.tm_mon, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, fs, tz)
    mean = intervalInfo[1] / intervalInfo[0]
    rms = math.sqrt((intervalInfo[2] / intervalInfo[0]) - mean * mean)
    print 'Acquisition interval (sec): %.6g  Min: %.6g  Max: %.6g  RMS: %.3g' % \
                                (mean, intervalInfo[3], intervalInfo[4], rms)
else:
    print 'No data!  Likely caused by timing system not providing trigger events.'

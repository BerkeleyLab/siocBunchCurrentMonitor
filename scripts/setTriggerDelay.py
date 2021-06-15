#!/usr/bin/env python3

#
# Set trigger delay based on cam bucket signal
#
from __future__ import print_function
from epics import PV
import argparse
import operator
import sys

# Set these to match your environment
SAMPLES_PER_BUCKET  = 80
BUCKETS_PER_TURN    = 328
FIRST_BUCKET_NUMBER = 1 # 0 or 1

parser = argparse.ArgumentParser(description='Set bunch current monitor trigger delay.', formatter_class=argparse.ArgumentDefaultsHelpFormatter)
parser.add_argument('-c', '--cam', type=int, default='308', help='Cam bucket number (must be bucket with highest charge!)')
parser.add_argument('-p', '--prefix', default='SR:BCM:', help='PV name prefix')
parser.add_argument('-u', '--update', action='store_true', help='Update with derived value')
parser.add_argument('-v', '--verbose', action='store_true', help='Show actions')
args = parser.parse_args()
if ((args.cam < FIRST_BUCKET_NUMBER) or \
    (args.cam >= FIRST_BUCKET_NUMBER + BUCKETS_PER_TURN)):
    print('Cam bucket argument %s out of range [%d..%d].' % \
     (args.cam,FIRST_BUCKET_NUMBER, FIRST_BUCKET_NUMBER + BUCKETS_PER_TURN - 1),
     file=sys.stderr)
    sys.exit(1)
ADC_LEN = SAMPLES_PER_BUCKET * BUCKETS_PER_TURN

def getPV(suffix):
    pvName = args.prefix + suffix
    pv = PV(pvName)
    if (args.verbose): print("Read %s" % (pvName))
    if (not pv):
        print('Can\'t connect to "%s".\n' % (pvName), file=sys.stderr)
        sys.exit(1)
    pv.get_ctrlvars()
    if (pv.severity != 0):
        print('Value of "%s" is questionable -- severity=%d.' % (pvName, pv.severity), file=sys.stderr)
        sys.exit(1)
    return pv
    
pvWF = getPV('ADC:Filtered')
adc = pvWF.value
if (len(adc) != ADC_LEN):
    print('Waveform length is %d samples -- expected %d.' % (len(adc), ADC_LEN), file=sys.stderr)
    sys.exit(1)
pvTriggerDelay = getPV('Trigger:Delay')
dly = pvTriggerDelay.value

# Find peak
max_index, max_value = max(enumerate(adc), key=operator.itemgetter(1))

# Find following zero crossing
final_index = -1
for i in range(1, SAMPLES_PER_BUCKET):
    check_index = (max_index + i) % ADC_LEN
    if (adc[check_index] < 0):
        final_index = check_index
        break
if (final_index < 0):
     print("Can't find zero crossing after sample %d!" % max_index, file=sys.stderr)
     sys.exit(1)

# Determine sample index, which if placed first, would make the
# bucket with the peak signal be the first (0 or 1) bucket.
first_index = (max_index - (SAMPLES_PER_BUCKET/4) + ADC_LEN) % ADC_LEN 

# Shift that to be the specified bucket number
delayChange = (first_index + ADC_LEN - \
              ((args.cam - FIRST_BUCKET_NUMBER) * SAMPLES_PER_BUCKET)) % ADC_LEN
newDelay = (dly + ADC_LEN - delayChange) % ADC_LEN
print('Trigger delay value %d' % (dly), end=" ")
if (delayChange == 0):
    if (args.update):
        print('already correct -- will not be updated.')
    else:
        print('already correct.')
elif (abs(delayChange) <= 2):
    print('should be %d -- close enough, no need to update.' % (newDelay))
else:
    print('%s be %d.' % ('will' if args.update else 'should', newDelay))
    if (args.update):
        if (pvTriggerDelay.put(newDelay, wait=True) != 1):
            print('Unable to write value to "%s".' % (pvTriggerDelay.pvname), file=sys.stderr)
            sys.exit(2)

#
# Show ratio between two buckets
#

from epics import PV
import argparse
import math
import sys
import time

parser = argparse.ArgumentParser(description='Show bunch current monitor bucket ratio.', formatter_class=argparse.ArgumentDefaultsHelpFormatter)
parser.add_argument('-i', '--interval', type=float,  default=3.0, help='Accuisition interval (seconds)')
args = parser.parse_args()

running = False
n = 0
psum = 0
psumsqd = 0
rsum = 0
rsumsqd = 0

def handleWaveform(value=None, **kws):
    global running, n, psum, psumsqd, rsum, rsumsqd
    if (running):
        n += 1
        p = value[66]
        psum += p
        psumsqd += p * p
        r = p / value[62]
        rsum += r
        rsumsqd += r * r

pv = PV('SR1:BCM:BunchQ_WF', callback=handleWaveform)
running = True
time.sleep(args.interval)
running = False
print 'Sample count: %d' % (n)
mean = psum / n
rms = math.sqrt(psumsqd / n - mean * mean)
print 'Peak mean: %g   Normalized RMS variation: %.3g%%' % (mean, 100 * rms / mean)
mean = rsum / n
rms = math.sqrt(rsumsqd / n - mean * mean)
print 'Ratio mean: %g   Normalized RMS variation: %.3g%%' % (mean, 100 * rms / mean)

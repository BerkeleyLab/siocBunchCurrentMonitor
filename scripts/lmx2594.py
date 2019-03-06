#!/usr/bin/env python

#
# Show/set LMX2594 registers
#
import argparse
import epics
import re
import sys
import time

parser = argparse.ArgumentParser(description='Show/set LMX2594 registers.', formatter_class=argparse.ArgumentDefaultsHelpFormatter)
parser.add_argument('-f', '--file', help='TI \'.tcs\' file containing values to set')
parser.add_argument('-p', '--prefix', default='SR1:BCM:', help='PV name prefix')
parser.add_argument('-r', '--referenceFrequency', type=float, default=0.0, help='PLL reference frequency')
parser.add_argument('-v', '--verbose', action='store_true', help='Verbose -- show all registers')
args = parser.parse_args()

def connectPV(suffix):
    name = args.prefix + 'RF_ADC_CLK_rbk'
    pv = epics.PV(args.prefix+suffix,  connection_timeout=5.0)
    pv.get_ctrlvars()
    if (pv.severity != 0):
        print >>sys.stderr, 'Value of "%s" is questionable -- severity=%d.' % (name, pv.severity)
        sys.exit(1)
    return pv

def getPV(pv):
    value = pv.get()
    pv.get_ctrlvars()
    if (pv.severity != 0):
        print >>sys.stderr, 'Value of "%s" is questionable -- severity=%d.' % (pv.pvname, pv.severity)
        sys.exit(1)
    return value

def putPV(pv, value):
    val = pv.put(value)
    pv.get_ctrlvars()
    if (pv.severity != 0):
        print >>sys.stderr, 'Cannot set "%s" -- severity=%d.' % (pv.pvname, pv.severity)
        sys.exit(1)

if (args.file != None):
    with open(args.file, 'r') as fin:
        i = 0
        regs = [0] * 113
        r = re.compile('VALUE[0-9]+=([0-9]+)')
        for line in fin:
            match = r.match(line)
            if (match):
                regs[i] = int(match.group(1))
                i += 1
        if (i != 113):
            print '%s does not contain the expected number of values.' % (args.file)
            sys.exit(1)
        try:
            putPV(connectPV('RF_ADC_CLK'), regs)
        except:
            print 'Unable to write %s' % (name)
                
pllRegPV = connectPV('RF_ADC_CLK_rbk')
pllRegPV_PROC = connectPV('RF_ADC_CLK_rbk' + '.PROC')
try:
    putPV(pllRegPV_PROC, 1)
    raw = getPV(pllRegPV)
    regs = [0] * 113
    for r in raw:
        i = r >> 16
        regs[i] = r & 0xFFFF
        if (args.verbose):
            print "%3d 0x%04X" % (i, regs[i])
    print "       rb_VCO_SEL: %d" % ((regs[110] >> 5) & 0x7)
    vTuneNames = ("Vtune Low", "Invalid", "Locked", "Vtune High")
    print "      rb_LD_VTUNE: %s" % (vTuneNames[(regs[110]  >> 9) & 0x3])
    print "   rb_VCO_CAPCTRL: %d" % (regs[111] & 0xFF);
    print "   rb_VCO_DACISET: %d" % (regs[112] & 0x1FF);
    pll_osc_2x = (regs[9] >> 12) & 0x1
    print "           OSC_2X: %d" % (pll_osc_2x)
    pll_mult = (regs[10] >> 7) & 0x1F
    print "             MULT: %d" % (pll_mult)
    pll_r = (regs[11] >> 4) & 0xFF
    print "            PLL_R: %d" % (pll_r)
    pll_r_pre = regs[12] & 0xFFF
    print "        PLL_R_PRE: %d" % (pll_r_pre)
    pll_n = ((regs[34] & 0x7) << 16) | regs[36]
    print "            PLL_N: %d" % (pll_n)
    pll_num = (regs[42] << 16) | regs[43]
    print "          PLL_NUM: %d" % (pll_num)
    pll_den = (regs[38] <<16 ) | regs[39]
    print "          PLL_DEN: %d" % (pll_den)
    chDiv = (  2,  4,  6,  8, 12, 16, 24, 32,
              48, 64, 72, 96,128,192,256,384,
             512,768,  0,  0,  0,  0,  0,  0,
               0,  0,  0,  0,  0,  0,  0,  0)
    pll_chdiv = chDiv[regs[75] >> 6 & 0x1F]
    print "            CHDIV: %d" % (pll_chdiv)
    pll_chdiv_div2 = (regs[31] >> 14) & 0x1
    print "       CHDIV_DIV2: %#x" % (pll_chdiv_div2)
    print "          OUTA_PD: %x" % ((regs[44] >> 6) & 0x1)
    print "          OUTB_PD: %x" % ((regs[44] >> 7) & 0x1)
    x = 1.0
    if pll_osc_2x == 1: x *= 2
    x /= pll_r_pre
    x /= pll_r
    if args.referenceFrequency != 0: print "     Freference = %.9g"%(args.referenceFrequency)
    Fpd = "" if args.referenceFrequency == 0 else "%.9g -- "%(args.referenceFrequency * x)
    print "Fphase_detector = %sFreference * %.9g" % (Fpd, x)
    x *= pll_n + (float(pll_num) / float(pll_den))
    Fvco = "" if args.referenceFrequency == 0 else "%.9g -- "%(args.referenceFrequency * x)
    print "           Fvco = %sFreference * %.9g" % (Fvco, x)
    x /= pll_chdiv
    Frf = "" if args.referenceFrequency == 0 else "%.9g -- "%(args.referenceFrequency * x)
    print  "            Frf = %sFreference * %.9gs" % (Frf, x)
except:
    print "Unable to get PLL register values: ", sys.exc_info()[0]

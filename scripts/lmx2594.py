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
parser.add_argument('-v', '--verbose', action='store_true', help='Verbose -- show raw register')
args = parser.parse_args()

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
            name = args.prefix + 'RF_ADC_CLK'
            pvWrite = epics.PV(name)
            pvWrite.put(regs)
            if (pvWrite.stat != 0): raise IOError
        except:
            print 'Unable to write %s' % (name)
                
try:
    name = args.prefix + 'RF_ADC_CLK_rbk'
    pvPROC = epics.PV(name + '.PROC')
    pvPROC.put(1)
    pv = epics.PV(name)
    raw = pv.get()
    if (pvPROC.status != 1) or (pv.status != 1): raise IOError
    regs = [0] * 113
    for r in raw:
        i = r >> 16
        regs[i] = r
        if (args.verbose):
            print "%3d 0x%06X" % (i, r)
    print "       rb_VCO_SEL: %d" % ((regs[110] >> 5) & 0x7)
    vTuneNames = ("Vtune Low", "Invalid", "Locked", "Vtune High")
    print "      rb_LD_VTUNE: %s" % (vTuneNames[(regs[110]  >> 9) & 0x3])
    print "   rb_VCO_CAPCTRL: %d" % (regs[111] & 0xFF);
    print "   rb_VCO_DACISET: %d" % (regs[112] & 0x1FF);
    print "           OSC_2X: %d" % ((regs[9] >> 12) & 0x1)
    print "             MULT: %d" % ((regs[10] >> 7) & 0x1F)
    print "            PLL_R: %d" % ((regs[11] >> 4) & 0xFF)
    print "        PLL_R_PRE: %d" % (regs[12] & 0xFFF)
    print "            PLL_N: %d" % (((regs[34]&0x7)<<16)|(regs[36]&0xFFFF))
    print "          PLL_NUM: %d" % (((regs[42]&0xFFFF)<<16)|(regs[43]&0xFFFF))
    print "          PLL_DEN: %d" % (((regs[38]&0xFFFF)<<16)|(regs[39]&0xFFFF))
    chDiv = (  2,  4,  6,  8, 12, 16, 24, 32,
              48, 64, 72, 96,128,192,256,384,
             512,768,  0,  0,  0,  0,  0,  0,
               0,  0,  0,  0,  0,  0,  0,  0)
    print "            CHDIV: %d" % (chDiv[regs[75] >> 6 & 0x1F])
    print "       CHDIV_DIV2: %#x" % ((regs[31] >> 14) & 0x1)
    print "          OUTA_PD: %x" % ((regs[44] >> 6) & 0x1)
    print "          OUTB_PD: %x" % ((regs[44] >> 7) & 0x1)
except:
    print 'Unable to read %s' % (name)

#!/bin/sh

case "$#" in
    0)  P="SR1:" ; R="BCM:" ;;
    1)  P="$1"   ; R="BCM:" ;;
    2)  P="$1"   ; R="$2"    ;;
    *)  echo "Usage: $0 [P [R]]" >&2 ; exit 1 ;;
esac

edm -eolc -x -m "P=$P,R=$R" BCM_Display_Wide.edl &

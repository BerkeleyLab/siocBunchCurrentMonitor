#!/bin/bash

add_info_tags()
{
    local -r REC_NAMES=($1)
    local -r FILE_DB=$2
    local -r AA_POLICY=$3

    for REC_NAME in ${REC_NAMES[@]}; do
        #delete info tag in the line for the record name $j
        sed -i "/^[^#]*record.*${REC_NAME}\s*\"/,/}/ {/^[^#]*info(archive.*$/d}" ${FILE_DB};
        #add info tag for the record name $j
        sed -i "/^[^#]*record.*${REC_NAME}\s*\"/,/}/ s/}/    info(archive,\"${AA_POLICY}\")\n}/g" ${FILE_DB};

        #Align Info Tag entry to the previous line indent
        sed -i -r "N;s/([^#]*)(field.*)\n[^#]*(info\(archive.*)/\1\2\n\1\3/;t;P;D" ${FILE_DB}
    done
}

FILE_DB="bunchCurrentMonitorSup.db"
echo "updating ${FILE_DB} with info Tag"

cd ../../db
#get record name
REC_NAMES=("PL:temp PS:temp U68:temp U70:temp U74:temp U75:temp U53:temp U55:temp U57:temp")
#get archiving policy
AA_POLICY="VerySlow"

add_info_tags "${REC_NAMES[@]}" "$FILE_DB" "$AA_POLICY"

#get record name
REC_NAMES=("ADC_AXI_CLK")
#get archiving policy
AA_POLICY="SlowControlled"

add_info_tags "${REC_NAMES[@]}" "$FILE_DB" "$AA_POLICY"

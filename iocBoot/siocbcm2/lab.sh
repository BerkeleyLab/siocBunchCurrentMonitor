#!/bin/sh

BCM_ADDRESS="${BCM_ADDRESS=192.168.1.136}"
case "$#" in
    1)  BCM_ADDRESS="$1" ;;
    *)
esac
export BCM_ADDRESS
export BCM_AUTOSAVE_PATH="\$(TOP)/autosave"
./st.cmd
#!/bin/sh

#ifndef _BUNCH_CURRENT_MONITOR_PROTOCOL_
#define _BUNCH_CURRENT_MONITOR_PROTOCOL_

#include <stdint.h>

#define BCM_PROTOCOL_UDP_PORT        50005
#define BCM_PROTOCOL_MAGIC           0xBD008423
#define BCM_PROTOCOL_MAGIC_SWAPPED   0x238400BD
#define BCM_PROTOCOL_ARG_CAPACITY    350

struct bcmPacket {
    uint32_t    magic;
    uint32_t    nonce;
    uint32_t    command;
    uint32_t    args[BCM_PROTOCOL_ARG_CAPACITY];
};

#define BCM_PROTOCOL_SIZE_TO_ARG_COUNT(s) (BCM_PROTOCOL_ARG_CAPACITY - \
                    ((sizeof(struct bcmPacket)-(s))/sizeof(uint32_t)))
#define BCM_PROTOCOL_ARG_COUNT_TO_SIZE(a) (sizeof(struct bcmPacket) - \
                        ((BCM_PROTOCOL_ARG_CAPACITY - (a)) * sizeof(uint32_t)))
#define BCM_PROTOCOL_ARG_COUNT_TO_U32_COUNT(a) \
                    ((sizeof(struct bcmPacket) / sizeof(uint32_t)) - \
                                            (BCM_PROTOCOL_ARG_CAPACITY - (a)))
#define BCM_PROTOCOL_U32_COUNT_TO_ARG_COUNT(u) (BCM_PROTOCOL_ARG_CAPACITY - \
                    (((sizeof(struct bcmPacket)/sizeof(uint32_t)))-(u)))

#define BCM_PROTOCOL_CMD_MASK_HI             0xF000
#define BCM_PROTOCOL_CMD_MASK_LO             0x0F00
#define BCM_PROTOCOL_CMD_SHIFT_LO            8
#define BCM_PROTOCOL_CMD_MASK_IDX            0x00FF

#define BCM_PROTOCOL_CMD_HI_LONGIN           0x0000
# define BCM_PROTOCOL_CMD_LONGIN_IDX_FIRMWARE_BUILD_DATE 0x00
# define BCM_PROTOCOL_CMD_LONGIN_IDX_SOFTWARE_BUILD_DATE 0x01
# define BCM_PROTOCOL_CMD_LONGIN_IDX_LMX2594_STATUS      0x02

#define BCM_PROTOCOL_CMD_HI_LONGOUT          0x1000
# define BCM_PROTOCOL_CMD_LONGOUT_LO_GENERIC         0x0000
# define BCM_PROTOCOL_CMD_LONGOUT_CLEAR_POWERUP_STATUS   0x00
# define BCM_PROTOCOL_CMD_LONGOUT_ACQUISITION_SIZE       0x01
# define BCM_PROTOCOL_CMD_LONGOUT_PASS_COUNT             0x02
# define BCM_PROTOCOL_CMD_LONGOUT_LO_SET_ACQ_MUX     0x0100

#define BCM_PROTOCOL_CMD_HI_SYSMON           0x2000
# define BCM_PROTOCOL_CMD_SYSMON_LO_INT32       0x0000
# define BCM_PROTOCOL_CMD_SYSMON_LO_UINT16_LO   0x0100
# define BCM_PROTOCOL_CMD_SYSMON_LO_UINT16_HI   0x0200
# define BCM_PROTOCOL_CMD_SYSMON_LO_INT16_LO    0x0300
# define BCM_PROTOCOL_CMD_SYSMON_LO_INT16_HI    0x0400

#define BCM_PROTOCOL_CMD_HI_WAVEFORM         0x3000

#define BCM_PROTOCOL_ACQ_FOLLOWS_INJECTION  0x80000000
#define BCM_PROTOCOL_ACQ_SOFTWARE_TRIGGER   0x40000000

#endif /* _BUNCH_CURRENT_MONITOR_PROTOCOL_ */

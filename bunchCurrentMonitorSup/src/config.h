/*
 * Site-specific configuration values
 * FIXME: Should these come from bcmConfigure IOC shell command?
 */

/*
 * Number assigned to first bunch (0 or 1)
 */
#define CFG_FIRST_BUNCH_NUMBER  1

/*
 * Data acquisition
 */
#define CFG_BUNCHES_PER_TURN            328
#define CFG_EVR_CLOCKS_PER_TURN         (328 / 4)
#define CFG_SAMPLES_PER_PASS            (328 * 80)
#define CFG_INTERLEAVE_STRIDE           21

/*
 * Trigger events
 */
#define CFG_EVENT_TRIGGER   70  /* Post-extraction, continuous */
#define CFG_EVENT_INJECTION 68  /* Post-extraction, only on real injection */

/*
 * Nominal EVR tick interval
 */
#define CFG_NOMINAL_EVR_TICKS_PER_SECOND    (499.64e6 / 4)

/* Falcon: POCSAG on the VFO. A VFO on a memory channel of the list named
 * POCSAG receives pages through the BK4829's own FSK modem (1200 Bd): they go
 * to the POCSAG journal (app/pocsaglog.h), with a double beep and an envelope
 * in the status line until the history's POCSAG page is shown. Also the scan
 * of the list POCSAG (long *): it hands a memory it stops on over to the VFO's
 * reception. */
#ifndef APP_PAGER_H
#define APP_PAGER_H

#include <stdbool.h>
#include <stdint.h>

/* The decoder's page lives in Spectre's band table (app/spectrum.c), which no
 * VFO scan (ML WATCH included) loads or reads: ML WATCH's tables survive a page. */
#define PAGER_SCRATCH_SIZE 720u
#define PAGER_FLOORS 25u /* memories of the list POCSAG the scan watches (its tour: 2.4 ms a memory) */

struct VFO_Info_t;

#ifdef ENABLE_FALCON_MESSAGES
extern bool gPagerUnread; /* a page not seen yet: the status line's envelope, the green LED's flash */

uint16_t PAGER_Setup(void);     /* RADIO_SetupRegisters: the interrupts the pager adds to REG_3F */
void PAGER_Irq(uint16_t flags); /* CheckRadioInterrupts: REG_02's flags */
void PAGER_Tick(void);          /* every 10 ms timeslice */
void PAGER_Stop(void);          /* before TX, Spectre or an app: the page in progress written, modem off */
void PAGER_Reset(void);         /* after an app: its state may have been overwritten */
bool PAGER_Wanted(void);        /* the VFO being received is a POCSAG channel: its modem set up */
bool PAGER_Busy(void);          /* a page may be coming: no screen drawing at all */
bool PAGER_Awake(void);         /* a POCSAG VFO is watched: no battery save */
void PAGER_LedPage(void);       /* the MESSAGES page (LEDs otherwise off): the unread flash */
bool PAGER_Memory(uint16_t channel); /* a memory of the list POCSAG */
bool PAGER_Channel(const struct VFO_Info_t *v); /* an FM memory channel of the list POCSAG */
void PAGER_HandOff(void);        /* the POCSAG scan left on a memory (gRxVfo): received as on a VFO */
bool PAGER_HandedOff(void);     /* meanwhile: no scan started (ML WATCH, the POCSAG scan again) */
bool PAGER_FloorReset(void);    /* a scan starts: the POCSAG memories' noise learnt again (kept after a handoff: false) */
bool PAGER_Carrier(uint16_t channel, uint16_t rssi); /* POCSAG scan: a carrier on that memory */
void PAGER_Voiced(void);        /* the voice set-up written again (squelch opening): data again at the next tick */
void PAGER_AfYield(bool yield); /* the battery read borrows the ADC from the rate finder, then gives it back */
#else
#define gPagerUnread    false
#define PAGER_Setup()   0u
#define PAGER_Irq(f)    ((void)(f))
#define PAGER_Tick()    ((void)0)
#define PAGER_Stop()    ((void)0)
#define PAGER_Reset()   ((void)0)
#define PAGER_Wanted()  false
#define PAGER_Busy()    false
#define PAGER_Awake()   false
#define PAGER_LedPage() ((void)0)
#define PAGER_Memory(c)  ((void)(c), false)
#define PAGER_Channel(v) ((void)(v), false)
#define PAGER_HandOff()   ((void)0)
#define PAGER_HandedOff() false
#define PAGER_FloorReset() false
#define PAGER_Carrier(c, r) ((void)(c), (void)(r), false)
#define PAGER_Voiced() ((void)0)
#define PAGER_AfYield(y) ((void)(y))
#endif

#endif

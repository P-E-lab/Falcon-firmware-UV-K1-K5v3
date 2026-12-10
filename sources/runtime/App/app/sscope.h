#ifndef APP_SSCOPE_H
#define APP_SSCOPE_H

#include <stdbool.h>
#include <stdint.h>

extern bool gSingleScope; /* RX mode SGL SCOPE: RX_MODE_SIMPLE plus the scope */

void SSCOPE_Reset(void);
void SSCOPE_Tick(void);       /* each 10 ms timeslice, after the radio's interrupts */
bool SSCOPE_Stepping(void);     /* tuned on a scope point: the chip's interrupts are not the VFO's */
void SSCOPE_StepNative(void);   /* scope module */
void SSCOPE_IdleNative(void);   /* scope module */
void SSCOPE_ScreenNative(void); /* scope module */
void SSCOPE_FrameNative(void);  /* scope module: each frame of the SSW screen (UI_DisplayMain) */

#endif

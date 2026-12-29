
#include "app/app.h"
#include "functions.h"
#include "misc.h"
#include "settings.h"
#include "ui/inputbox.h"
#include "ui/ui.h"

void COMMON_KeypadLockToggle()
{

    if (gScreenToDisplay != DISPLAY_MENU &&
        gCurrentFunction != FUNCTION_TRANSMIT) { // toggle the keyboad lock


        gEeprom.KEY_LOCK = !gEeprom.KEY_LOCK;

        gRequestSaveSettings = true;
    }
}

void COMMON_SwitchVFOs()
{
    // Full Watch: A -> B -> priorities, without a VFO reload (GOGUFW 5.1.0).
    if (!APP_FullWatchSelectNext()) {
        gEeprom.TX_VFO ^= 1;
        gFlagReconfigureVfos = true;
    }

    if (gInputBoxIndex > 0) {
        gInputBoxIndex = 0;
    }

    gRequestSaveSettings = 1;
    gRequestDisplayScreen = DISPLAY_MAIN;
}

void COMMON_SwitchVFOMode()
{
    if (gInputBoxIndex > 0) {
        gInputBoxIndex = 0;
    }

    if (IS_MR_CHANNEL(gTxVfo->CHANNEL_SAVE)) { // swap to frequency mode
        gEeprom.ScreenChannel[gEeprom.TX_VFO] = FREQ_CHANNEL;
        gRequestSaveVFO = true;
        gVfoConfigureMode = VFO_CONFIGURE_RELOAD;
        return;
    }

    uint16_t Channel = RADIO_FindNextChannel(gEeprom.MrChannel[gEeprom.TX_VFO], 1, false, gEeprom.TX_VFO);
    if (Channel != 0xFFFF) { // swap to channel mode
        gEeprom.ScreenChannel[gEeprom.TX_VFO] = Channel;
        gRequestSaveVFO = true;
        gVfoConfigureMode = VFO_CONFIGURE_RELOAD;
        return;
    }
}
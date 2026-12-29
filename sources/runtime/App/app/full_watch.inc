/* H4WHN 6.1.0 Full Watch cycle/promotion. Loading uses Sonic's shared
 * channel decoder; standalone scan modes keep their existing engine. */
/* In the app scratch (the app stack may overwrite it): app_launch drops Full Watch first, and
 * FullWatchInitialize reloads these from flash at the next cycle. */
static VFO_Info_t gFullWatchPriorityVfo[4] __attribute__((section(".app_scratch_low"), aligned(4)));
static VFO_Info_t *gFullWatchForegroundVfo;
static VFO_Info_t *gFullWatchBackgroundVfo[4];
static uint8_t gFullWatchCurrentBackground = 0xFFu;
static uint8_t gFullWatchBackgroundCount;
static uint8_t gFullWatchSequenceIndex = 0xFFu;
/* Priority shown in place of the TX VFO, chosen by the VFO switch (GOGUFW 5.1.0): 0xFF for A/B.
 * Kept across a reset, so a VFO reload keeps it while that priority stays in the list. */
static uint8_t gFullWatchSelected = 0xFFu;
static uint8_t gFullWatchPriorityMask; // priorities loaded by the last FullWatchInitialize

void APP_FullWatchReset(void)
{
    gFullWatchForegroundVfo = NULL;
    gFullWatchCurrentBackground = 0xFFu;
    gFullWatchBackgroundCount = 0;
    gFullWatchSequenceIndex = 0xFFu;
}

static VFO_Info_t *FullWatchLoadPriority(uint8_t priority, uint16_t channel)
{
    VFO_Info_t *vfo = &gFullWatchPriorityVfo[priority];
    const uint32_t frequency = SETTINGS_FetchChannelFrequency(channel);
    if (frequency < frequencyBandTable[0].lower || frequency >= 130000000u)
        return NULL;
    RADIO_InitInfo(vfo, channel, frequency);
    RADIO_LoadChannel(vfo, channel, 0, VFO_CONFIGURE_RELOAD);
    return vfo;
}

static uint8_t FullWatchReplacementVfo(void)
{
    return gEeprom.TX_VFO;
}

static void FullWatchInitialize(void)
{
    if (gFullWatchForegroundVfo != NULL)
        return;

    VFO_Info_t *const replacement = &gEeprom.VfoInfo[FullWatchReplacementVfo()];
    gFullWatchForegroundVfo = replacement;
    gFullWatchBackgroundCount = 0;
    gFullWatchPriorityMask = 0;

    for (uint8_t priority = 0; priority < 4; priority++) {
        const uint16_t channel = gEeprom.SCANLIST_PRIORITY_CH[priority];
        bool duplicate = false;
        for (uint8_t i = 0; i < priority; ++i)
            if (channel == gEeprom.SCANLIST_PRIORITY_CH[i])
                duplicate = true;
        if (!IS_MR_CHANNEL(channel) || channel >= MR_CHANNELS_MAX - MAX_BANDS)
            continue;

        const ChannelAttributes_t *attributes = MR_GetChannelAttributes(channel);
        if (attributes == NULL || attributes->band > BAND7_470MHz || duplicate)
            continue;

        VFO_Info_t *vfo = FullWatchLoadPriority(priority, channel);
        if (vfo == NULL)
            continue;
        gFullWatchPriorityMask |= 1u << priority;
        // The selected priority takes the TX VFO's place, which watches in its slot.
        if (priority == gFullWatchSelected) {
            gFullWatchForegroundVfo = vfo;
            vfo = replacement;
        }
        gFullWatchBackgroundVfo[gFullWatchBackgroundCount++] = vfo;
    }
    if (gFullWatchForegroundVfo == replacement)
        gFullWatchSelected = 0xFFu;
}

/* POCSAG on one VFO only, with three priorities or more (a cycle of 600 ms or more, longer than
 * the 545 ms in which a visit must start for the modem to catch a page's first sync, after its
 * 480 ms preamble: app/pager.c): that VFO gets a second visit per cycle, right after the other
 * VFO, so that its visits are at most three positions apart. The position of that visit in the
 * cycle, 0xFF without it. */
static uint8_t FullWatchPocsagVisit(uint8_t vfoBIndex)
{
    if (gFullWatchBackgroundCount < 3u)
        return 0xFFu;
    const uint8_t replacementVfo = FullWatchReplacementVfo();
    const bool a = PAGER_Channel(replacementVfo == 0 ? gFullWatchForegroundVfo : &gEeprom.VfoInfo[0]);
    const bool b = PAGER_Channel(replacementVfo == 1 ? gFullWatchForegroundVfo : &gEeprom.VfoInfo[1]);
    return a == b ? 0xFFu : b ? 1u : vfoBIndex + 1u;
}

static void FullWatchAlternate(void)
{
    FullWatchInitialize();
    const uint8_t vfoBIndex = 1u + (gFullWatchBackgroundCount + 1u) / 2u;
    const uint8_t extra = FullWatchPocsagVisit(vfoBIndex);
    const uint8_t count = 2u + gFullWatchBackgroundCount + (extra != 0xFFu);
    const uint8_t replacementVfo = FullWatchReplacementVfo();

    if (gFullWatchSequenceIndex >= count) {
        const bool onVfoB =
            gRxVfo == &gEeprom.VfoInfo[1] || (gRxVfo == gFullWatchForegroundVfo && replacementVfo == 1);
        gFullWatchSequenceIndex = onVfoB ? vfoBIndex + (extra <= vfoBIndex) : 0;
    }

    if (++gFullWatchSequenceIndex >= count)
        gFullWatchSequenceIndex = 0;

    // The position in the cycle without the second POCSAG visit.
    uint8_t index = gFullWatchSequenceIndex;
    if (extra != 0xFFu) {
        if (index == extra)
            index = extra == 1u ? vfoBIndex : 0;
        else if (index > extra)
            index--;
    }

    if (index == 0 || index == vfoBIndex) {
        gEeprom.RX_VFO = index == 0 ? 0 : 1;
        gRxVfo =
            gEeprom.RX_VFO == replacementVfo ? gFullWatchForegroundVfo : &gEeprom.VfoInfo[gEeprom.RX_VFO];
        gFullWatchCurrentBackground = 0xFFu;
        return;
    }

    const uint8_t background = index - 1u - (index > vfoBIndex);
    gEeprom.RX_VFO = replacementVfo;
    gRxVfo = gFullWatchBackgroundVfo[background];
    gFullWatchCurrentBackground = background;
}

VFO_Info_t *APP_GetFullWatchDisplayVfo(uint8_t vfo)
{
    if (gEeprom.RX_MODE == RX_MODE_ML)
        return APP_GetMLWatchDisplayVfo(vfo);
    const uint8_t replacementVfo = FullWatchReplacementVfo();

    if (gEeprom.RX_MODE != RX_MODE_FULL || vfo != replacementVfo ||
        gFullWatchForegroundVfo == &gEeprom.VfoInfo[replacementVfo])
        return NULL;

    return gFullWatchForegroundVfo;
}

VFO_Info_t *const *APP_GetFullWatchBackgroundVfos(uint8_t *count)
{
    FullWatchInitialize();
    *count = gFullWatchBackgroundCount;
    return gFullWatchBackgroundVfo;
}

static void FullWatchPromoteCurrentBackground(void)
{
    if (gEeprom.RX_MODE != RX_MODE_FULL || gFullWatchForegroundVfo == NULL ||
        gRxReceptionMode == RX_MODE_NONE || gCssBackgroundScan ||
        gFullWatchCurrentBackground >= gFullWatchBackgroundCount)
        return;

    const uint8_t background = gFullWatchCurrentBackground;
    VFO_Info_t *displaced = gFullWatchForegroundVfo;
    gFullWatchForegroundVfo = gFullWatchBackgroundVfo[background];
    gFullWatchBackgroundVfo[background] = displaced;
    gFullWatchCurrentBackground = 0xFFu;
    gEeprom.RX_VFO = FullWatchReplacementVfo();
    gRxVfo = gFullWatchForegroundVfo;
    gUpdateDisplay = true;
    gUpdateStatus = true;
}

/* VFO switch in Full Watch (GOGUFW 5.1.0): A -> B -> each priority -> A. A priority is shown and
 * received in place of the last A/B, which keeps being watched in the priority's slot. */
// In the misc module: it runs only on the VFO switch key.
NATIVE_CODE(misc) static void FullWatchSelectNext_N(void)
{
    FullWatchInitialize();
    // Positions: 0 A, 1 B, 2 + n priority n; the shown one after a promotion counts.
    uint8_t pos = gEeprom.TX_VFO;
    for (uint8_t i = 0; i < 4u; i++)
        if (gFullWatchForegroundVfo == &gFullWatchPriorityVfo[i])
            pos = i + 2u;
    do
        pos = pos >= 5u ? 0u : pos + 1u;
    while (pos >= 2u && !(gFullWatchPriorityMask & (1u << (pos - 2u))));
    gFullWatchSelected = 0xFFu;
    if (pos < 2u)
        gEeprom.TX_VFO = pos;
    else
        gFullWatchSelected = pos - 2u;
    APP_FullWatchReset();
    FullWatchInitialize();
    gEeprom.RX_VFO = gEeprom.TX_VFO;
    gTxVfo = &gEeprom.VfoInfo[gEeprom.TX_VFO];
    gCurrentVfo = gRxVfo = gFullWatchForegroundVfo;
    gRxVfoIsActive = false;
    gRxReceptionMode = RX_MODE_NONE;
    gDualVfoSchedule = false;
    gDualVfoCountdown_10ms = FULL_WATCH_DWELL_10MS;
    RADIO_SetupRegisters(true);
}
bool APP_FullWatchSelectNext(void)
{
    if (gEeprom.RX_MODE != RX_MODE_FULL || !APP_NativeBegin(NATIVE_MISC))
        return false;
    FullWatchSelectNext_N();
    APP_NativeEnd();
    return true;
}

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

    gFullWatchForegroundVfo = &gEeprom.VfoInfo[FullWatchReplacementVfo()];
    gFullWatchBackgroundCount = 0;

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
        if (vfo != NULL)
            gFullWatchBackgroundVfo[gFullWatchBackgroundCount++] = vfo;
    }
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

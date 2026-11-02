/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#ifndef OPLUS_SPEAKER_CONFIG_H
#define OPLUS_SPEAKER_CONFIG_H

#include <cstdint>
#include <map>
#include <utility>
#include <vector>

struct str_parms;
class Stream;

// Per amplifier gain for a supply voltage threshold, from <pa_vdd_gain_mapping>.
struct OplusVddGain {
    std::vector<int> limiter;
    std::vector<int> gain;
};

/*
 * resourcemanager.xml configuration of the oplus speaker protection.
 *
 * It lives in libar-pal, which parses it, and is used by the speaker device
 * and session plugins.
 */
class OplusSpeakerConfig
{
public:
    enum SpeakerId {
        SPEAKER_ID_TFA98XX = 1,
        SPEAKER_ID_AWINIC = 3,
        SPEAKER_ID_SIA = 4,
    };

    enum SpeakerType {
        SPEAKER_TYPE_ANALOG = 0,
        SPEAKER_TYPE_SMART_PA = 1,
    };

    static OplusSpeakerConfig &get();

    // config_params keys.
    void setConfigParams(struct str_parms *parms, char *value, int len);
    // <smartpa_gain_mapping> entries.
    void addBatteryGainLevel(const char **attr);
    // <pa_vdd_gain_mapping> entries.
    void addVddGain(const char **attr);
    // Value of the speaker scene calibration key for the stream.
    int getSpeakerScene(Stream *stream) const;

    // Stock defaults to a TFA98xx smart PA.
    int speakerId = SPEAKER_ID_TFA98XX;
    bool speakerIdSet = false;
    int speakerType = SPEAKER_TYPE_SMART_PA;
    bool voipCkvSupport = false;
    bool lowBatteryGainSupport = false;
    std::vector<std::pair<int, int>> batteryGainLevels;
    std::map<int, OplusVddGain> vddGains;

    // Stock defaults to the legacy payload and to a single speaker.
    bool siaLegacyFormat = true;
    bool siaNewAlgo = false;
    uint32_t siaCaliChannelCount = 0;
    uint32_t speakerCount = 1;

private:
    OplusSpeakerConfig() = default;
};

#endif

/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#define LOG_TAG "PAL: OplusSpeakerConfig"

#include "OplusSpeakerConfig.h"

#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>

#include <cutils/str_parms.h>

#include "PalCommon.h"
#include "Stream.h"

#define KEY_SPEAKER_ID "oplus_speaker_id"
#define KEY_SPEAKER_TYPE "oplus_speaker_type"
#define KEY_SPEAKER_VOIP_CKV "speaker_voip_ckv"
#define KEY_LOW_BATTERY_GAIN "lowbattery_speaker_profile_support"
#define KEY_SIPA_ALGO_VERSION "sipa_algo_version"
#define KEY_SIPA_CAL_CH_NUMBER "sipa_cal_ch_number"
#define KEY_SPEAKER_COUNT "oplus_spk_count"

#define SIPA_NEW_ALGO_VERSION 3.5

// Values of the speaker scene calibration key.
#define SPEAKER_SCENE_DEFAULT 0
#define SPEAKER_SCENE_VOICE 3
#define SPEAKER_SCENE_VOIP 5

OplusSpeakerConfig &OplusSpeakerConfig::get()
{
    static OplusSpeakerConfig config;
    return config;
}

void OplusSpeakerConfig::setConfigParams(struct str_parms *parms, char *value, int len)
{
    if (str_parms_get_str(parms, KEY_SPEAKER_ID, value, len) >= 0) {
        int id = atoi(value);
        if (id == SPEAKER_ID_TFA98XX || id == SPEAKER_ID_AWINIC || id == SPEAKER_ID_SIA) {
            speakerId = id;
            speakerIdSet = true;
        } else {
            PAL_ERR(LOG_TAG, "Unsupported %s %s", KEY_SPEAKER_ID, value);
        }
        str_parms_del(parms, KEY_SPEAKER_ID);
    }

    if (str_parms_get_str(parms, KEY_SPEAKER_TYPE, value, len) >= 0) {
        speakerType = atoi(value) == SPEAKER_TYPE_ANALOG ? SPEAKER_TYPE_ANALOG
                                                          : SPEAKER_TYPE_SMART_PA;
        str_parms_del(parms, KEY_SPEAKER_TYPE);
    }

    if (str_parms_get_str(parms, KEY_SPEAKER_VOIP_CKV, value, len) >= 0) {
        voipCkvSupport = !strncmp(value, "true", sizeof("true"));
        str_parms_del(parms, KEY_SPEAKER_VOIP_CKV);
    }

    if (str_parms_get_str(parms, KEY_LOW_BATTERY_GAIN, value, len) >= 0) {
        lowBatteryGainSupport = !strncmp(value, "true", sizeof("true"));
        str_parms_del(parms, KEY_LOW_BATTERY_GAIN);
    }

    if (str_parms_get_str(parms, KEY_SIPA_ALGO_VERSION, value, len) >= 0) {
        const char *number = strpbrk(value, "0123456789");
        siaNewAlgo = number && strtod(number, nullptr) > SIPA_NEW_ALGO_VERSION;
        siaLegacyFormat = !strncmp(value, "v2", sizeof("v2"));
        str_parms_del(parms, KEY_SIPA_ALGO_VERSION);
    }

    if (str_parms_get_str(parms, KEY_SIPA_CAL_CH_NUMBER, value, len) >= 0) {
        siaCaliChannelCount = atoi(value);
        str_parms_del(parms, KEY_SIPA_CAL_CH_NUMBER);
    }

    if (str_parms_get_str(parms, KEY_SPEAKER_COUNT, value, len) >= 0) {
        int count = atoi(value);
        if (count > 0)
            speakerCount = count;
        // Other parts of the HAL may use it too.
    }
}

void OplusSpeakerConfig::addBatteryGainLevel(const char **attr)
{
    int battery = -1, level = -1;

    for (int i = 0; attr[i] && attr[i + 1]; i += 2) {
        if (!strcmp(attr[i], "battery"))
            battery = atoi(attr[i + 1]);
        else if (!strcmp(attr[i], "level"))
            level = atoi(attr[i + 1]);
    }

    if (battery < 0 || level < 0) {
        PAL_ERR(LOG_TAG, "Invalid bat_to_dblvl_map entry");
        return;
    }
    batteryGainLevels.emplace_back(battery, level);
}

static std::vector<int> parseIntList(const char *list)
{
    std::vector<int> values;
    std::stringstream ss(list);
    std::string item;

    while (std::getline(ss, item, ','))
        values.push_back(atoi(item.c_str()));
    return values;
}

void OplusSpeakerConfig::addVddGain(const char **attr)
{
    OplusVddGain gain;
    int threshold = -1;

    for (int i = 0; attr[i] && attr[i + 1]; i += 2) {
        if (!strcmp(attr[i], "vdd_threshold"))
            threshold = atoi(attr[i + 1]);
        else if (!strcmp(attr[i], "cmd") || !strcmp(attr[i], "limiter"))
            gain.limiter = parseIntList(attr[i + 1]);
        else if (!strcmp(attr[i], "gain"))
            gain.gain = parseIntList(attr[i + 1]);
    }

    if (threshold < 0) {
        PAL_ERR(LOG_TAG, "Invalid vdd_to_gain_map entry");
        return;
    }
    vddGains[threshold] = gain;
}

int OplusSpeakerConfig::getSpeakerScene(Stream *stream) const
{
    struct pal_stream_attributes sAttr = {};

    if (!stream || stream->getStreamAttributes(&sAttr))
        return SPEAKER_SCENE_DEFAULT;

    switch (sAttr.type) {
        case PAL_STREAM_VOICE_CALL:
            return SPEAKER_SCENE_VOICE;
        case PAL_STREAM_VOIP_RX:
            return voipCkvSupport ? SPEAKER_SCENE_VOIP : SPEAKER_SCENE_VOICE;
        default:
            return SPEAKER_SCENE_DEFAULT;
    }
}

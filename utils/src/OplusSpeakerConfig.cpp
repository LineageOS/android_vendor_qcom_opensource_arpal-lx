/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#define LOG_TAG "PAL: OplusSpeakerConfig"

#include "OplusSpeakerConfig.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>

#include <cutils/str_parms.h>

#include "PalCommon.h"

#define KEY_SPEAKER_ID "oplus_speaker_id"
#define KEY_SPEAKER_TYPE "oplus_speaker_type"
#define KEY_SPEAKER_VOIP_CKV "speaker_voip_ckv"
#define KEY_SPEAKER_RINGTONE_CKV "speaker_ringtone_ckv"
#define KEY_SPEAKER_CKV_EXTN "speaker_ckv_extn"
#define KEY_LOW_BATTERY_GAIN "lowbattery_speaker_profile_support"
#define KEY_SIPA_ALGO_VERSION "sipa_algo_version"
#define KEY_SIPA_CAL_CH_NUMBER "sipa_cal_ch_number"
#define KEY_SPEAKER_COUNT "oplus_spk_count"

#define SIPA_NEW_ALGO_VERSION 3.5

#define SPEAKER_CKV_EXTN_RINGTONE (1 << 0)
#define SPEAKER_CKV_EXTN_VOIP (1 << 1)

// Values of the speaker scene calibration key.
#define SPEAKER_SCENE_NONE -1
#define SPEAKER_SCENE_DEFAULT 0
#define SPEAKER_SCENE_VOICE 3
#define SPEAKER_SCENE_RINGTONE 4
#define SPEAKER_SCENE_VOIP 5

#define AUDIO_MODE_UNKNOWN -1
#define AUDIO_MODE_RINGTONE 1
#define AUDIO_MODE_IN_CALL 2
#define AUDIO_MODE_IN_COMMUNICATION 3

static bool isEnabled(const char *value)
{
    return !strcmp(value, "true") || !strcmp(value, "yes");
}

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
        voipCkvSupport = isEnabled(value);
        str_parms_del(parms, KEY_SPEAKER_VOIP_CKV);
    }

    if (str_parms_get_str(parms, KEY_SPEAKER_RINGTONE_CKV, value, len) >= 0) {
        ringtoneCkvSupport = isEnabled(value);
        str_parms_del(parms, KEY_SPEAKER_RINGTONE_CKV);
    }

    if (str_parms_get_str(parms, KEY_SPEAKER_CKV_EXTN, value, len) >= 0) {
        const int extn = atoi(value);
        if (extn & SPEAKER_CKV_EXTN_RINGTONE)
            ringtoneCkvSupport = true;
        if (extn & SPEAKER_CKV_EXTN_VOIP)
            voipCkvSupport = true;
        str_parms_del(parms, KEY_SPEAKER_CKV_EXTN);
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

int OplusSpeakerConfig::setParameter(uint32_t paramId, void *payload, size_t size)
{
    switch (paramId) {
        case PAL_PARAM_ID_OPLUS_AUDIO_MODE: {
            if (!payload || size != sizeof(pal_param_oplus_audio_mode_t))
                return -EINVAL;
            mAudioMode = static_cast<pal_param_oplus_audio_mode_t *>(payload)->mode;
            PAL_INFO(LOG_TAG, "Audio mode %d", mAudioMode.load());
            return 0;
        }
        case PAL_PARAM_ID_OPLUS_VOICE_RX: {
            if (!payload || size != sizeof(pal_param_oplus_voice_rx_t))
                return -EINVAL;
            auto *voiceRx = static_cast<pal_param_oplus_voice_rx_t *>(payload);
            setVoiceRx(voiceRx->effect, voiceRx->enable);
            return 0;
        }
        default:
            return -EINVAL;
    }
}

void OplusSpeakerConfig::setVoiceRx(pal_audio_effect_t effect, bool enable)
{
    switch (effect) {
        case PAL_AUDIO_EFFECT_EC:
        case PAL_AUDIO_EFFECT_ECNS:
            mVoiceRx = enable;
            break;
        case PAL_AUDIO_EFFECT_NS:
            if (enable)
                mVoiceRx = false;
            break;
        default:
            break;
    }
    PAL_INFO(LOG_TAG, "Effect %d enable %d, voice rx %d", effect, enable, mVoiceRx.load());
}

void OplusSpeakerConfig::updateStreamCount(pal_stream_type_t type, pal_stream_direction_t dir,
                                           int delta)
{
    if (type == PAL_STREAM_VOICE_CALL)
        mVoiceCallStreams += delta;
    else if (type == PAL_STREAM_VOIP_RX)
        mVoipRxStreams += delta;
    else if (type == PAL_STREAM_DEEP_BUFFER && dir == PAL_AUDIO_OUTPUT)
        mDeepBufferStreams += delta;
}

void OplusSpeakerConfig::setSpeakerInUse(bool inUse)
{
    mSpeakerInUse = inUse;
    if (!inUse)
        mSpeakerScene = SPEAKER_SCENE_NONE;
}

static bool isCallScene(int scene)
{
    return scene == SPEAKER_SCENE_VOICE || scene == SPEAKER_SCENE_VOIP;
}

int OplusSpeakerConfig::getSpeakerScene() const
{
    const int mode = mAudioMode;
    const int current = mSpeakerScene;

    if (mode == AUDIO_MODE_UNKNOWN) {
        if (mVoiceCallStreams > 0)
            return SPEAKER_SCENE_VOICE;
        if (mVoipRxStreams > 0)
            return voipCkvSupport ? SPEAKER_SCENE_VOIP : SPEAKER_SCENE_VOICE;
        return SPEAKER_SCENE_DEFAULT;
    }

    if (mode == AUDIO_MODE_IN_CALL) {
        if (current == SPEAKER_SCENE_RINGTONE && mVoiceCallStreams == 0)
            return current;
        return SPEAKER_SCENE_VOICE;
    }

    if (mVoiceRx || (mode == AUDIO_MODE_IN_COMMUNICATION && mVoipRxStreams > 0))
        return voipCkvSupport ? SPEAKER_SCENE_VOIP : SPEAKER_SCENE_VOICE;

    if (ringtoneCkvSupport && mode == AUDIO_MODE_RINGTONE) {
        if (mSpeakerInUse && current != SPEAKER_SCENE_NONE)
            return current;
        return mDeepBufferStreams > 0 ? SPEAKER_SCENE_DEFAULT : SPEAKER_SCENE_RINGTONE;
    }

    if (mode == AUDIO_MODE_IN_COMMUNICATION && mSpeakerInUse && isCallScene(current))
        return current;
    return SPEAKER_SCENE_DEFAULT;
}

int OplusSpeakerConfig::selectSpeakerScene()
{
    const int scene = getSpeakerScene();

    if (!mSpeakerInUse)
        mSpeakerScene = scene;
    else if (scene != mSpeakerScene)
        PAL_INFO(LOG_TAG, "Speaker is started, scene %d won't replace %d", scene,
                 mSpeakerScene.load());
    return scene;
}

bool OplusSpeakerConfig::needSceneUpdate() const
{
    const int current = mSpeakerScene;
    return mSpeakerInUse && current != SPEAKER_SCENE_NONE && getSpeakerScene() != current;
}

/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#ifndef OPLUS_SPEAKER_CONFIG_H
#define OPLUS_SPEAKER_CONFIG_H

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <utility>
#include <vector>

#include "PalDefs.h"

struct str_parms;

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
    void addRotationCmds(const char **attr);
    int setParameter(uint32_t paramId, void *payload, size_t size, bool &updateSpeaker);
    void updateStreamCount(pal_stream_type_t type, pal_stream_direction_t dir, int delta);
    void setSpeakerInUse(bool inUse);
    int selectSpeakerScene();
    bool needSceneUpdate() const;
    bool waitSceneSettle();
    void beginSceneUpdate();
    void endSceneUpdate(bool applied);
    const std::vector<uint8_t> *getRotationCmds() const;

    // Stock defaults to a TFA98xx smart PA.
    int speakerId = SPEAKER_ID_TFA98XX;
    bool speakerIdSet = false;
    int speakerType = SPEAKER_TYPE_SMART_PA;
    bool voipCkvSupport = false;
    bool ringtoneCkvSupport = false;
    bool dynamicSceneUpdate = false;
    bool swapChannelSupport = false;
    bool voiceIsolationSupport = false;
    int rotationCmdCount = 0;
    std::map<int, std::vector<uint8_t>> rotationCmds;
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

    bool setAudioMode(int mode);
    bool setVoiceRx(pal_audio_effect_t effect, bool enable);
    int getSpeakerScene() const;

    std::atomic<int> mAudioMode{-1};
    std::atomic<int> mPrevAudioMode{-1};
    std::atomic<bool> mVoiceRx{false};
    std::atomic<int> mVoiceCallStreams{0};
    std::atomic<int> mVoipRxStreams{0};
    std::atomic<int> mDeepBufferStreams{0};
    std::atomic<bool> mSpeakerInUse{false};
    std::atomic<int> mSpeakerScene{-1};
    std::atomic<int> mRotation{0};
    std::mutex mSceneLock;
    bool mSceneUpdating = false;
    bool mSceneOverridden = false;
    int mOverriddenScene = -1;
    std::mutex mModeMutex;
    std::condition_variable mModeCv;
};

#endif

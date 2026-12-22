/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#define LOG_TAG "PAL: AwinicSpeakerProtection"

#include "AwinicSpeakerProtection.h"

#include <cstdlib>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "ResourceManager.h"
#include "Session.h"
#include "Stream.h"
#include "apm_api.h"
#include "kvh2xml.h"

#define AW_CALI_FILE "/vendor/firmware/aw_cali.bin"
#define AW_CALI_FIELD_SIZE 10

#define AW_MAX_CHANNELS 2

#define PARAM_ID_AW_SP_R0_CFG 0x10013d32

struct AwSpR0Cfg {
    int32_t channel;
    int32_t r0_q12;
};

uint32_t AwinicSpeakerProtection::sModeKey = 0;
int AwinicSpeakerProtection::sMusicMode = 0;
int AwinicSpeakerProtection::sVoiceMode = 0;

AwinicSpeakerProtection::AwinicSpeakerProtection(struct pal_device *device,
                                                 std::shared_ptr<ResourceManager> Rm)
    : Device(device, Rm),
      mViFeedback(Rm)
{
}

void AwinicSpeakerProtection::setSpeakerModes(const char **attr)
{
    std::map<std::string, uint32_t> values;

    for (int i = 0; attr[i]; i += 2)
        values[attr[i]] = strtoul(attr[i + 1], nullptr, 0);

    if (!values["key"] || !values.count("music") || !values.count("voice")) {
        PAL_ERR(LOG_TAG, "Invalid awinic_speaker_mode entry");
        return;
    }

    sModeKey = values["key"];
    sMusicMode = values["music"];
    sVoiceMode = values["voice"];
}

bool AwinicSpeakerProtection::hasSpeakerModes()
{
    return sModeKey != 0;
}

void AwinicSpeakerProtection::populateSpeakerMode(Stream *stream,
                                                  std::vector<std::pair<int, int>> &ckv)
{
    if (hasSpeakerModes())
        ckv.push_back(std::make_pair(sModeKey, getSpeakerMode(stream)));
}

int AwinicSpeakerProtection::getSpeakerMode(Stream *stream)
{
    struct pal_stream_attributes sAttr = {};

    if (!stream || stream->getStreamAttributes(&sAttr))
        return sMusicMode;

    switch (sAttr.type) {
        case PAL_STREAM_VOICE_CALL:
        case PAL_STREAM_VOIP_RX:
            return sVoiceMode;
        default:
            return sMusicMode;
    }
}

static uint32_t readCalibration(struct AwSpR0Cfg *calibration)
{
    std::ifstream file(AW_CALI_FILE);
    char field[AW_CALI_FIELD_SIZE + 1] = {};
    uint32_t count = 0;

    for (int32_t channel = 0; channel < AW_MAX_CHANNELS; channel++) {
        int re = file.read(field, AW_CALI_FIELD_SIZE) ? atoi(field) : 0;
        if (re <= 0) {
            PAL_ERR(LOG_TAG, "No valid calibration for channel %d", channel);
            continue;
        }

        calibration[count++] = {channel, (int32_t)(((int64_t)re << 12) / 1000)};
        PAL_INFO(LOG_TAG, "Channel %d calibration %d mOhm", channel, re);
    }
    return count;
}

void AwinicSpeakerProtection::updateCalibration()
{
    struct {
        struct apm_module_param_data_t header;
        struct AwSpR0Cfg calibration[AW_MAX_CHANNELS];
    } param = {};
    std::vector<Stream *> activeStreams;
    std::string backEndName;
    Session *session = nullptr;
    uint32_t miid = 0;

    free(customPayload);
    customPayload = nullptr;
    customPayloadSize = 0;

    uint32_t count = readCalibration(param.calibration);
    if (!count)
        return;

    std::shared_ptr<Device> dev = Device::getInstance(&deviceAttr, rm);
    if (rm->getActiveStream_l(activeStreams, dev) || activeStreams.empty()) {
        PAL_ERR(LOG_TAG, "No active stream available");
        return;
    }

    rm->getBackendName(deviceAttr.id, backEndName);
    activeStreams[0]->getAssociatedSession(&session);
    if (!session || session->getMIID(backEndName.c_str(), MODULE_SP, &miid)) {
        PAL_ERR(LOG_TAG, "Failed to get the SP module miid");
        return;
    }

    param.header.module_instance_id = miid;
    param.header.param_id = PARAM_ID_AW_SP_R0_CFG;
    param.header.param_size = count * sizeof(struct AwSpR0Cfg);
    updateCustomPayload(&param, sizeof(param.header) + param.header.param_size);
}

int32_t AwinicSpeakerProtection::start()
{
    std::lock_guard<std::mutex> lock(mDeviceMutex);

    const bool firstStart = deviceStartStopCount == 0;
    if (firstStart) {
        updateCalibration();
        int ret = mViFeedback.start();
        if (ret)
            PAL_ERR(LOG_TAG, "VI feedback unavailable, status %d", ret);
    }

    int32_t ret = start_l();
    if (ret && firstStart)
        mViFeedback.stop();
    return ret;
}

int32_t AwinicSpeakerProtection::stop()
{
    std::lock_guard<std::mutex> lock(mDeviceMutex);

    int32_t ret = stop_l();
    if (deviceStartStopCount == 0)
        mViFeedback.stop();
    return ret;
}

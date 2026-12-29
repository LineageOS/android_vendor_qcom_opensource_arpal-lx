/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#define LOG_TAG "PAL: VendorSpeakerProtectionAwinic"

#include "VendorSpeakerProtectionAwinic.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <numeric>
#include <string>
#include <vector>

#include <android-base/stringprintf.h>
#include <tinyalsa/asoundlib.h>

#include "PalCommon.h"

#define AWINIC_R0_CALIBRATION_FILE "aw_cali.bin"
#define AWINIC_F0_CALIBRATION_FILE "aw_cali_f0.bin"

#define AWINIC_AMP_SWITCH_MIXER_CTL "aw_dev_%u_switch"
#define AWINIC_F0_SWITCH_MIXER_CTL "aw882xx_f0_switch"
#define AWINIC_COMPENSATION_MIXER_CTL "aw_dev_%u_offset"
#define AWINIC_COMPENSATION_NONE 0xffff
#define AWINIC_COMPENSATION_PERCENT_PER_UNIT 0.002

#define PARAM_ID_AWINIC_SP_R0_LEFT 0x10013d1b
#define PARAM_ID_AWINIC_SP_R0_RIGHT 0x10013d1c
#define PARAM_ID_AWINIC_SP_R0_CFG 0x10013d32
#define PARAM_ID_AWINIC_SP_MESSAGE 0x10013d37
#define PARAM_ID_AWINIC_SP_R0F0_CFG 0x10013d4d

#define AWINIC_MESSAGE_VERSION 0x10000000
#define AWINIC_MESSAGE_TYPE_WRITE 1
#define AWINIC_MESSAGE_ID_CURRENT_SENSE_COMPENSATION 0x1f

struct AwinicR0Config {
    int32_t channel;
    int32_t r0_q12;
};

struct AwinicR0F0Config {
    int32_t channel;
    int32_t r0_q12;
    int32_t f0_q12;
    int32_t reserved[3];
};

struct AwinicMessage {
    uint32_t checksum;
    uint32_t version;
    uint32_t type;
    uint32_t id;
    uint32_t channel;
    uint32_t num_channels;
    uint32_t value_size;
    uint32_t reserved[3];
    int32_t value;
};

VendorSpeakerProtectionAwinic::VendorSpeakerProtectionAwinic(struct pal_device *device,
                                                             std::shared_ptr<ResourceManager> Rm)
    : VendorSpeakerProtection(device, Rm),
      mSingleAmp(false)
{
}

void VendorSpeakerProtectionAwinic::findAmps()
{
    const uint32_t channels = deviceAttr.config.ch_info.channels;

    mAmps.clear();
    for (unsigned int i = 0; i < mixer_get_num_ctls(hwMixerHandle); i++) {
        const char *name = mixer_ctl_get_name(mixer_get_ctl(hwMixerHandle, i));
        uint32_t index;

        if (name && sscanf(name, AWINIC_AMP_SWITCH_MIXER_CTL, &index) == 1 &&
            android::base::StringPrintf(AWINIC_AMP_SWITCH_MIXER_CTL, index) == name)
            mAmps.push_back({.index = index, .channel = index});
    }
    std::ranges::sort(mAmps, {}, &Amp::index);

    mSingleAmp = mAmps.size() == 1;
    if (mSingleAmp && channels == 1)
        mAmps[0].channel = 0;
    std::erase_if(mAmps, [=](const Amp &amp) { return amp.channel >= channels; });
    if (mAmps.empty()) {
        PAL_ERR(LOG_TAG, "No amplifier found for %u channels", channels);
    }
}

void VendorSpeakerProtectionAwinic::addMessage(uint32_t id, uint32_t channel, int32_t value)
{
    struct AwinicMessage message = {
        .version = AWINIC_MESSAGE_VERSION,
        .type = AWINIC_MESSAGE_TYPE_WRITE,
        .id = id,
        .channel = channel,
        .num_channels = 1,
        .value_size = sizeof(message.value),
        .value = value,
    };
    const auto bytes = std::bit_cast<std::array<uint8_t, sizeof(message)>>(message);

    message.checksum =
        std::accumulate(bytes.begin() + sizeof(message.checksum), bytes.end(), 0u);
    addParam(PARAM_ID_AWINIC_SP_MESSAGE, &message, sizeof(message));
}

bool VendorSpeakerProtectionAwinic::addSpeakerCalibration()
{
    struct mixer_ctl *f0Switch = mixer_get_ctl_by_name(hwMixerHandle, AWINIC_F0_SWITCH_MIXER_CTL);
    std::vector<int> r0 = readCalibrationValues(AWINIC_R0_CALIBRATION_FILE);
    std::vector<int> f0;
    std::vector<struct AwinicR0Config> r0Configs;
    std::vector<struct AwinicR0F0Config> r0F0Configs;

    if (f0Switch && mixer_ctl_get_value(f0Switch, 0) > 0)
        f0 = readCalibrationValues(AWINIC_F0_CALIBRATION_FILE, false);

    const size_t numCalibrated = r0.size();
    for (size_t i = 0; i < mAmps.size(); i++) {
        const Amp &amp = mAmps[i];
        const int32_t channel = amp.channel;
        const bool isAfterGap = !mSingleAmp && amp.index != i;
        size_t slot = amp.index;

        r0.resize(std::max(r0.size(), slot + 1));
        f0.resize(r0.size());
        if (mSingleAmp && r0[slot] <= 0)
            slot = std::ranges::max_element(r0) - r0.begin();

        if (r0[slot] <= 0) {
            PAL_ERR(LOG_TAG, "No valid calibration for channel %d", channel);
            if (isAfterGap && numCalibrated <= i)
                continue;
            return false;
        }

        const int32_t r0Q12 = ((int64_t)r0[slot] << 12) / 1000;
        PAL_INFO(LOG_TAG, "Channel %d R0 %d mOhm, F0 %d Hz", channel, r0[slot], f0[slot]);
        r0Configs.push_back({channel, r0Q12});
        if (f0[slot] > 0)
            r0F0Configs.push_back({channel, r0Q12, f0[slot] << 12, {}});
    }

    if (r0Configs.empty())
        return false;

    if (r0F0Configs.size() == r0Configs.size()) {
        addParam(PARAM_ID_AWINIC_SP_R0F0_CFG, r0F0Configs.data(),
                 r0F0Configs.size() * sizeof(r0F0Configs[0]));
        return true;
    }

    for (const struct AwinicR0Config &config : r0Configs) {
        if (config.channel == 0)
            addParam(PARAM_ID_AWINIC_SP_R0_LEFT, &config.r0_q12, sizeof(config.r0_q12));
        else if (config.channel == 1)
            addParam(PARAM_ID_AWINIC_SP_R0_RIGHT, &config.r0_q12, sizeof(config.r0_q12));
        else
            addParam(PARAM_ID_AWINIC_SP_R0_CFG, &config, sizeof(config));
    }

    return true;
}

void VendorSpeakerProtectionAwinic::addCurrentSenseCompensation()
{
    for (const Amp &amp : mAmps) {
        const std::string name =
            android::base::StringPrintf(AWINIC_COMPENSATION_MIXER_CTL, amp.index);
        struct mixer_ctl *ctl = mixer_get_ctl_by_name(hwMixerHandle, name.c_str());
        const int compensation = ctl ? mixer_ctl_get_value(ctl, 0) : AWINIC_COMPENSATION_NONE;
        if (compensation == AWINIC_COMPENSATION_NONE)
            continue;

        PAL_INFO(LOG_TAG, "Channel %u current sense compensation %.3f%% of full scale per volt",
                 amp.channel, compensation * AWINIC_COMPENSATION_PERCENT_PER_UNIT);
        addMessage(AWINIC_MESSAGE_ID_CURRENT_SENSE_COMPENSATION, amp.channel, compensation);
    }
}

bool VendorSpeakerProtectionAwinic::addCalibration()
{
    findAmps();
    if (!addSpeakerCalibration())
        return false;
    addCurrentSenseCompensation();

    return true;
}

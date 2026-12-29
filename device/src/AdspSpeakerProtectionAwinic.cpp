/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#define LOG_TAG "PAL: AdspSpeakerProtectionAwinic"

#include "AdspSpeakerProtectionAwinic.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <string>
#include <vector>

#include <android-base/stringprintf.h>
#include <tinyalsa/asoundlib.h>

#include "PalCommon.h"

#define AWINIC_MAX_AMPS 8

#define AWINIC_R0_CALIBRATION_FILE "aw_cali.bin"
#define AWINIC_F0_CALIBRATION_FILE "aw_cali_f0.bin"

#define AWINIC_AMP_SWITCH_MIXER_CTL "aw_dev_%u_switch"
#define AWINIC_F0_SWITCH_MIXER_CTL "aw882xx_f0_switch"
#define AWINIC_VOLTAGE_OFFSET_MIXER_CTL "aw_dev_%u_offset"
#define AWINIC_VOLTAGE_OFFSET_NONE 0xffff

#define PARAM_ID_AWINIC_SP_R0_CFG 0x10013d32
#define PARAM_ID_AWINIC_SP_MESSAGE 0x10013d37
#define PARAM_ID_AWINIC_SP_R0F0_CFG 0x10013d4d

#define AWINIC_MESSAGE_VERSION 0x10000000
#define AWINIC_MESSAGE_TYPE_WRITE 1
#define AWINIC_MESSAGE_ID_VOLTAGE_OFFSET 0x1f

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

AdspSpeakerProtectionAwinic::AdspSpeakerProtectionAwinic(struct pal_device *device,
                                                         std::shared_ptr<ResourceManager> Rm)
    : AdspSpeakerProtection(device, Rm),
      mSingleAmp(false)
{
}

void AdspSpeakerProtectionAwinic::findAmps()
{
    const uint32_t channels = deviceAttr.config.ch_info.channels;

    mAmps.clear();
    for (uint32_t i = 0; i < AWINIC_MAX_AMPS; i++) {
        const std::string name = android::base::StringPrintf(AWINIC_AMP_SWITCH_MIXER_CTL, i);
        if (mixer_get_ctl_by_name(hwMixerHandle, name.c_str()))
            mAmps.push_back({.index = i, .channel = i});
    }

    mSingleAmp = mAmps.size() == 1;
    if (mSingleAmp && channels == 1)
        mAmps[0].channel = 0;
    std::erase_if(mAmps, [=](const Amp &amp) { return amp.channel >= channels; });
    if (mAmps.empty()) {
        PAL_ERR(LOG_TAG, "No amplifier found for %u channels", channels);
    }
}

void AdspSpeakerProtectionAwinic::addMessage(uint32_t id, uint32_t channel, int32_t value)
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

void AdspSpeakerProtectionAwinic::addSpeakerCalibration()
{
    struct mixer_ctl *f0Switch = mixer_get_ctl_by_name(hwMixerHandle, AWINIC_F0_SWITCH_MIXER_CTL);
    std::vector<int> r0 = readCalibrationValues(AWINIC_R0_CALIBRATION_FILE, AWINIC_MAX_AMPS);
    std::vector<int> f0;
    std::vector<struct AwinicR0Config> r0Configs;
    std::vector<struct AwinicR0F0Config> r0F0Configs;

    if (f0Switch && mixer_ctl_get_value(f0Switch, 0) > 0)
        f0 = readCalibrationValues(AWINIC_F0_CALIBRATION_FILE, AWINIC_MAX_AMPS);
    r0.resize(AWINIC_MAX_AMPS);
    f0.resize(AWINIC_MAX_AMPS);

    for (const Amp &amp : mAmps) {
        const int32_t channel = amp.channel;
        size_t slot = amp.index;
        if (mSingleAmp && r0[slot] <= 0)
            slot = std::ranges::max_element(r0) - r0.begin();

        if (r0[slot] <= 0) {
            PAL_ERR(LOG_TAG, "No valid calibration for channel %d", channel);
            continue;
        }

        const int32_t r0Q12 = ((int64_t)r0[slot] << 12) / 1000;
        PAL_INFO(LOG_TAG, "Channel %d R0 %d mOhm, F0 %d Hz", channel, r0[slot], f0[slot]);
        r0Configs.push_back({channel, r0Q12});
        if (f0[slot] > 0)
            r0F0Configs.push_back({channel, r0Q12, f0[slot] << 12, {}});
    }

    if (r0Configs.empty())
        return;

    if (r0F0Configs.size() == r0Configs.size())
        addParam(PARAM_ID_AWINIC_SP_R0F0_CFG, r0F0Configs.data(),
                 r0F0Configs.size() * sizeof(r0F0Configs[0]));
    else
        addParam(PARAM_ID_AWINIC_SP_R0_CFG, r0Configs.data(),
                 r0Configs.size() * sizeof(r0Configs[0]));
}

void AdspSpeakerProtectionAwinic::addVoltageOffsets()
{
    for (const Amp &amp : mAmps) {
        const std::string name =
            android::base::StringPrintf(AWINIC_VOLTAGE_OFFSET_MIXER_CTL, amp.index);
        struct mixer_ctl *ctl = mixer_get_ctl_by_name(hwMixerHandle, name.c_str());
        const int offset = ctl ? mixer_ctl_get_value(ctl, 0) : AWINIC_VOLTAGE_OFFSET_NONE;
        if (offset == AWINIC_VOLTAGE_OFFSET_NONE)
            continue;

        PAL_INFO(LOG_TAG, "Channel %u voltage offset %d", amp.channel, offset);
        addMessage(AWINIC_MESSAGE_ID_VOLTAGE_OFFSET, amp.channel, offset);
    }
}

void AdspSpeakerProtectionAwinic::addCalibration()
{
    findAmps();
    addSpeakerCalibration();
    addVoltageOffsets();
}

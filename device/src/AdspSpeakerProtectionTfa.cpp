/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#define LOG_TAG "PAL: AdspSpeakerProtectionTfa"

#include "AdspSpeakerProtectionTfa.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <tinyalsa/asoundlib.h>

#include "PalCommon.h"
#include "PayloadBuilder.h"
#include "ResourceManager.h"

#define TFA_MAX_AMPS 2

#define TFA_R0_CALIBRATION_FILE "tfa_cali.bin"
#define TFA_F0_CALIBRATION_FILE "tfa_cali_f0.bin"

#define TFA_R0_CALIBRATION_MIXER_CTL "TFA Calibration"
#define TFA_F0_CALIBRATION_MIXER_CTL "TFA F0 Calibration"
#define TFA_F0_CALIBRATION_BASE_HZ 300
#define TFA_F0_CALIBRATION_STEP_HZ 2

#define PARAM_ID_TFA_SP_COMMAND 0x1800b921

#define TFA_COMMAND_MULTIPLE 0x008015
#define TFA_COMMAND_SET_R0 0x008105
#define TFA_COMMAND_SET_F0 0x00811c

AdspSpeakerProtectionTfa::AdspSpeakerProtectionTfa(struct pal_device *device,
                                                   std::shared_ptr<ResourceManager> Rm)
    : AdspSpeakerProtection(device, Rm)
{
}

static void appendValue(std::vector<uint8_t> &message, uint32_t value)
{
    message.push_back(value >> 16);
    message.push_back(value >> 8);
    message.push_back(value);
}

static void appendCommand(std::vector<uint8_t> &message, uint32_t command,
                          const std::vector<uint32_t> &values)
{
    appendValue(message, values.size() + 1);
    appendValue(message, command);
    for (uint32_t value : values)
        appendValue(message, value);
}

static uint32_t toR0Q16(int mOhm)
{
    return ((int64_t)mOhm << 16) / 1000;
}

static uint32_t toF0Q11(int hz)
{
    return hz << 11;
}

std::vector<int> AdspSpeakerProtectionTfa::readR0()
{
    struct mixer_ctl *ctl = mixer_get_ctl_by_name(hwMixerHandle, TFA_R0_CALIBRATION_MIXER_CTL);

    if (!ctl)
        return readCalibrationValues(TFA_R0_CALIBRATION_FILE, deviceAttr.config.ch_info.channels);

    std::vector<int> r0(mixer_ctl_get_num_values(ctl));
    for (size_t i = 0; i < r0.size(); i++)
        r0[i] = mixer_ctl_get_value(ctl, i);
    return r0;
}

int AdspSpeakerProtectionTfa::readF0()
{
    struct mixer_ctl *ctl = mixer_get_ctl_by_name(hwMixerHandle, TFA_F0_CALIBRATION_MIXER_CTL);

    if (ctl) {
        const int value = mixer_ctl_get_value(ctl, 0);
        if (value <= 0)
            return 0;
        return TFA_F0_CALIBRATION_BASE_HZ + value * TFA_F0_CALIBRATION_STEP_HZ;
    }
    if (mixer_get_ctl_by_name(hwMixerHandle, TFA_R0_CALIBRATION_MIXER_CTL))
        return 0;
    return readCalibrationValues(TFA_F0_CALIBRATION_FILE, 1)[0];
}

void AdspSpeakerProtectionTfa::addCalibration()
{
    std::vector<int> r0 = readR0();
    const int f0 = readF0();
    std::vector<uint8_t> message;

    if (r0.size() > TFA_MAX_AMPS) {
        PAL_ERR(LOG_TAG, "Unsupported number of amplifiers %zu", r0.size());
        return;
    }
    if (r0.empty() || *std::ranges::min_element(r0) <= 0) {
        PAL_ERR(LOG_TAG, "No valid calibration");
        return;
    }
    if (r0.size() == 1)
        r0.push_back(r0[0]);

    PAL_INFO(LOG_TAG, "R0 %d mOhm and %d mOhm, F0 %d Hz", r0[0], r0[1], f0);
    appendValue(message, TFA_COMMAND_MULTIPLE);
    if (f0 > 0)
        appendCommand(message, TFA_COMMAND_SET_F0, {toF0Q11(f0)});
    appendCommand(message, TFA_COMMAND_SET_R0, {toR0Q16(r0[0]), toR0Q16(r0[1])});
    appendValue(message, 0);
    message.resize(PAL_ALIGN_8BYTE(message.size()));
    addParam(PARAM_ID_TFA_SP_COMMAND, message.data(), message.size());
}

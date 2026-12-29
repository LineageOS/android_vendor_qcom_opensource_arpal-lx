/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#define LOG_TAG "PAL: VendorSpeakerProtectionTfa"

#include "VendorSpeakerProtectionTfa.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <tinyalsa/asoundlib.h>

#include "PalCommon.h"
#include "PayloadBuilder.h"

#define TFA_MAX_AMPS 4
#define TFA_AMPS_PER_INSTANCE 2

#define TFA_R0_CALIBRATION_FILE "tfa_cali.bin"
#define TFA_F0_CALIBRATION_FILE "tfa_cali_f0.bin"

#define TFA_R0_CALIBRATION_MIXER_CTL "TFA Calibration"
#define TFA_F0_CALIBRATION_MIXER_CTL "TFA F0 Calibration"
#define TFA_F0_CALIBRATION_BASE_HZ 300
#define TFA_F0_CALIBRATION_STEP_HZ 2

#define PARAM_ID_TFA_SP_COMMAND 0x1800b921

#define TFA_COMMAND_INSTANCE_SHIFT 20
#define TFA_COMMAND_MULTIPLE 0x008015
#define TFA_COMMAND_SET_R0 0x008105
#define TFA_COMMAND_SET_F0 0x00811c

VendorSpeakerProtectionTfa::VendorSpeakerProtectionTfa(struct pal_device *device,
                                                       std::shared_ptr<ResourceManager> Rm)
    : VendorSpeakerProtection(device, Rm)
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

static std::vector<int> readMixerCtl(struct mixer *mixer, const char *name)
{
    struct mixer_ctl *ctl = mixer_get_ctl_by_name(mixer, name);
    std::vector<long> values(ctl ? mixer_ctl_get_num_values(ctl) : 0);

    mixer_ctl_get_array(ctl, values.data(), values.size());

    return {values.begin(), values.end()};
}

std::vector<int> VendorSpeakerProtectionTfa::readR0()
{
    std::vector<int> r0 = readMixerCtl(hwMixerHandle, TFA_R0_CALIBRATION_MIXER_CTL);

    if (r0.empty() || *std::ranges::min_element(r0) <= 0)
        return readCalibrationValues(TFA_R0_CALIBRATION_FILE);

    return r0;
}

std::vector<int> VendorSpeakerProtectionTfa::readF0()
{
    if (!mixer_get_ctl_by_name(hwMixerHandle, TFA_R0_CALIBRATION_MIXER_CTL))
        return readCalibrationValues(TFA_F0_CALIBRATION_FILE);

    std::vector<int> f0 = readMixerCtl(hwMixerHandle, TFA_F0_CALIBRATION_MIXER_CTL);
    for (int &value : f0) {
        if (value > 0)
            value = TFA_F0_CALIBRATION_BASE_HZ + value * TFA_F0_CALIBRATION_STEP_HZ;
    }

    return f0;
}

void VendorSpeakerProtectionTfa::addCalibration()
{
    std::vector<int> r0 = readR0();
    const std::vector<int> f0 = readF0();

    if (r0.size() > TFA_MAX_AMPS) {
        PAL_ERR(LOG_TAG, "Unsupported number of amplifiers %zu", r0.size());
        return;
    }
    if (r0.empty() || *std::ranges::min_element(r0) <= 0) {
        PAL_ERR(LOG_TAG, "No valid calibration");
        return;
    }
    if (r0.size() % TFA_AMPS_PER_INSTANCE)
        r0.push_back(r0.back());

    for (size_t i = 0; i < r0.size(); i += TFA_AMPS_PER_INSTANCE) {
        const uint32_t instance = i / TFA_AMPS_PER_INSTANCE << TFA_COMMAND_INSTANCE_SHIFT;
        const int instanceF0 = i < f0.size() ? f0[i] : 0;
        std::vector<uint8_t> message;

        PAL_INFO(LOG_TAG, "R0 %d mOhm and %d mOhm, F0 %d Hz", r0[i], r0[i + 1], instanceF0);
        appendValue(message, instance | TFA_COMMAND_MULTIPLE);
        appendCommand(message, instance | TFA_COMMAND_SET_R0,
                      {toR0Q16(r0[i]), toR0Q16(r0[i + 1])});
        if (instanceF0 > 0)
            appendCommand(message, instance | TFA_COMMAND_SET_F0,
                          {toF0Q11(instanceF0), toF0Q11(instanceF0)});
        appendValue(message, 0);
        message.resize(PAL_ALIGN_8BYTE(message.size()));
        addParam(PARAM_ID_TFA_SP_COMMAND, message.data(), message.size());
    }
}

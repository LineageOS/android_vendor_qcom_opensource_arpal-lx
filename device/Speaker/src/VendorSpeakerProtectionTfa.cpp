/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#define LOG_TAG "PAL: VendorSpeakerProtectionTfa"

#include "VendorSpeakerProtectionTfa.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <vector>

#include <tinyalsa/asoundlib.h>

#include "PalCommon.h"
#include "PayloadBuilder.h"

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

static std::vector<size_t> getAmpOrder(size_t count)
{
    // With six amplifiers, the first two are paired with the last two.
    if (count == 6)
        return {0, 4, 1, 5, 2, 3};

    std::vector<size_t> order(count);
    std::iota(order.begin(), order.end(), 0);

    return order;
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
        return readCalibrationValues(TFA_F0_CALIBRATION_FILE, false);

    std::vector<int> f0 = readMixerCtl(hwMixerHandle, TFA_F0_CALIBRATION_MIXER_CTL);
    for (int &value : f0) {
        if (value > 0)
            value = TFA_F0_CALIBRATION_BASE_HZ + value * TFA_F0_CALIBRATION_STEP_HZ;
    }

    return f0;
}

bool VendorSpeakerProtectionTfa::addCalibration()
{
    std::vector<int> r0 = readR0();
    const std::vector<int> f0 = readF0();

    if (r0.size() > mViChannels)
        r0.resize(mViChannels);
    if (r0.size() * 2 <= mViChannels || *std::ranges::min_element(r0) <= 0)
        return false;
    if (r0.size() % TFA_AMPS_PER_INSTANCE)
        r0.push_back(r0.back());

    const bool hasF0PerAmp = f0.size() * TFA_AMPS_PER_INSTANCE > r0.size();
    const std::vector<size_t> order = getAmpOrder(r0.size());
    auto getF0 = [&](size_t i) {
        const size_t index = hasF0PerAmp ? order[i] : i / TFA_AMPS_PER_INSTANCE;
        return index < f0.size() ? std::max(f0[index], 0) : 0;
    };

    for (size_t i = 0; i < r0.size(); i += TFA_AMPS_PER_INSTANCE) {
        const uint32_t instance = i / TFA_AMPS_PER_INSTANCE << TFA_COMMAND_INSTANCE_SHIFT;
        const int firstF0 = getF0(i) ?: getF0(i + 1);
        const int secondF0 = getF0(i + 1) ?: firstF0;
        const int firstR0 = r0[order[i]];
        const int secondR0 = r0[order[i + 1]];
        std::vector<uint8_t> message;

        PAL_INFO(LOG_TAG, "R0 %d mOhm and %d mOhm, F0 %d Hz and %d Hz", firstR0, secondR0, firstF0,
                 secondF0);
        appendValue(message, instance | TFA_COMMAND_MULTIPLE);
        appendCommand(message, instance | TFA_COMMAND_SET_R0,
                      {toR0Q16(firstR0), toR0Q16(secondR0)});
        if (firstF0)
            appendCommand(message, instance | TFA_COMMAND_SET_F0,
                          {toF0Q11(firstF0), toF0Q11(secondF0)});
        appendValue(message, 0);
        message.resize(PAL_ALIGN_8BYTE(message.size()));
        addParam(PARAM_ID_TFA_SP_COMMAND, message.data(), message.size());
    }

    return true;
}

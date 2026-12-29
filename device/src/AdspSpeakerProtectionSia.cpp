/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#define LOG_TAG "PAL: AdspSpeakerProtectionSia"

#include "AdspSpeakerProtectionSia.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "PalCommon.h"

#define SIA_MAX_AMPS 2

#define SIA_CALIBRATION_FILE "sipa_w.bin"

#define PARAM_ID_SIA_SP_MESSAGE 0x1800ea03

#define SIA_MESSAGE_MODULE_SPEAKER 0x49
#define SIA_MESSAGE_TYPE_CALIBRATION 4

struct SiaCalibration {
    uint32_t valid;
    int32_t r0;
    int32_t t0;
    int32_t wire_r0;
    int32_t temperature_coefficient;
};

struct SiaF0Calibration {
    int32_t f0;
    int32_t reserved[3];
};

struct SiaMessage {
    uint8_t channel;
    uint8_t module;
    uint16_t size;
    uint32_t type;
    int32_t r0;
    int32_t t0;
    int32_t wire_r0;
    int32_t temperature_coefficient;
    uint32_t reserved[10];
};

AdspSpeakerProtectionSia::AdspSpeakerProtectionSia(struct pal_device *device,
                                                   std::shared_ptr<ResourceManager> Rm)
    : AdspSpeakerProtection(device, Rm)
{
}

void AdspSpeakerProtectionSia::addCalibration()
{
    const size_t ampSize = sizeof(struct SiaCalibration) + sizeof(struct SiaF0Calibration);
    std::string content;

    if (!readCalibrationFile(SIA_CALIBRATION_FILE, content))
        return;

    const size_t amps = content.size() / ampSize;
    if (!amps || amps > SIA_MAX_AMPS || content.size() % ampSize) {
        PAL_ERR(LOG_TAG, "Unsupported size %zu of %s", content.size(), SIA_CALIBRATION_FILE);
        return;
    }

    std::vector<struct SiaCalibration> calibrations(amps);
    memcpy(calibrations.data(), content.data(), amps * sizeof(calibrations[0]));

    for (size_t i = 0; i < amps; i++) {
        const struct SiaCalibration &calibration = calibrations[i];
        if (!calibration.valid || calibration.r0 <= 0) {
            PAL_ERR(LOG_TAG, "No valid calibration for channel %zu", i);
            continue;
        }

        PAL_INFO(LOG_TAG, "Channel %zu R0 %d mOhm, wire %d mOhm", i, calibration.r0,
                 calibration.wire_r0);
        const struct SiaMessage message = {
            .channel = static_cast<uint8_t>(i),
            .module = SIA_MESSAGE_MODULE_SPEAKER,
            .size = sizeof(message) - offsetof(struct SiaMessage, type),
            .type = SIA_MESSAGE_TYPE_CALIBRATION,
            .r0 = calibration.r0,
            .t0 = calibration.t0,
            .wire_r0 = calibration.wire_r0,
            .temperature_coefficient = calibration.temperature_coefficient,
        };
        addParam(PARAM_ID_SIA_SP_MESSAGE, &message, sizeof(message));
    }
}

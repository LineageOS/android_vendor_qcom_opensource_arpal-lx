/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#define LOG_TAG "PAL: VendorSpeakerProtectionSia"

#include "VendorSpeakerProtectionSia.h"

#include <glob.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include <android-base/file.h>
#include <tinyalsa/asoundlib.h>

#include "PalCommon.h"

#define SIA_LIBRARIES "/{odm,vendor}/lib/rfsa/adsp/lib*sixth*"
#define SIA_ADSP_FIRMWARE "/vendor/firmware_mnt/image/adsp.b*"

#define SIA_CALIBRATION_FILE "sipa_w.bin"
#define SIA_CALIBRATION_FILE_VERSION 0x00010004

#define SIA_AMPS_PER_PARAM 2

#define SIA_CHIP_TYPE_SIA9177 11

#define PARAM_ID_SIA_SP_MESSAGE_CH_0_1 0x1800ea03
#define PARAM_ID_SIA_SP_MESSAGE_CH_2_3 0x1800ea0a
#define PARAM_ID_SIA_SP_MESSAGE_CH_4_5 0x1800ea0b

#define SIA_MESSAGE_TYPE_CALIBRATION 4
#define SIA_MESSAGE_VI_CHANNEL_OFFSET 3

struct SiaCalibrationHeader {
    uint32_t checksum;
    uint32_t version;
};

struct SiaCalibrationValues {
    int32_t r0;
    int32_t t0;
    int32_t wire_r0;
    int32_t temperature_coefficient;
};

struct SiaCalibration {
    uint32_t valid;
    struct SiaCalibrationValues values;
};

struct SiaF0Calibration {
    int32_t f0;
    int32_t reserved[3];
};

struct SiaLearnedCalibration {
    int32_t f0;
    int32_t lpx;
    int32_t r0;
};

struct SiaMessageV2 {
    uint32_t channel;
    uint32_t module;
    uint32_t size;
    uint32_t type;
    struct SiaCalibrationValues values;
    uint32_t reserved[4];
};

struct SiaMessageV3 {
    uint8_t channel;
    uint8_t module;
    uint16_t size;
    uint32_t type;
    struct SiaCalibrationValues values;
    uint32_t reserved[10];
};

struct SiaViCompensationMessage {
    uint8_t channel;
    uint8_t module;
    uint16_t size;
    float ratio[4];
};

struct SiaMessageModules {
    uint8_t speaker;
    uint8_t vi_compensation;
};

static const struct SiaMessageModules modules_v3 = {
    .speaker = 0x49,
    .vi_compensation = 0x52,
};

static const struct SiaMessageModules modules_v3_6 = {
    .speaker = 0x2f,
    .vi_compensation = 0x02,
};

static bool findModuleVersion(const std::string &content, int &major, int &minor)
{
    size_t pos = 0;

    while ((pos = content.find("release", pos)) != std::string::npos) {
        const size_t start = content.rfind('\0', pos) + 1;
        int patch;

        if (sscanf(&content[start], "%d.%d.%d", &major, &minor, &patch) == 3)
            return true;
        pos++;
    }

    return false;
}

std::set<VendorSpeakerProtectionSia::MessageVersion>
VendorSpeakerProtectionSia::findMessageVersions(const char *pattern)
{
    std::set<MessageVersion> versions;
    glob_t files = {};

    glob(pattern, GLOB_BRACE, nullptr, &files);
    for (size_t i = 0; i < files.gl_pathc; i++) {
        std::string content;
        int major, minor;

        if (!android::base::ReadFileToString(files.gl_pathv[i], &content, true) ||
            !findModuleVersion(content, major, minor))
            continue;

        PAL_INFO(LOG_TAG, "Version %d.%d in %s", major, minor, files.gl_pathv[i]);
        if (major == 2)
            versions.insert(MessageVersion::V2);
        else if (major == 3 && minor < 6)
            versions.insert(MessageVersion::V3);
        else if (major >= 3 && major <= 4)
            versions.insert(MessageVersion::V3_6);
        else
            versions.insert(MessageVersion::UNKNOWN);
    }
    globfree(&files);

    return versions;
}

VendorSpeakerProtectionSia::VendorSpeakerProtectionSia(struct pal_device *device,
                                                       std::shared_ptr<ResourceManager> Rm)
    : VendorSpeakerProtection(device, Rm),
      mMessageVersion(MessageVersion::UNKNOWN)
{
    std::set<MessageVersion> versions = findMessageVersions(SIA_LIBRARIES);

    if (versions.empty())
        versions = findMessageVersions(SIA_ADSP_FIRMWARE);
    if (versions.size() == 1)
        mMessageVersion = *versions.begin();
}

bool VendorSpeakerProtectionSia::addCalibration()
{
    static const uint32_t paramIds[] = {
        PARAM_ID_SIA_SP_MESSAGE_CH_0_1,
        PARAM_ID_SIA_SP_MESSAGE_CH_2_3,
        PARAM_ID_SIA_SP_MESSAGE_CH_4_5,
    };
    const struct SiaMessageModules &modules =
            mMessageVersion == MessageVersion::V3_6 ? modules_v3_6 : modules_v3;
    const size_t maxAmps = std::min<size_t>(deviceAttr.config.ch_info.channels,
                                            std::size(paramIds) * SIA_AMPS_PER_PARAM);
    size_t ampSize = sizeof(struct SiaCalibration) + sizeof(struct SiaF0Calibration);
    struct SiaCalibrationHeader header = {};
    std::string content;

    if (mMessageVersion == MessageVersion::UNKNOWN) {
        PAL_ERR(LOG_TAG, "Unknown version of the DSP module");
        return false;
    }

    if (!readCalibrationFile(SIA_CALIBRATION_FILE, content))
        return false;

    if (content.size() >= sizeof(header))
        memcpy(&header, content.data(), sizeof(header));
    if (header.version == SIA_CALIBRATION_FILE_VERSION) {
        content.erase(0, sizeof(header));
        ampSize = sizeof(struct SiaCalibration) + sizeof(struct SiaLearnedCalibration);
    }

    const size_t amps = content.size() / ampSize;
    if (amps * 2 <= mViChannels || content.size() % ampSize) {
        PAL_ERR(LOG_TAG, "Unsupported size %zu of %s", content.size(), SIA_CALIBRATION_FILE);
        return false;
    }

    std::vector<struct SiaCalibration> calibrations(std::min(amps, maxAmps));
    memcpy(calibrations.data(), content.data(), calibrations.size() * sizeof(calibrations[0]));

    for (size_t i = 0; i < calibrations.size(); i++) {
        const struct SiaCalibration &calibration = calibrations[i];
        if (!calibration.valid || calibration.values.r0 <= 0) {
            PAL_ERR(LOG_TAG, "No valid calibration for channel %zu", i);
            return false;
        }

        PAL_INFO(LOG_TAG, "Channel %zu R0 %d mOhm, wire %d mOhm", i, calibration.values.r0,
                 calibration.values.wire_r0);
        const uint32_t paramId = paramIds[i / SIA_AMPS_PER_PARAM];
        const uint8_t channel = i % SIA_AMPS_PER_PARAM;

        if (mMessageVersion == MessageVersion::V2) {
            const struct SiaMessageV2 message = {
                .channel = channel,
                .module = modules.speaker,
                .size = sizeof(message) - offsetof(struct SiaMessageV2, type),
                .type = SIA_MESSAGE_TYPE_CALIBRATION,
                .values = calibration.values,
            };
            addParam(paramId, &message, sizeof(message));
        } else {
            const struct SiaMessageV3 message = {
                .channel = channel,
                .module = modules.speaker,
                .size = sizeof(message) - offsetof(struct SiaMessageV3, type),
                .type = SIA_MESSAGE_TYPE_CALIBRATION,
                .values = calibration.values,
            };
            addParam(paramId, &message, sizeof(message));
        }
    }

    return true;
}

void VendorSpeakerProtectionSia::addRunningParams()
{
    static const char *const chipTypeCtls[] = {
        "SpkrLeft Sipa Type",
        "SpkrRight Sipa Type",
    };
    const struct SiaMessageModules &modules =
            mMessageVersion == MessageVersion::V3_6 ? modules_v3_6 : modules_v3;

    if (mMessageVersion != MessageVersion::V3 && mMessageVersion != MessageVersion::V3_6)
        return;

    for (size_t i = 0; i < std::size(chipTypeCtls); i++) {
        struct mixer_ctl *ctl = mixer_get_ctl_by_name(hwMixerHandle, chipTypeCtls[i]);
        if (!ctl || mixer_ctl_get_value(ctl, 0) != SIA_CHIP_TYPE_SIA9177)
            continue;

        PAL_INFO(LOG_TAG, "Channel %zu disable VI compensation", i);
        const struct SiaViCompensationMessage message = {
            .channel = static_cast<uint8_t>(i + SIA_MESSAGE_VI_CHANNEL_OFFSET),
            .module = modules.vi_compensation,
            .size = sizeof(message) - offsetof(struct SiaViCompensationMessage, ratio),
            .ratio = {20.0f, 0.0f, 0.0f, 1.0f},
        };
        addParam(PARAM_ID_SIA_SP_MESSAGE_CH_0_1, &message, sizeof(message));
    }
}

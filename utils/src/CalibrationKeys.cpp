/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#define LOG_TAG "PAL: CalibrationKeys"

#include "CalibrationKeys.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <memory>

#include <android-base/parseint.h>
#include <android-base/strings.h>

#include "Device.h"
#include "PalCommon.h"
#include "PalDefs.h"
#include "ResourceManager.h"
#include "Stream.h"

#define UNKNOWN_ID UINT32_MAX

std::vector<CalibrationKeys::Key> CalibrationKeys::sKeys;

template <typename T>
static std::vector<uint32_t> parseIds(const char *names, const std::map<std::string, T> &ids)
{
    std::vector<uint32_t> parsed;

    for (const std::string &name : android::base::Split(names, "|")) {
        auto it = ids.find(name);
        if (it == ids.end()) {
            PAL_ERR(LOG_TAG, "Unknown name %s", name.c_str());
            parsed.push_back(UNKNOWN_ID);
        } else {
            parsed.push_back(it->second);
        }
    }

    return parsed;
}

static bool matchesId(const std::vector<uint32_t> &ids, uint32_t id)
{
    return ids.empty() || std::ranges::find(ids, id) != ids.end();
}

static bool matchesRate(uint32_t rate, uint32_t currentRate)
{
    return !rate || rate == currentRate;
}

void CalibrationKeys::addKey(const char **attr)
{
    Key key;
    bool valid = true;

    for (int i = 0; attr[i]; i += 2) {
        if (!strcmp(attr[i], "name"))
            key.name = attr[i + 1];
        else if (!strcmp(attr[i], "key"))
            android::base::ParseUint(attr[i + 1], &key.key);
        else if (!strcmp(attr[i], "devices"))
            key.devices = parseIds(attr[i + 1], deviceIdLUT);
        else if (!strcmp(attr[i], "streams"))
            key.streams = parseIds(attr[i + 1], usecaseIdLUT);
        else
            valid = false;
    }

    if (!key.key || !valid) {
        PAL_ERR(LOG_TAG, "Invalid key for %s", key.name.c_str());
        key.key = 0;
    }
    sKeys.push_back(key);
}

void CalibrationKeys::addValue(const char **attr)
{
    Value value;
    bool hasValue = false;
    bool valid = true;

    for (int i = 0; attr[i]; i += 2) {
        if (!strcmp(attr[i], "name")) {
            value.name = attr[i + 1];
        } else if (!strcmp(attr[i], "value")) {
            hasValue = android::base::ParseUint(attr[i + 1], &value.value);
        } else if (!strcmp(attr[i], "streams")) {
            value.streams = parseIds(attr[i + 1], usecaseIdLUT);
        } else if (!strcmp(attr[i], "device_sample_rate")) {
            valid &= android::base::ParseUint(attr[i + 1], &value.deviceSampleRate);
        } else if (!strcmp(attr[i], "stream_sample_rate")) {
            valid &= android::base::ParseUint(attr[i + 1], &value.streamSampleRate);
        } else {
            valid = false;
        }
    }

    if (sKeys.empty() || !hasValue || !valid) {
        PAL_ERR(LOG_TAG, "Invalid calibration_value %s", value.name.c_str());
        return;
    }
    sKeys.back().values.push_back(value);
}

void CalibrationKeys::populate(Stream *stream, int32_t deviceId,
                               std::vector<std::pair<int, int>> &ckv)
{
    std::vector<std::shared_ptr<Device>> devices;
    struct pal_stream_attributes sAttr = {};
    uint32_t deviceSampleRate = 0;

    if (sKeys.empty() || stream->getStreamAttributes(&sAttr))
        return;

    stream->getAssociatedDevices(devices);
    for (const auto &device : devices) {
        struct pal_device dAttr = {};
        if (device->getSndDeviceId() == deviceId && !device->getDeviceAttributes(&dAttr))
            deviceSampleRate = dAttr.config.sample_rate;
    }

    const uint32_t streamSampleRate = ResourceManager::isOutputDevId(deviceId)
                                              ? sAttr.out_media_config.sample_rate
                                              : sAttr.in_media_config.sample_rate;

    for (const auto &key : sKeys) {
        if (!key.key || !matchesId(key.devices, deviceId) || !matchesId(key.streams, sAttr.type))
            continue;

        for (const auto &value : key.values) {
            if (!matchesId(value.streams, sAttr.type) ||
                !matchesRate(value.deviceSampleRate, deviceSampleRate) ||
                !matchesRate(value.streamSampleRate, streamSampleRate))
                continue;

            PAL_INFO(LOG_TAG, "Device %d stream %d: %s 0x%x = %s %u", deviceId, sAttr.type,
                     key.name.c_str(), key.key, value.name.c_str(), value.value);
            ckv.push_back(std::make_pair(key.key, value.value));
            break;
        }
    }
}

/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#ifndef CALIBRATION_KEYS_H
#define CALIBRATION_KEYS_H

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

class Stream;

class CalibrationKeys
{
public:
    static void addKey(const char **attr);
    static void addValue(const char **attr);
    static void populate(Stream *stream, int32_t deviceId,
                         std::vector<std::pair<int, int>> &ckv);

private:
    struct Value {
        std::string name;
        uint32_t value = 0;
        std::vector<uint32_t> streams;
        uint32_t deviceSampleRate = 0;
        uint32_t streamSampleRate = 0;
    };

    struct Key {
        std::string name;
        uint32_t key = 0;
        std::vector<uint32_t> devices;
        std::vector<uint32_t> streams;
        std::vector<Value> values;
    };

    static std::vector<Key> sKeys;
};

#endif

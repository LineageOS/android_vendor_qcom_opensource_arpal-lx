/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#ifndef AWINIC_SPEAKER_PROTECTION_H
#define AWINIC_SPEAKER_PROTECTION_H

#include "Device.h"
#include "SpeakerViFeedback.h"

#include <memory>
#include <utility>
#include <vector>

class Stream;

class AwinicSpeakerProtection : public Device
{
public:
    AwinicSpeakerProtection(struct pal_device *device, std::shared_ptr<ResourceManager> Rm);

    int32_t start() override;
    int32_t stop() override;

    static void setSpeakerModes(const char **attr);
    static bool hasSpeakerModes();
    static void populateSpeakerMode(Stream *stream, std::vector<std::pair<int, int>> &ckv);

private:
    static int getSpeakerMode(Stream *stream);

    void updateCalibration();

    static uint32_t sModeKey;
    static int sMusicMode;
    static int sVoiceMode;

    SpeakerViFeedback mViFeedback;
};

#endif

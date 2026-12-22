/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#ifndef AWINIC_SPEAKER_PROTECTION_H
#define AWINIC_SPEAKER_PROTECTION_H

#include "Device.h"
#include "SpeakerViFeedback.h"

#include <memory>

class Stream;

class AwinicSpeakerProtection : public Device
{
public:
    AwinicSpeakerProtection(struct pal_device *device, std::shared_ptr<ResourceManager> Rm);

    int32_t start() override;
    int32_t stop() override;

    static int getSpeakerMode(Stream *stream);

private:
    void updateCalibration();

    SpeakerViFeedback mViFeedback;
};

#endif

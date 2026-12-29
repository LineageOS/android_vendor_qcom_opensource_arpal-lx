/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#ifndef ADSP_SPEAKER_PROTECTION_SIA_H
#define ADSP_SPEAKER_PROTECTION_SIA_H

#include "AdspSpeakerProtection.h"

#include <memory>

class AdspSpeakerProtectionSia : public AdspSpeakerProtection
{
public:
    AdspSpeakerProtectionSia(struct pal_device *device, std::shared_ptr<ResourceManager> Rm);

private:
    void addCalibration() override;
};

#endif

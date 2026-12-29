/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#ifndef ADSP_SPEAKER_PROTECTION_TFA_H
#define ADSP_SPEAKER_PROTECTION_TFA_H

#include "AdspSpeakerProtection.h"

#include <memory>
#include <vector>

class AdspSpeakerProtectionTfa : public AdspSpeakerProtection
{
public:
    AdspSpeakerProtectionTfa(struct pal_device *device, std::shared_ptr<ResourceManager> Rm);

private:
    void addCalibration() override;
    std::vector<int> readR0();
    std::vector<int> readF0();
};

#endif

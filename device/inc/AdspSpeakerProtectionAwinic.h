/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#ifndef ADSP_SPEAKER_PROTECTION_AWINIC_H
#define ADSP_SPEAKER_PROTECTION_AWINIC_H

#include "AdspSpeakerProtection.h"

#include <cstdint>
#include <memory>
#include <vector>

class AdspSpeakerProtectionAwinic : public AdspSpeakerProtection
{
public:
    AdspSpeakerProtectionAwinic(struct pal_device *device, std::shared_ptr<ResourceManager> Rm);

private:
    struct Amp {
        uint32_t index;
        uint32_t channel;
    };

    void addCalibration() override;
    void findAmps();
    void addMessage(uint32_t id, uint32_t channel, int32_t value);
    void addSpeakerCalibration();
    void addVoltageOffsets();

    std::vector<Amp> mAmps;
    bool mSingleAmp;
};

#endif

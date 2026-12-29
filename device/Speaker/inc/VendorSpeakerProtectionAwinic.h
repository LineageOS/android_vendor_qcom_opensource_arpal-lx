/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#ifndef VENDOR_SPEAKER_PROTECTION_AWINIC_H
#define VENDOR_SPEAKER_PROTECTION_AWINIC_H

#include "VendorSpeakerProtection.h"

#include <cstdint>
#include <memory>
#include <vector>

class VendorSpeakerProtectionAwinic : public VendorSpeakerProtection
{
public:
    VendorSpeakerProtectionAwinic(struct pal_device *device, std::shared_ptr<ResourceManager> Rm);

private:
    struct Amp {
        uint32_t index;
        uint32_t channel;
    };

    bool addCalibration() override;
    void findAmps();
    void addMessage(uint32_t id, uint32_t channel, int32_t value);
    bool addSpeakerCalibration();
    void addCurrentSenseCompensation();

    std::vector<Amp> mAmps;
    bool mSingleAmp;
};

#endif

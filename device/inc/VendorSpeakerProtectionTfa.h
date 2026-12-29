/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#ifndef VENDOR_SPEAKER_PROTECTION_TFA_H
#define VENDOR_SPEAKER_PROTECTION_TFA_H

#include "VendorSpeakerProtection.h"

#include <memory>
#include <vector>

class VendorSpeakerProtectionTfa : public VendorSpeakerProtection
{
public:
    VendorSpeakerProtectionTfa(struct pal_device *device, std::shared_ptr<ResourceManager> Rm);

private:
    bool addCalibration() override;
    std::vector<int> readR0();
    std::vector<int> readF0();
};

#endif

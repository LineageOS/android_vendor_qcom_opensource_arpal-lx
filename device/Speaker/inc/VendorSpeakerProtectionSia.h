/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#ifndef VENDOR_SPEAKER_PROTECTION_SIA_H
#define VENDOR_SPEAKER_PROTECTION_SIA_H

#include "VendorSpeakerProtection.h"

#include <memory>
#include <set>

class VendorSpeakerProtectionSia : public VendorSpeakerProtection
{
public:
    VendorSpeakerProtectionSia(struct pal_device *device, std::shared_ptr<ResourceManager> Rm);

private:
    enum class MessageVersion {
        UNKNOWN,
        V2,
        V3,
        V3_6,
    };

    void addCalibration() override;
    void addRunningParams() override;
    static std::set<MessageVersion> findMessageVersions(const char *pattern);

    MessageVersion mMessageVersion;
};

#endif

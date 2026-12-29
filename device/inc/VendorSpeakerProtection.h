/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#ifndef VENDOR_SPEAKER_PROTECTION_H
#define VENDOR_SPEAKER_PROTECTION_H

#include "Device.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct pcm;

class VendorSpeakerProtection : public Device
{
public:
    int32_t start() override;
    int32_t stop() override;
    int close() override;
    void onStreamStarted() override;

protected:
    VendorSpeakerProtection(struct pal_device *device, std::shared_ptr<ResourceManager> Rm);

    virtual bool addCalibration() = 0;
    virtual void addRunningParams() {}
    void addParam(uint32_t paramId, const void *data, size_t size);
    static bool readCalibrationFile(const std::string &name, std::string &content,
                                    bool required = true);
    static std::vector<int> readCalibrationValues(const std::string &name, bool required = true);

    uint32_t mViChannels;

private:
    int startViFeedback();
    void stopViFeedback();
    bool updateParams();

    uint32_t mMiid;
    std::vector<uint8_t> mParams;

    uint32_t mViBitWidth;
    struct pcm *mTxPcm;
    std::vector<int> mPcmDevIdTx;
    std::string mViBackEndName;
    std::string mViSndDevice;
};

#endif

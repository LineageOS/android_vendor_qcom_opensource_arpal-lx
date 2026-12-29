/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#ifndef ADSP_SPEAKER_PROTECTION_H
#define ADSP_SPEAKER_PROTECTION_H

#include "Device.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct mixer;
struct pcm;

class AdspSpeakerProtection : public Device
{
public:
    int32_t start() override;
    int32_t stop() override;

protected:
    AdspSpeakerProtection(struct pal_device *device, std::shared_ptr<ResourceManager> Rm);

    virtual void addCalibration() = 0;
    void addParam(uint32_t paramId, const void *data, size_t size);
    static bool readCalibrationFile(const std::string &name, std::string &content);
    static std::vector<int> readCalibrationValues(const std::string &name, size_t maxCount);

    struct mixer *mHwMixer;
    struct mixer *mVirtualMixer;

private:
    int startViFeedback();
    void stopViFeedback();
    void updateParams();

    uint32_t mMiid;
    std::vector<uint8_t> mParams;

    uint32_t mViChannels;
    uint32_t mViBitWidth;
    struct pcm *mTxPcm;
    std::vector<int> mPcmDevIdTx;
    std::string mViBackEndName;
    std::string mViSndDevice;
};

#endif

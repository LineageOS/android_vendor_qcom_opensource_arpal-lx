/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#ifndef SPEAKER_VI_FEEDBACK_H
#define SPEAKER_VI_FEEDBACK_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct mixer;
struct pcm;
class ResourceManager;

class SpeakerViFeedback
{
public:
    explicit SpeakerViFeedback(std::shared_ptr<ResourceManager> Rm);

    int start();
    void stop();

private:
    std::shared_ptr<ResourceManager> rm;
    uint32_t mViChannels;
    uint32_t mViSampleRate;
    uint32_t mViBitWidth;
    struct mixer *mVirtMixer;
    struct pcm *mTxPcm;
    std::vector<int> mPcmDevIdTx;
    std::string mViBackEndName;
    std::string mViSndDevice;
};

#endif

/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#define LOG_TAG "PAL: SpeakerViFeedback"

#include "SpeakerViFeedback.h"

#include <climits>
#include <cstdlib>
#include <sstream>

#include <agm/agm_api.h>
#include <tinyalsa/asoundlib.h>

#include "PalAudioRoute.h"
#include "PayloadBuilder.h"
#include "ResourceManager.h"
#include "SessionAgm.h"
#include "SessionAlsaUtils.h"

#define VI_DEFAULT_CHANNELS 2
#define VI_DEFAULT_SAMPLE_RATE 48000
#define VI_DEFAULT_BIT_WIDTH 32
#define VI_PERIOD_SIZE 256
#define VI_PERIOD_COUNT 4

SpeakerViFeedback::SpeakerViFeedback(std::shared_ptr<ResourceManager> Rm)
    : rm(Rm),
      mVirtMixer(nullptr),
      mTxPcm(nullptr)
{
    if (rm->getVirtualAudioMixer(&mVirtMixer))
        PAL_ERR(LOG_TAG, "Failed to get the virtual mixer");

    struct pal_device_info viInfo = {};
    rm->getDeviceInfo(PAL_DEVICE_IN_VI_FEEDBACK, PAL_STREAM_PROXY, "", &viInfo);
    mViChannels = viInfo.channels ? viInfo.channels : VI_DEFAULT_CHANNELS;
    mViSampleRate = viInfo.samplerate ? viInfo.samplerate : VI_DEFAULT_SAMPLE_RATE;
    mViBitWidth = viInfo.bit_width ? viInfo.bit_width : VI_DEFAULT_BIT_WIDTH;
    mViSndDevice = viInfo.sndDevName;
}

static enum pcm_format getViPcmFormat(uint32_t bitWidth)
{
    switch (bitWidth) {
        case 16:
            return PCM_FORMAT_S16_LE;
        case 24:
            return PCM_FORMAT_S24_LE;
        case 32:
            return PCM_FORMAT_S32_LE;
        default:
            PAL_ERR(LOG_TAG, "Unsupported VI bit width %u, using 32", bitWidth);
            return PCM_FORMAT_S32_LE;
    }
}

int SpeakerViFeedback::start()
{
    uint32_t devicePropId[] = {0x08000010, 1, 0x2};
    std::vector<std::pair<int, int>> keyVector, calVector;
    struct agmMetaData deviceMetaData(nullptr, 0);
    struct audio_route *audioRoute = nullptr;
    struct pal_stream_attributes sAttr = {};
    struct pal_device device = {};
    struct pcm_config config = {};
    struct mixer_ctl *ctl;
    std::ostringstream metadataCtl, connectCtl;
    int ret;

    uint32_t channels = mViChannels;
    if (channels != 1 && channels != 2 && channels != 4 && channels != 8) {
        PAL_ERR(LOG_TAG, "Unsupported VI channel count %u, using 2", channels);
        channels = 2;
    }

    ret = rm->getAudioRoute(&audioRoute);
    if (ret) {
        PAL_ERR(LOG_TAG, "Failed to get the audio route, status %d", ret);
        return ret;
    }

    device.id = PAL_DEVICE_IN_VI_FEEDBACK;
    rm->getBackendName(device.id, mViBackEndName);
    if (mViBackEndName.empty()) {
        PAL_ERR(LOG_TAG, "Failed to get the VI backend name");
        return -EINVAL;
    }

    device.config.ch_info.channels = channels;
    for (uint32_t i = 0; i < channels; i++)
        device.config.ch_info.ch_map[i] = PAL_CHMAP_CHANNEL_FL + i;
    device.config.sample_rate = mViSampleRate;
    device.config.bit_width = mViBitWidth;
    device.config.aud_fmt_id = rm->getAudioFmt(mViBitWidth);

    ret = PayloadBuilder::getDeviceKV(device.id, keyVector);
    if (ret) {
        PAL_ERR(LOG_TAG, "Failed to get the VI device KV, status %d", ret);
        return ret;
    }

    SessionAlsaUtils::getAgmMetaData(keyVector, calVector, (struct prop_data *)devicePropId,
                                     deviceMetaData);
    if (!deviceMetaData.size) {
        PAL_ERR(LOG_TAG, "VI device metadata is zero");
        return -ENOMEM;
    }

    metadataCtl << mViBackEndName << " metadata";
    ctl = mixer_get_ctl_by_name(mVirtMixer, metadataCtl.str().data());
    if (!ctl) {
        PAL_ERR(LOG_TAG, "Invalid mixer control %s", metadataCtl.str().data());
        free(deviceMetaData.buf);
        return -EINVAL;
    }

    ret = mixer_ctl_set_array(ctl, deviceMetaData.buf, deviceMetaData.size);
    free(deviceMetaData.buf);
    deviceMetaData.buf = nullptr;
    if (ret) {
        PAL_ERR(LOG_TAG, "Failed to set the VI metadata, status %d", ret);
        return ret;
    }

    ret = SessionAlsaUtils::setDeviceMediaConfig(rm, mViBackEndName, &device);
    if (ret) {
        PAL_ERR(LOG_TAG, "Failed to set the VI media config, status %d", ret);
        return ret;
    }

    sAttr.type = PAL_STREAM_LOW_LATENCY;
    sAttr.direction = PAL_AUDIO_INPUT_OUTPUT;
    mPcmDevIdTx = rm->allocateFrontEndIds(sAttr, TX_HOSTLESS);
    if (mPcmDevIdTx.empty()) {
        PAL_ERR(LOG_TAG, "Failed to allocate the VI front end");
        return -ENOSYS;
    }

    connectCtl << "PCM" << mPcmDevIdTx.at(0) << " connect";
    ctl = mixer_get_ctl_by_name(mVirtMixer, connectCtl.str().data());
    if (!ctl) {
        PAL_ERR(LOG_TAG, "Invalid mixer control %s", connectCtl.str().data());
        ret = -EINVAL;
        goto err_free_fe;
    }

    ret = mixer_ctl_set_enum_by_string(ctl, mViBackEndName.c_str());
    if (ret) {
        PAL_ERR(LOG_TAG, "Failed to connect the VI path, status %d", ret);
        goto err_free_fe;
    }

    enableDevice(audioRoute, const_cast<char *>(mViSndDevice.c_str()));

    config.rate = mViSampleRate;
    config.channels = channels;
    config.format = getViPcmFormat(mViBitWidth);
    config.period_size = VI_PERIOD_SIZE;
    config.period_count = VI_PERIOD_COUNT;
    config.start_threshold = 0;
    config.stop_threshold = INT_MAX;
    config.silence_threshold = 0;

    mTxPcm = pcm_open(rm->getVirtualSndCard(), mPcmDevIdTx.at(0), PCM_IN, &config);
    if (!mTxPcm || !pcm_is_ready(mTxPcm)) {
        PAL_ERR(LOG_TAG, "Failed to open the VI pcm");
        ret = -EIO;
        goto err_close;
    }

    if (pcm_start(mTxPcm) < 0) {
        PAL_ERR(LOG_TAG, "Failed to start the VI pcm");
        ret = -EIO;
        goto err_close;
    }

    PAL_INFO(LOG_TAG, "VI path started on pcm %d", mPcmDevIdTx.at(0));
    return 0;

err_close:
    stop();
    return ret;

err_free_fe:
    rm->freeFrontEndIds(mPcmDevIdTx, sAttr, TX_HOSTLESS);
    mPcmDevIdTx.clear();
    return ret;
}

void SpeakerViFeedback::stop()
{
    uint32_t devicePropId[] = {0x08000010, 2, 0x2, 0x5};
    std::vector<std::pair<int, int>> emptyKV;
    struct agmMetaData deviceMetaData(nullptr, 0);
    struct audio_route *audioRoute = nullptr;
    struct pal_stream_attributes sAttr = {};
    struct mixer_ctl *ctl;

    if (mPcmDevIdTx.empty())
        return;

    if (mTxPcm)
        pcm_stop(mTxPcm);

    std::ostringstream disconnectCtl, metadataCtl;
    disconnectCtl << "PCM" << mPcmDevIdTx.at(0) << " disconnect";
    ctl = mixer_get_ctl_by_name(mVirtMixer, disconnectCtl.str().data());
    if (ctl)
        mixer_ctl_set_enum_by_string(ctl, mViBackEndName.c_str());

    SessionAlsaUtils::getAgmMetaData(emptyKV, emptyKV, (struct prop_data *)devicePropId,
                                     deviceMetaData);
    metadataCtl << mViBackEndName << " metadata";
    ctl = mixer_get_ctl_by_name(mVirtMixer, metadataCtl.str().data());
    if (ctl && deviceMetaData.size)
        mixer_ctl_set_array(ctl, deviceMetaData.buf, deviceMetaData.size);
    free(deviceMetaData.buf);

    if (mTxPcm)
        pcm_close(mTxPcm);
    mTxPcm = nullptr;

    sAttr.type = PAL_STREAM_LOW_LATENCY;
    sAttr.direction = PAL_AUDIO_INPUT_OUTPUT;
    rm->freeFrontEndIds(mPcmDevIdTx, sAttr, TX_HOSTLESS);
    mPcmDevIdTx.clear();

    if (!rm->getAudioRoute(&audioRoute))
        disableDevice(audioRoute, const_cast<char *>(mViSndDevice.c_str()));
}

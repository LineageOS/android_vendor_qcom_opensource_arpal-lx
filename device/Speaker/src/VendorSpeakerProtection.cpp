/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#define LOG_TAG "PAL: VendorSpeakerProtection"

#include "VendorSpeakerProtection.h"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#include <android-base/file.h>
#include <android-base/parseint.h>
#include <tinyalsa/asoundlib.h>

#include "PalAudioRoute.h"
#include "PayloadBuilder.h"
#include "ResourceManager.h"
#include "SessionAR.h"
#include "SessionAgm.h"
#include "SessionAlsaUtils.h"
#include "Stream.h"
#include "apm_api.h"
#include "gsl_subgraph_driver_props.h"
#include "kvh2xml.h"

#define VI_FEEDBACK_DEFAULT_CHANNELS 2
#define VI_FEEDBACK_DEFAULT_BIT_WIDTH 32
#define VI_FEEDBACK_PERIOD_SIZE 256
#define VI_FEEDBACK_PERIOD_COUNT 4

#define CALIBRATION_FILE_FIELD_SIZE 10

VendorSpeakerProtection::VendorSpeakerProtection(struct pal_device *device,
                                                 std::shared_ptr<ResourceManager> Rm)
    : Device(device, Rm),
      mMiid(0),
      mTxPcm(nullptr)
{
    struct pal_device_info viInfo = {};
    rm->getDeviceInfo(PAL_DEVICE_IN_VI_FEEDBACK, PAL_STREAM_PROXY, "", &viInfo);
    mViChannels = viInfo.channels ? viInfo.channels : VI_FEEDBACK_DEFAULT_CHANNELS;
    mViBitWidth = viInfo.bit_width ? viInfo.bit_width : VI_FEEDBACK_DEFAULT_BIT_WIDTH;
    mViSndDevice = viInfo.sndDevName;
}

void VendorSpeakerProtection::addParam(uint32_t paramId, const void *data, size_t size)
{
    std::vector<uint8_t> param(PAL_ALIGN_8BYTE(sizeof(struct apm_module_param_data_t) + size));
    auto *header = reinterpret_cast<struct apm_module_param_data_t *>(param.data());

    header->module_instance_id = mMiid;
    header->param_id = paramId;
    header->param_size = size;
    memcpy(param.data() + sizeof(*header), data, size);
    mParams.insert(mParams.end(), param.begin(), param.end());
}

bool VendorSpeakerProtection::readCalibrationFile(const std::string &name, std::string &content,
                                                  bool required)
{
    static const char *const paths[] = {
        "/odm/firmware/",
        "/vendor/firmware/",
    };

    for (const char *path : paths) {
        if (android::base::ReadFileToString(path + name, &content, true))
            return true;
        if (errno != ENOENT) {
            PAL_ERR(LOG_TAG, "Failed to read %s%s: %s", path, name.c_str(), strerror(errno));
        }
    }

    if (required)
        PAL_ERR(LOG_TAG, "No calibration file %s", name.c_str());
    content.clear();

    return false;
}

std::vector<int> VendorSpeakerProtection::readCalibrationValues(const std::string &name,
                                                                bool required)
{
    std::string content;

    readCalibrationFile(name, content, required);

    std::vector<int> binaryValues(content.size() / sizeof(int));
    memcpy(binaryValues.data(), content.data(), binaryValues.size() * sizeof(int));

    const auto first = std::ranges::find_if(binaryValues, [](int value) { return value != 0; });
    const bool isBinary = first != binaryValues.end() && *first > 0 && *first <= UINT16_MAX;
    if (isBinary)
        return binaryValues;

    std::vector<int> values(content.size() / CALIBRATION_FILE_FIELD_SIZE);
    for (size_t i = 0; i < values.size(); i++) {
        android::base::ParseInt(content.substr(i * CALIBRATION_FILE_FIELD_SIZE,
                                               CALIBRATION_FILE_FIELD_SIZE), &values[i]);
    }

    return values;
}

int VendorSpeakerProtection::startViFeedback()
{
    uint32_t devicePropId[] = {SUB_GRAPH_PROP_ID_SG_TYPE, 1, SUB_GRAPH_TYPE_DEVICE};
    std::vector<std::pair<int, int>> keyVector, calVector;
    struct agmMetaData deviceMetaData(nullptr, 0);
    struct pal_stream_attributes sAttr = {};
    struct pal_device device = {};
    struct pcm_config config = {};
    struct mixer_ctl *ctl;
    std::ostringstream metadataCtl, connectCtl;
    int ret;

    device.id = PAL_DEVICE_IN_VI_FEEDBACK;
    rm->getBackendName(device.id, mViBackEndName);
    if (mViBackEndName.empty()) {
        PAL_ERR(LOG_TAG, "Failed to get the VI backend name");
        return -EINVAL;
    }

    device.config.ch_info.channels = mViChannels;
    device.config.sample_rate = deviceAttr.config.sample_rate;
    device.config.bit_width = mViBitWidth;
    device.config.aud_fmt_id = rm->getAudioFmt(mViBitWidth);

    ret = PayloadBuilder::getDeviceKV(device.id, keyVector);
    if (ret) {
        PAL_ERR(LOG_TAG, "Failed to get the VI device KV, status %d", ret);
        return ret;
    }

    calVector.push_back({SPK_PRO_VI_MAP, mViChannels > 1 ? STEREO_SPKR : RIGHT_SPKR});

    SessionAlsaUtils::getAgmMetaData(keyVector, calVector, (struct prop_data *)devicePropId,
                                     deviceMetaData);
    if (!deviceMetaData.size) {
        PAL_ERR(LOG_TAG, "VI device metadata is zero");
        return -ENOMEM;
    }

    metadataCtl << mViBackEndName << " metadata";
    ctl = mixer_get_ctl_by_name(virtualMixerHandle, metadataCtl.str().data());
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

    ret = setMediaConfig(rm, mViBackEndName, &device);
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
    ctl = mixer_get_ctl_by_name(virtualMixerHandle, connectCtl.str().data());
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

    config.rate = deviceAttr.config.sample_rate;
    config.channels = mViChannels;
    config.format = PCM_FORMAT_S32_LE;
    config.period_size = VI_FEEDBACK_PERIOD_SIZE;
    config.period_count = VI_FEEDBACK_PERIOD_COUNT;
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
    stopViFeedback();
    return ret;

err_free_fe:
    rm->freeFrontEndIds(mPcmDevIdTx, sAttr, TX_HOSTLESS);
    mPcmDevIdTx.clear();

    return ret;
}

void VendorSpeakerProtection::stopViFeedback()
{
    uint32_t devicePropId[] = {SUB_GRAPH_PROP_ID_SG_TYPE, 2, SUB_GRAPH_TYPE_DEVICE,
                               SUB_GRAPH_TYPE_DEVCICE_PP};
    std::vector<std::pair<int, int>> emptyKV;
    struct agmMetaData deviceMetaData(nullptr, 0);
    struct pal_stream_attributes sAttr = {};
    struct mixer_ctl *ctl;

    if (mPcmDevIdTx.empty())
        return;

    if (mTxPcm && pcm_is_ready(mTxPcm))
        pcm_stop(mTxPcm);

    std::ostringstream disconnectCtl, metadataCtl;
    disconnectCtl << "PCM" << mPcmDevIdTx.at(0) << " disconnect";
    ctl = mixer_get_ctl_by_name(virtualMixerHandle, disconnectCtl.str().data());
    if (ctl)
        mixer_ctl_set_enum_by_string(ctl, mViBackEndName.c_str());

    SessionAlsaUtils::getAgmMetaData(emptyKV, emptyKV, (struct prop_data *)devicePropId,
                                     deviceMetaData);
    metadataCtl << mViBackEndName << " metadata";
    ctl = mixer_get_ctl_by_name(virtualMixerHandle, metadataCtl.str().data());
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

    disableDevice(audioRoute, const_cast<char *>(mViSndDevice.c_str()));
}

bool VendorSpeakerProtection::updateParams()
{
    std::vector<Stream *> activeStreams;
    std::string backEndName;
    Session *session = nullptr;

    free(customPayload);
    customPayload = nullptr;
    customPayloadSize = 0;
    mParams.clear();
    mMiid = 0;

    std::shared_ptr<Device> dev = Device::getInstance(&deviceAttr, rm);
    if (rm->getActiveStream_l(activeStreams, dev) || activeStreams.empty()) {
        PAL_ERR(LOG_TAG, "No active stream available");
        return true;
    }

    rm->getBackendName(deviceAttr.id, backEndName);
    for (Stream *stream : activeStreams) {
        stream->getAssociatedSession(&session);
        auto *sessionAr = dynamic_cast<SessionAR *>(session);
        if (sessionAr && !sessionAr->getMIID(backEndName.c_str(), MODULE_SP, &mMiid))
            break;
        mMiid = 0;
    }
    if (!mMiid) {
        PAL_ERR(LOG_TAG, "Failed to get the SP module miid");
        return true;
    }

    if (!addCalibration())
        return false;
    if (!mParams.empty())
        updateCustomPayload(mParams.data(), mParams.size());

    return true;
}

int32_t VendorSpeakerProtection::start()
{
    std::lock_guard<std::mutex> lock(mDeviceMutex);

    const bool firstStart = deviceStartStopCount == 0;
    if (firstStart) {
        const bool isCalibrated = updateParams();
        if (!isCalibrated || startViFeedback()) {
            PAL_ERR(LOG_TAG, "Speaker protection failed, %s",
                    isCalibrated ? "VI feedback unavailable" : "no valid calibration found");
            return -EINVAL;
        }
    }

    int32_t ret = start_l();
    if (ret && firstStart) {
        stop_l();
        stopViFeedback();
    }

    return ret;
}

int32_t VendorSpeakerProtection::stop()
{
    std::lock_guard<std::mutex> lock(mDeviceMutex);

    int32_t ret = stop_l();
    if (deviceStartStopCount == 0)
        stopViFeedback();

    return ret;
}

int VendorSpeakerProtection::close()
{
    int ret = Device::close();

    std::lock_guard<std::mutex> lock(mDeviceMutex);
    if (deviceStartStopCount == 0)
        stopViFeedback();

    return ret;
}

void VendorSpeakerProtection::onStreamStarted()
{
    std::lock_guard<std::mutex> lock(mDeviceMutex);

    if (!mMiid || mPcmDevIdTx.empty())
        return;

    mParams.clear();
    addRunningParams();
    if (mParams.empty())
        return;

    int ret = SessionAlsaUtils::setMixerParameter(virtualMixerHandle, mPcmDevIdTx.at(0),
                                                  mParams.data(), mParams.size());
    if (ret)
        PAL_ERR(LOG_TAG, "Failed to set the running params, status %d", ret);
}

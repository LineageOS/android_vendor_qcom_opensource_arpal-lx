/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#define LOG_TAG "PAL: OplusRecordListener"

#include "OplusRecordListener.h"

#include <chrono>
#include <string>
#include <unistd.h>

#include <aidl/vendor/oplus/hardware/charger/ICharger.h>
#include <android/binder_manager.h>

#include "PalCommon.h"

using aidl::vendor::oplus::hardware::charger::ICharger;

#define WIRELESS_CHARGER_NODE "/sys/class/power_supply/wireless"

#define WIRELESS_MODE_NORMAL "3"
#define WIRELESS_MODE_QUIET "4"

#define RECORD_STOP_DELAY std::chrono::seconds(2)

OplusRecordListener &OplusRecordListener::get()
{
    static OplusRecordListener listener;
    return listener;
}

OplusRecordListener::OplusRecordListener()
{
    if (!access(WIRELESS_CHARGER_NODE, F_OK))
        mThread = std::thread(&OplusRecordListener::threadLoop, this);
}

OplusRecordListener::~OplusRecordListener()
{
    {
        std::lock_guard<std::mutex> lock(mMutex);
        mExit = true;
    }
    mCv.notify_all();
    if (mThread.joinable())
        mThread.join();
}

void OplusRecordListener::setRecording(bool recording)
{
    if (!mThread.joinable())
        return;

    {
        std::lock_guard<std::mutex> lock(mMutex);
        mRecording = recording;
    }
    mCv.notify_all();
}

static void setWirelessMode(const char *mode)
{
    const std::string instance = std::string(ICharger::descriptor) + "/default";
    int32_t result = 0;

    std::shared_ptr<ICharger> charger = ICharger::fromBinder(
            ndk::SpAIBinder(AServiceManager_checkService(instance.c_str())));
    if (!charger) {
        PAL_ERR(LOG_TAG, "Failed to get the charger service");
        return;
    }

    PAL_INFO(LOG_TAG, "Wireless charger mode %s", mode);
    if (!charger->setWirelessUserSleepMode(mode, &result).isOk() || result < 0)
        PAL_ERR(LOG_TAG, "Failed to set the wireless charger mode %s", mode);
}

void OplusRecordListener::threadLoop()
{
    std::unique_lock<std::mutex> lock(mMutex);
    bool applied = false;

    while (!mExit) {
        if (mRecording == applied) {
            mCv.wait(lock);
            continue;
        }

        if (!mRecording &&
            mCv.wait_for(lock, RECORD_STOP_DELAY, [this] { return mExit || mRecording; })) {
            applied = false;
            continue;
        }

        applied = mRecording;
        lock.unlock();
        setWirelessMode(applied ? WIRELESS_MODE_QUIET : WIRELESS_MODE_NORMAL);
        lock.lock();
    }
}

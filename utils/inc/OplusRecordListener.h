/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#ifndef OPLUS_RECORD_LISTENER_H
#define OPLUS_RECORD_LISTENER_H

#include <condition_variable>
#include <mutex>
#include <thread>

class OplusRecordListener
{
public:
    static OplusRecordListener &get();

    void setRecording(bool recording);

private:
    OplusRecordListener();
    ~OplusRecordListener();

    void threadLoop();

    bool mRecording = false;
    bool mExit = false;
    std::mutex mMutex;
    std::condition_variable mCv;
    std::thread mThread;
};

#endif

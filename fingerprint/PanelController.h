/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <android-base/file.h>
#include <android-base/logging.h>
#include <fcntl.h>
#include <sys/ioctl.h>

#include <display/drm/sde_drm.h>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace aidl::android::hardware::biometrics::fingerprint {

enum HBM_STATE { OFF = 0, ON = 2 };

class PanelController {
  public:
    PanelController();
    ~PanelController();

    // An authenticate/enroll/detect operation started or finished. HBM is only allowed while an
    // operation is running, so a pointer down racing with the operation end can't turn it back
    // on after the framework stopped sending pointer up events.
    void startOperation();
    void endOperation();

    void enableHighBrightFod();
    void disableHighBrightFod();

    // Turns HBM off without touching any state, for use right before the process exits.
    static void forceOff();

  private:
    void setHbmStateLocked(int state);
    void watchdogLoop();

    std::mutex mMutex;
    std::condition_variable mCv;
    std::chrono::steady_clock::time_point mDeadline;
    bool mOperationActive = false;
    bool mExit = false;
    int mHbmState = OFF;
    // Must be the last member: the thread starts in the constructor and uses the ones above.
    std::thread mWatchdog;
};

}  // namespace aidl::android::hardware::biometrics::fingerprint

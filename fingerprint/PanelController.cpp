/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include "PanelController.h"

namespace aidl::android::hardware::biometrics::fingerprint {

// A capture takes a few hundred ms. If HBM is still on after this, a pointer up or a terminal
// callback got lost. Turn it off: while HBM is on, the panel driver ignores backlight updates.
static constexpr auto kHbmTimeout = std::chrono::seconds(3);

PanelController::PanelController() : mWatchdog(&PanelController::watchdogLoop, this) {}

PanelController::~PanelController() {
    {
        std::lock_guard<std::mutex> lock(mMutex);
        mExit = true;
    }
    mCv.notify_all();
    mWatchdog.join();
}

void PanelController::startOperation() {
    std::lock_guard<std::mutex> lock(mMutex);
    mOperationActive = true;
}

void PanelController::endOperation() {
    std::lock_guard<std::mutex> lock(mMutex);
    mOperationActive = false;
    if (mHbmState != OFF) {
        setHbmStateLocked(OFF);
    }
}

void PanelController::enableHighBrightFod() {
    std::lock_guard<std::mutex> lock(mMutex);
    if (!mOperationActive) {
        LOG(WARNING) << "Ignoring HBM request, no operation in progress";
        return;
    }
    if (mHbmState != ON) {
        setHbmStateLocked(ON);
    }
    mDeadline = std::chrono::steady_clock::now() + kHbmTimeout;
    mCv.notify_all();
}

void PanelController::disableHighBrightFod() {
    std::lock_guard<std::mutex> lock(mMutex);
    if (mHbmState != OFF) {
        setHbmStateLocked(OFF);
    }
}

void PanelController::forceOff() {
    struct panel_param_info param_info;
    int32_t node = open("/dev/dri/card0", O_RDWR);
    if (node < 0) {
        return;
    }
    param_info.param_idx = PARAM_HBM;
    param_info.value = OFF;
    ioctl(node, DRM_IOCTL_SET_PANEL_FEATURE, &param_info);
    close(node);
}

void PanelController::setHbmStateLocked(int state) {
    struct panel_param_info param_info;
    int32_t node = open("/dev/dri/card0", O_RDWR);
    int32_t ret = 0;

    if (node < 0) {
        LOG(ERROR) << "Failed to get card0!";
        return;
    }

    param_info.param_idx = PARAM_HBM;
    param_info.value = state;

    ret = ioctl(node, DRM_IOCTL_SET_PANEL_FEATURE, &param_info);
    close(node);

    if (ret < 0) {
        // Keep the old state so that the next disable request retries.
        PLOG(ERROR) << "Failed to set HBM state " << state;
        return;
    }

    LOG(INFO) << "HBM state set successfully. New state: " << state;
    mHbmState = state;
}

void PanelController::watchdogLoop() {
    std::unique_lock<std::mutex> lock(mMutex);
    while (!mExit) {
        if (mHbmState == OFF) {
            mCv.wait(lock);
            continue;
        }
        if (mCv.wait_until(lock, mDeadline) == std::cv_status::timeout &&
            mHbmState != OFF && std::chrono::steady_clock::now() >= mDeadline) {
            LOG(WARNING) << "HBM still on after timeout, turning it off";
            setHbmStateLocked(OFF);
            if (mHbmState != OFF) {
                // The ioctl failed, retry a bit later.
                mDeadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
            }
        }
    }
}

}  // namespace aidl::android::hardware::biometrics::fingerprint

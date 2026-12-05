/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

// Torch strength for spring.
//
// The camera HAL only reports one torch level, so the camera service never shows the strength
// slider. The torch LED is a GPIO flash driver (led:torch) that accepts exactly three values:
// 0 (off), 1 (low) and 2 (high). The camera service calls the functions below (see
// CameraProviderExtension.h in frameworks/av) after the HAL has switched the torch on or off.
//
// Level 1 is the HAL's own torch and is left alone unless high was applied before. Level 2 is
// written to the LED node and stays until the torch is switched off or the level is changed.

#define LOG_TAG "CameraProviderExtensionSpring"

#include <errno.h>
#include <fcntl.h>
#include <log/log.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <mutex>

namespace {

constexpr const char* kTorchNode = "/sys/class/leds/led:torch/brightness";

constexpr int32_t kLevelLow = 1;
constexpr int32_t kLevelHigh = 2;
constexpr int32_t kDefaultLevel = kLevelLow;
constexpr int32_t kMaxLevel = kLevelHigh;

std::mutex gLock;
bool gTorchOn = false;
int32_t gLevel = kDefaultLevel;
bool gHighApplied = false;

bool writeNode(int value) {
    int fd = open(kTorchNode, O_WRONLY | O_CLOEXEC);
    if (fd < 0) {
        ALOGE("Cannot open %s: %s", kTorchNode, strerror(errno));
        return false;
    }
    char buf[8];
    int len = snprintf(buf, sizeof(buf), "%d", value);
    ssize_t written = write(fd, buf, len);
    int err = errno;
    close(fd);
    if (written != len) {
        ALOGE("Cannot write %d to %s: %s", value, kTorchNode, strerror(err));
        return false;
    }
    return true;
}

}  // anonymous namespace

bool supportsTorchStrengthControlExt() {
    // Without write access (init or SELinux not set up) the camera service falls back to the
    // single level of the HAL.
    return access(kTorchNode, W_OK) == 0;
}

int32_t getTorchDefaultStrengthLevelExt() {
    return kDefaultLevel;
}

int32_t getTorchMaxStrengthLevelExt() {
    // The camera service uses this for the characteristics even when the extension is not
    // supported, so report a single level then, or the UI offers a level that cannot be set.
    return supportsTorchStrengthControlExt() ? kMaxLevel : kLevelLow;
}

int32_t getTorchStrengthLevelExt() {
    std::lock_guard<std::mutex> lock(gLock);
    return gTorchOn ? gLevel : kDefaultLevel;
}

void setTorchStrengthLevelExt(int32_t torchStrength, bool enabled) {
    std::lock_guard<std::mutex> lock(gLock);

    if (!enabled) {
        gTorchOn = false;
        gLevel = kDefaultLevel;
        if (gHighApplied) {
            writeNode(0);
            gHighApplied = false;
        }
        return;
    }

    gTorchOn = true;
    int32_t level = torchStrength < kLevelLow ? kLevelLow
            : (torchStrength > kMaxLevel ? kMaxLevel : torchStrength);

    if (level == kLevelHigh) {
        if (writeNode(kLevelHigh)) {
            gHighApplied = true;
            gLevel = kLevelHigh;
        } else {
            gLevel = kLevelLow;
        }
        return;
    }

    // Coming down from high: write low. Switched on straight at low: the HAL's own torch is
    // already lit, so nothing is written.
    if (gHighApplied && writeNode(kLevelLow)) {
        gHighApplied = false;
    }
    gLevel = kLevelLow;
}

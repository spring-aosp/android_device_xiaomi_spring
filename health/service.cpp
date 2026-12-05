// SPDX-License-Identifier: Apache-2.0

#include "ChargingControl.h"

#include <aidl/vendor/lineage/health/BnFastCharge.h>
#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/strings.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <unistd.h>

#include <optional>
#include <string>

namespace {

using aidl::vendor::lineage::health::BnFastCharge;
using aidl::vendor::lineage::health::ChargingControl;
using aidl::vendor::lineage::health::FastChargeMode;
using ndk::ScopedAStatus;

constexpr char kRestrictCharging[] = "/sys/class/qcom-battery/restrict_chg";
constexpr char kRestrictedCurrent[] = "/sys/class/qcom-battery/restrict_cur";
constexpr char kSlowCurrentUa[] = "1000000";
constexpr char kFastCurrentUa[] = "3000000";

std::optional<bool> readRestrictionEnabled() {
    std::string value;
    if (!android::base::ReadFileToString(kRestrictCharging, &value)) {
        return std::nullopt;
    }
    value = android::base::Trim(value);
    if (value == "1" || value == "0") {
        return value == "1";
    }
    return std::nullopt;
}

bool writeNode(const char* path, const char* value) {
    if (android::base::WriteStringToFile(value, path)) {
        return true;
    }
    PLOG(ERROR) << "Failed to write " << path;
    return false;
}

class FastCharge : public BnFastCharge {
  public:
    ScopedAStatus getSupportedFastChargeModes(int64_t* modes) override {
        *modes = 0;
        if (access(kRestrictCharging, R_OK | W_OK) == 0 &&
            access(kRestrictedCurrent, R_OK | W_OK) == 0) {
            *modes = static_cast<int64_t>(FastChargeMode::NONE) |
                     static_cast<int64_t>(FastChargeMode::FAST_CHARGE) |
                     static_cast<int64_t>(FastChargeMode::SUPER_FAST_CHARGE);
        }
        return ScopedAStatus::ok();
    }

    ScopedAStatus getFastChargeMode(FastChargeMode* mode) override {
        const auto enabled = readRestrictionEnabled();
        if (!enabled.has_value()) {
            return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
        }
        if (!*enabled) {
            *mode = FastChargeMode::SUPER_FAST_CHARGE;
            return ScopedAStatus::ok();
        }

        std::string current;
        if (!android::base::ReadFileToString(kRestrictedCurrent, &current)) {
            return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
        }
        current = android::base::Trim(current);
        if (current == kSlowCurrentUa) {
            *mode = FastChargeMode::NONE;
        } else if (current == kFastCurrentUa) {
            *mode = FastChargeMode::FAST_CHARGE;
        } else {
            return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
        }
        return ScopedAStatus::ok();
    }

    ScopedAStatus setFastChargeMode(FastChargeMode mode, FastChargeMode* applied) override {
        const auto enabled = readRestrictionEnabled();
        if (!enabled.has_value()) {
            return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
        }

        switch (mode) {
            case FastChargeMode::SUPER_FAST_CHARGE:
                if (*enabled && !writeNode(kRestrictCharging, "0")) {
                    return ScopedAStatus::fromServiceSpecificError(STATUS_UNKNOWN_ERROR);
                }
                break;
            case FastChargeMode::NONE:
            case FastChargeMode::FAST_CHARGE: {
                const char* current = mode == FastChargeMode::NONE ? kSlowCurrentUa : kFastCurrentUa;
                // Set the current before enabling the driver's restriction.
                if (!writeNode(kRestrictedCurrent, current) ||
                    (!*enabled && !writeNode(kRestrictCharging, "1"))) {
                    return ScopedAStatus::fromServiceSpecificError(STATUS_UNKNOWN_ERROR);
                }
                break;
            }
            default:
                return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
        }

        auto status = getFastChargeMode(applied);
        if (status.isOk() && *applied != mode) {
            return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
        }
        return status;
    }
};

}  // namespace

int main() {
    ABinderProcess_setThreadPoolMaxThreadCount(0);
    const auto chargingControl = ndk::SharedRefBase::make<ChargingControl>();
    const auto fastCharge = ndk::SharedRefBase::make<FastCharge>();

    const std::string controlInstance = std::string(ChargingControl::descriptor) + "/default";
    const std::string fastChargeInstance = std::string(FastCharge::descriptor) + "/default";

    CHECK_EQ(AServiceManager_addService(chargingControl->asBinder().get(), controlInstance.c_str()),
             STATUS_OK);
    CHECK_EQ(AServiceManager_addService(fastCharge->asBinder().get(), fastChargeInstance.c_str()),
             STATUS_OK);

    ABinderProcess_joinThreadPool();
    return EXIT_FAILURE;
}

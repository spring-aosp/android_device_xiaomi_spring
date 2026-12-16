/*
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Proximity from the touch controller.
 *
 * The DSP's virtual proximity sensor polls the touch driver about 35 times a second, and every
 * poll holds a wakeup source, so the device can't suspend while anything listens to it. The touch
 * controller raises an interrupt when the state changes, so this sensor sleeps in the driver until
 * that happens and the device can stay suspended in between.
 */

#include <android/hardware/sensors/2.1/types.h>
#include <fcntl.h>
#include <log/log.h>
#include <unistd.h>
#include <utils/SystemClock.h>

#include <cerrno>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#include "V2_1/SubHal.h"

using ::android::sp;
using ::android::hardware::Return;
using ::android::hardware::Void;
using ::android::hardware::hidl_handle;
using ::android::hardware::hidl_string;
using ::android::hardware::hidl_vec;
using ::android::hardware::sensors::V1_0::MetaDataEventType;
using ::android::hardware::sensors::V1_0::OperationMode;
using ::android::hardware::sensors::V1_0::RateLevel;
using ::android::hardware::sensors::V1_0::Result;
using ::android::hardware::sensors::V1_0::SensorFlagBits;
using ::android::hardware::sensors::V1_0::SharedMemInfo;
using ::android::hardware::sensors::V2_0::implementation::ScopedWakelock;
using ::android::hardware::sensors::V2_1::Event;
using ::android::hardware::sensors::V2_1::ISensors;
using ::android::hardware::sensors::V2_1::SensorInfo;
using ::android::hardware::sensors::V2_1::SensorType;
using ::android::hardware::sensors::V2_1::implementation::IHalProxyCallback;
using ::android::hardware::sensors::V2_1::implementation::ISensorsSubHal;

namespace {

constexpr char kNode[] = "/proc/tp_pocket_proximity";
constexpr float kMaxRange = 5.0f;
constexpr int32_t kHandle = 1;

class TouchProximitySubHal : public ISensorsSubHal {
  public:
    TouchProximitySubHal() { mThread = std::thread(&TouchProximitySubHal::threadLoop, this); }

    ~TouchProximitySubHal() {
        {
            std::lock_guard<std::mutex> lock(mLock);
            mQuit = true;
            mEnabled = false;
            if (mFd >= 0) (void)write(mFd, "0", 1);
        }
        mCv.notify_all();
        mThread.join();
    }

    const std::string getName() override { return "TouchProximitySubHal"; }

    Return<void> getSensorsList_2_1(ISensors::getSensorsList_2_1_cb _hidl_cb) override {
        SensorInfo info = {};
        info.sensorHandle = kHandle;
        info.name = "Touch Proximity Sensor Wakeup";
        info.vendor = "The LineageOS Project";
        info.version = 1;
        info.type = SensorType::PROXIMITY;
        info.typeAsString = "android.sensor.proximity";
        info.maxRange = kMaxRange;
        info.resolution = kMaxRange;
        info.power = 0.1f;
        info.minDelay = 0;
        info.maxDelay = 0;
        info.fifoReservedEventCount = 0;
        info.fifoMaxEventCount = 0;
        info.requiredPermission = "";
        info.flags = SensorFlagBits::ON_CHANGE_MODE | SensorFlagBits::WAKE_UP;
        _hidl_cb({info});
        return Void();
    }

    Return<Result> setOperationMode(OperationMode) override { return Result::OK; }

    Return<Result> activate(int32_t handle, bool enabled) override {
        if (handle != kHandle) return Result::BAD_VALUE;
        {
            std::lock_guard<std::mutex> lock(mLock);
            if (mEnabled == enabled) return Result::OK;
            mEnabled = enabled;
            // Releasing the request also wakes a read that is waiting in the driver.
            if (!enabled && mFd >= 0) (void)write(mFd, "0", 1);
        }
        mCv.notify_all();
        return Result::OK;
    }

    Return<Result> batch(int32_t handle, int64_t, int64_t) override {
        return handle == kHandle ? Result::OK : Result::BAD_VALUE;
    }

    Return<Result> flush(int32_t handle) override {
        if (handle != kHandle) return Result::BAD_VALUE;
        {
            std::lock_guard<std::mutex> lock(mLock);
            if (!mEnabled) return Result::BAD_VALUE;
        }
        Event event = {};
        event.sensorHandle = kHandle;
        event.sensorType = SensorType::META_DATA;
        event.u.meta.what = MetaDataEventType::META_DATA_FLUSH_COMPLETE;
        post(event);
        return Result::OK;
    }

    Return<Result> injectSensorData_2_1(const Event&) override { return Result::INVALID_OPERATION; }

    Return<void> registerDirectChannel(const SharedMemInfo&,
                                       ISensors::registerDirectChannel_cb _hidl_cb) override {
        _hidl_cb(Result::INVALID_OPERATION, -1);
        return Void();
    }

    Return<Result> unregisterDirectChannel(int32_t) override { return Result::INVALID_OPERATION; }

    Return<void> configDirectReport(int32_t, int32_t, RateLevel,
                                    ISensors::configDirectReport_cb _hidl_cb) override {
        _hidl_cb(Result::INVALID_OPERATION, 0);
        return Void();
    }

    Return<void> debug(const hidl_handle&, const hidl_vec<hidl_string>&) override {
        return Void();
    }

    Return<Result> initialize(const sp<IHalProxyCallback>& callback) override {
        std::lock_guard<std::mutex> lock(mLock);
        mCallback = callback;
        return Result::OK;
    }

  private:
    void post(const Event& event) {
        sp<IHalProxyCallback> callback;
        {
            std::lock_guard<std::mutex> lock(mLock);
            callback = mCallback;
        }
        if (callback == nullptr) return;
        ScopedWakelock wakelock = callback->createScopedWakelock(true /* lock */);
        callback->postEvents({event}, std::move(wakelock));
    }

    void postState(int near) {
        Event event = {};
        event.sensorHandle = kHandle;
        event.sensorType = SensorType::PROXIMITY;
        event.timestamp = ::android::elapsedRealtimeNano();
        // Near is reported as 0, far as the maximum range.
        event.u.scalar = near ? 0.0f : kMaxRange;
        post(event);
    }

    void threadLoop() {
        std::unique_lock<std::mutex> lock(mLock);
        while (!mQuit) {
            mCv.wait(lock, [&] { return mQuit || mEnabled; });
            if (mQuit) break;

            // Reading and writing the node through one descriptor would make the write wait for a
            // read that is sleeping in the driver, because they share the file position lock. So
            // the requests are written through a descriptor of their own.
            int fd = open(kNode, O_RDONLY | O_CLOEXEC);
            int cfd = open(kNode, O_WRONLY | O_CLOEXEC);
            if (fd < 0 || cfd < 0) {
                ALOGE("failed to open %s: %s", kNode, strerror(errno));
                if (fd >= 0) close(fd);
                if (cfd >= 0) close(cfd);
                mCv.wait_for(lock, std::chrono::seconds(1));
                continue;
            }
            // The driver keeps the controller's proximity on while this request is held, and the
            // first read returns the current state.
            if (write(cfd, "1", 1) != 1) {
                ALOGE("failed to request touch proximity: %s", strerror(errno));
                close(fd);
                close(cfd);
                mCv.wait_for(lock, std::chrono::seconds(1));
                continue;
            }
            mFd = cfd;
            int last = -1;

            while (!mQuit && mEnabled) {
                // The read sleeps in the driver until the state changes: don't hold the lock.
                lock.unlock();
                char buf[16];
                ssize_t n = read(fd, buf, sizeof(buf) - 1);
                int err = errno;
                int state = -1;
                if (n > 0) {
                    buf[n] = '\0';
                    state = atoi(buf);
                }
                lock.lock();
                if (n < 0 && err == EINTR) continue;
                if (n <= 0) {
                    ALOGE("failed to read touch proximity: %zd", n);
                    break;
                }
                if (!mEnabled || mQuit) break;
                // The driver also returns after its longest wait, with the unchanged state.
                if (state < 0) continue;
                int near = state > 0 ? 1 : 0;
                if (near != last) {
                    last = near;
                    lock.unlock();
                    postState(near);
                    lock.lock();
                }
            }

            mFd = -1;
            (void)write(cfd, "0", 1);
            close(fd);
            close(cfd);
        }
    }

    std::thread mThread;
    std::mutex mLock;
    std::condition_variable mCv;
    sp<IHalProxyCallback> mCallback;
    bool mEnabled = false;
    bool mQuit = false;
    int mFd = -1;
};

}  // anonymous namespace

ISensorsSubHal* sensorsHalGetSubHal_2_1(uint32_t* version) {
    static TouchProximitySubHal subHal;
    *version = SUB_HAL_2_1_VERSION;
    return &subHal;
}

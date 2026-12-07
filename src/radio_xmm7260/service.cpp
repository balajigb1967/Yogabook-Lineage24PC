#include "impl/MbimModem.h"
#include "impl/RadioConfig.h"
#include "impl/RadioData.h"
#include "impl/RadioModem.h"
#include "impl/RadioNetwork.h"
#include "impl/RadioSim.h"

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <chrono>
#include <thread>
#include <vector>

namespace android::hardware::radio::service {

using namespace std::string_literals;

static std::vector<std::shared_ptr<ndk::ICInterface>> gPublishedHals;

static void publishRadioConfig(const std::shared_ptr<xmm7260::MbimModem>& modem) {
    const auto instance = RadioConfig::descriptor + "/default"s;
    auto aidlHal = ndk::SharedRefBase::make<RadioConfig>(modem);
    gPublishedHals.push_back(aidlHal);
    const auto status = AServiceManager_addService(aidlHal->asBinder().get(), instance.c_str());
    LOG(INFO) << "Published " << instance << " status=" << status;
    CHECK_EQ(status, STATUS_OK);
}

template <typename T>
static std::shared_ptr<T> publishRadioHal(const std::string& slot,
                                          std::shared_ptr<minimal::SlotContext> context,
                                          const std::shared_ptr<xmm7260::MbimModem>& modem) {
    const auto instance = T::descriptor + "/"s + slot;
    auto aidlHal = ndk::SharedRefBase::make<T>(context, modem);
    gPublishedHals.push_back(aidlHal);
    context->addHal(aidlHal);
    const auto status = AServiceManager_addService(aidlHal->asBinder().get(), instance.c_str());
    LOG(INFO) << "Published " << instance << " status=" << status;
    CHECK_EQ(status, STATUS_OK);
    return aidlHal;
}

void run() {
    LOG(INFO) << "XMM7260 AIDL Radio HAL service starting...";
    ABinderProcess_setThreadPoolMaxThreadCount(2);
    ABinderProcess_startThreadPool();

    auto modem = std::make_shared<xmm7260::MbimModem>("/dev/cdc-wdm0");
    for (int i = 0; i < 20 && !modem->ensureOpen(); i++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }

    auto slot1Context = std::make_shared<minimal::SlotContext>(1);
    publishRadioConfig(modem);
    auto halData = publishRadioHal<RadioData>("slot1", slot1Context, modem);
    auto halModem = publishRadioHal<RadioModem>("slot1", slot1Context, modem);
    auto halNetwork = publishRadioHal<RadioNetwork>("slot1", slot1Context, modem);
    auto halSim = publishRadioHal<RadioSim>("slot1", slot1Context, modem);
    (void)halData;

    slot1Context->setConnected();
    LOG(INFO) << "XMM7260 AIDL Radio HAL service operational";

    std::thread([modem, halSim, halNetwork, halModem] {
        bool wasOpen = modem->ensureOpen();
        uint32_t lastReady = UINT32_MAX;
        uint32_t lastReg = UINT32_MAX;
        bool lastSw = true;
        for (;;) {
            std::this_thread::sleep_for(
                    wasOpen ? std::chrono::seconds(5) : std::chrono::milliseconds(500));
            bool isOpen = modem->ensureOpen();
            if (isOpen != wasOpen) {
                LOG(INFO) << "MBIM device availability changed: " << wasOpen << " -> " << isOpen;
                halModem->notifyRadioState();
                if (isOpen) {
                    halSim->notifySimStatusChanged();
                    halNetwork->notifyNetworkStateChanged();
                }
            }
            wasOpen = isOpen;
            if (!isOpen) continue;
            auto sub = modem->querySubscriberStatus();
            if (sub.valid) {
                if (lastReady != UINT32_MAX && sub.readyState != lastReady) {
                    LOG(INFO) << "MBIM SIM ReadyState changed: " << lastReady << " -> "
                              << sub.readyState;
                    halSim->notifySimStatusChanged();
                }
                lastReady = sub.readyState;
            }
            auto reg = modem->queryRegisterState();
            if (reg.valid) {
                if (lastReg != UINT32_MAX && reg.registerState != lastReg) {
                    halNetwork->notifyNetworkStateChanged();
                }
                lastReg = reg.registerState;
            }
            auto hw = modem->queryRadioState();
            if (hw.valid) {
                bool cur = hw.hwOn && hw.swOn;
                if (cur != lastSw) {
                    halModem->notifyRadioState();
                    lastSw = cur;
                }
            }
        }
    }).detach();

    ABinderProcess_joinThreadPool();
}

}  // namespace android::hardware::radio::service

int main() {
    android::hardware::radio::service::run();
    return 1;
}

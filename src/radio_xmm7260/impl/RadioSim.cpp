#include "RadioSim.h"
#include <libminradio/debug.h>
#include <libminradio/response.h>
#include <libminradio/sim/IccUtils.h>

#define RADIO_MODULE "SimImpl"

namespace android::hardware::radio::service {

using ::aidl::android::hardware::radio::RadioError;
using ::aidl::android::hardware::radio::RadioIndicationType;
using ::android::hardware::radio::minimal::errorResponse;
using ::android::hardware::radio::minimal::noError;
using ::ndk::ScopedAStatus;
namespace aidl = ::aidl::android::hardware::radio::sim;
namespace aidlConfig = ::aidl::android::hardware::radio::config;
constexpr auto ok = &ScopedAStatus::ok;

RadioSim::RadioSim(std::shared_ptr<minimal::SlotContext> context,
                   std::shared_ptr<xmm7260::MbimModem> modem)
    : minimal::RadioSim(std::move(context)), mModem(std::move(modem)) {}

void RadioSim::notifySimStatusChanged() {
    indicate()->simStatusChanged(RadioIndicationType::UNSOLICITED);
}

ScopedAStatus RadioSim::getIccCardStatus(int32_t serial) {
    LOG_CALL;
    auto sub = mModem->querySubscriberStatus();
    const bool present = sub.valid && (sub.readyState == 1 || sub.readyState == 3 ||
                                       sub.readyState == 4 || sub.readyState == 5);
    if (!present) {
        aidl::CardStatus absent{
                .cardState = aidl::CardStatus::STATE_ABSENT,
                .universalPinState = aidl::PinState::UNKNOWN,
                .gsmUmtsSubscriptionAppIndex = -1,
                .cdmaSubscriptionAppIndex = -1,
                .imsSubscriptionAppIndex = -1,
                .applications = {},
                .atr = "",
                .iccid = "",
                .eid = "",
                .slotMap = {.physicalSlotId = 0, .portId = 0},
                .supportedMepMode = aidlConfig::MultipleEnabledProfilesMode::NONE,
        };
        respond()->getIccCardStatusResponse(noError(serial), absent);
        return ok();
    }

    if (!sub.iccid.empty()) setIccid(sub.iccid);
    if (!sub.msisdn.empty()) {
        mFilesystem->write(minimal::sim::paths::msisdn, minimal::sim::encodeMsisdn(sub.msisdn));
    }

    const bool pinLocked = (sub.readyState == 4);
    aidl::CardStatus cardStatus{
            .cardState = aidl::CardStatus::STATE_PRESENT,
            .universalPinState =
                    pinLocked ? aidl::PinState::ENABLED_NOT_VERIFIED : aidl::PinState::DISABLED,
            .gsmUmtsSubscriptionAppIndex = 0,
            .cdmaSubscriptionAppIndex = -1,
            .imsSubscriptionAppIndex = -1,
            .applications =
                    {
                            aidl::AppStatus{
                                    .appType = aidl::AppStatus::APP_TYPE_USIM,
                                    .appState = pinLocked ? aidl::AppStatus::APP_STATE_PIN
                                                          : aidl::AppStatus::APP_STATE_READY,
                                    .persoSubstate = aidl::PersoSubstate::READY,
                            },
                    },
            .atr = "",
            .iccid = sub.iccid,
            .eid = "",
            .slotMap = {.physicalSlotId = 0, .portId = 0},
            .supportedMepMode = aidlConfig::MultipleEnabledProfilesMode::NONE,
    };
    respond()->getIccCardStatusResponse(noError(serial), cardStatus);
    return ok();
}

ScopedAStatus RadioSim::getImsiForApp(int32_t serial, const std::string& aid) {
    LOG_CALL << aid;
    auto sub = mModem->querySubscriberStatus();
    if (!sub.valid || sub.readyState != 1 || sub.imsi.empty()) {
        respond()->getImsiForAppResponse(errorResponse(serial, RadioError::SIM_ABSENT), "");
        return ok();
    }
    respond()->getImsiForAppResponse(noError(serial), sub.imsi);
    return ok();
}

}  // namespace android::hardware::radio::service

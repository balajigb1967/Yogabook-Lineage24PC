#include "RadioModem.h"
#include <libminradio/debug.h>
#include <libminradio/response.h>

#define RADIO_MODULE "ModemImpl"

namespace android::hardware::radio::service {

using ::aidl::android::hardware::radio::RadioIndicationType;
using ::aidl::android::hardware::radio::RadioTechnology;
using ::android::hardware::radio::minimal::noError;
using ::ndk::ScopedAStatus;
namespace aidl = ::aidl::android::hardware::radio::modem;
constexpr auto ok = &ScopedAStatus::ok;

RadioModem::RadioModem(std::shared_ptr<minimal::SlotContext> context,
                       std::shared_ptr<xmm7260::MbimModem> modem)
    : minimal::RadioModem(context, {{RadioTechnology::LTE, RadioTechnology::HSPA,
                                     RadioTechnology::UMTS, RadioTechnology::EDGE,
                                     RadioTechnology::GPRS}}),
      mModem(std::move(modem)) {}

void RadioModem::onUpdatedResponseFunctions() {
    indicate()->rilConnected(RadioIndicationType::UNSOLICITED);
    notifyRadioState();
}

void RadioModem::notifyRadioState() {
    if (!mModem->ensureOpen()) {
        indicate()->radioStateChanged(RadioIndicationType::UNSOLICITED,
                                      aidl::RadioState::UNAVAILABLE);
        return;
    }
    auto hw = mModem->queryRadioState();
    auto state = !hw.valid
                         ? aidl::RadioState::UNAVAILABLE
                         : ((hw.hwOn && hw.swOn) ? aidl::RadioState::ON : aidl::RadioState::OFF);
    indicate()->radioStateChanged(RadioIndicationType::UNSOLICITED, state);
}

ScopedAStatus RadioModem::getImei(int32_t serial) {
    LOG_CALL;
    auto caps = mModem->queryDeviceCaps();
    if (!caps.valid || caps.imei.empty()) {
        respond()->getImeiResponse(
                ::android::hardware::radio::minimal::errorResponse(
                        serial, ::aidl::android::hardware::radio::RadioError::RADIO_NOT_AVAILABLE),
                aidl::ImeiInfo{});
        return ok();
    }
    aidl::ImeiInfo info{
            .type = aidl::ImeiInfo::ImeiType::PRIMARY,
            .imei = caps.imei,
            .svn = "01",
    };
    respond()->getImeiResponse(noError(serial), info);
    return ok();
}

ScopedAStatus RadioModem::getBasebandVersion(int32_t serial) {
    LOG_CALL;
    auto caps = mModem->queryDeviceCaps();
    if (!caps.valid || caps.firmware.empty()) {
        respond()->getBasebandVersionResponse(
                ::android::hardware::radio::minimal::errorResponse(
                        serial, ::aidl::android::hardware::radio::RadioError::RADIO_NOT_AVAILABLE),
                "");
        return ok();
    }
    respond()->getBasebandVersionResponse(noError(serial), caps.firmware);
    return ok();
}

ScopedAStatus RadioModem::setRadioPower(int32_t serial, bool powerOn, bool forEmergencyCall,
                                        bool preferredForEmergencyCall) {
    (void)forEmergencyCall;
    (void)preferredForEmergencyCall;
    LOG_CALL << powerOn;
    if (!mModem->ensureOpen()) {
        respond()->setRadioPowerResponse(::android::hardware::radio::minimal::errorResponse(
                serial, ::aidl::android::hardware::radio::RadioError::RADIO_NOT_AVAILABLE));
        indicate()->radioStateChanged(RadioIndicationType::UNSOLICITED,
                                      aidl::RadioState::UNAVAILABLE);
        return ok();
    }
    mModem->setRadioState(powerOn);
    respond()->setRadioPowerResponse(noError(serial));
    indicate()->radioStateChanged(RadioIndicationType::UNSOLICITED,
                                  powerOn ? aidl::RadioState::ON : aidl::RadioState::OFF);
    return ok();
}

}  // namespace android::hardware::radio::service

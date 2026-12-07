#include "RadioConfig.h"
#include <aidl/android/hardware/radio/sim/CardStatus.h>
#include <libminradio/debug.h>
#include <libminradio/response.h>

#define RADIO_MODULE "ConfigImpl"

namespace android::hardware::radio::service {

using ::android::hardware::radio::minimal::noError;
using ::ndk::ScopedAStatus;
namespace aidl = ::aidl::android::hardware::radio::config;
namespace aidlSim = ::aidl::android::hardware::radio::sim;
constexpr auto ok = &ScopedAStatus::ok;

ScopedAStatus RadioConfig::getSimSlotsStatus(int32_t serial) {
    LOG_CALL;
    auto sub = mModem->querySubscriberStatus();
    const bool present = sub.valid && (sub.readyState == 1 || sub.readyState == 3 ||
                                       sub.readyState == 4 || sub.readyState == 5);
    aidl::SimSlotStatus slot1{
            .cardState = present ? aidlSim::CardStatus::STATE_PRESENT
                                 : aidlSim::CardStatus::STATE_ABSENT,
            .atr = "",
            .eid = "",
            .portInfo = {{
                    .iccId = present ? sub.iccid : "",
                    .logicalSlotId = 0,
                    .portActive = true,
            }},
    };
    respond()->getSimSlotsStatusResponse(noError(serial), {slot1});
    return ok();
}

}  // namespace android::hardware::radio::service

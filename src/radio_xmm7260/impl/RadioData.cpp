#include "RadioData.h"
#include <aidl/android/hardware/radio/RadioConst.h>
#include <libminradio/debug.h>
#include <libminradio/response.h>
#include <libnetdevice/libnetdevice.h>

#define RADIO_MODULE "DataImpl"

namespace android::hardware::radio::service {

using ::aidl::android::hardware::radio::RadioConst;
using ::aidl::android::hardware::radio::RadioError;
using ::android::hardware::radio::minimal::errorResponse;
using ::android::hardware::radio::minimal::noError;
using ::ndk::ScopedAStatus;
namespace aidl = ::aidl::android::hardware::radio::data;
namespace aidlCommon = ::aidl::android::hardware::radio;
constexpr auto ok = &ScopedAStatus::ok;

ScopedAStatus RadioData::setupDataCall(int32_t serial, aidlCommon::AccessNetwork,
                                       const aidl::DataProfileInfo& dataProfileInfo, bool,
                                       aidl::DataRequestReason,
                                       const std::vector<aidl::LinkAddress>&,
                                       const std::vector<std::string>&, int32_t,
                                       const std::optional<aidl::SliceInfo>&, bool) {
    LOG_CALL << dataProfileInfo.apn;

    xmm7260::IpConfigInfo ipCfg;
    if (!mModem->connectData(dataProfileInfo.apn, ipCfg) || !ipCfg.valid) {
        respond()->setupDataCallResponse(errorResponse(serial, RadioError::INTERNAL_ERR), {});
        return ok();
    }

    if (!netdevice::setAddr4("wwan0", ipCfg.ip, ipCfg.prefixLen) || !netdevice::up("wwan0")) {
        mModem->disconnectData();
        respond()->setupDataCallResponse(errorResponse(serial, RadioError::INTERNAL_ERR), {});
        return ok();
    }

    std::string addrWithPrefix = ipCfg.ip + "/" + std::to_string(ipCfg.prefixLen);
    std::vector<std::string> gws;
    if (!ipCfg.gateway.empty()) gws.push_back(ipCfg.gateway);

    aidl::SetupDataCallResult result{
            .cause = aidl::DataCallFailCause::NONE,
            .suggestedRetryTime = RadioConst::VALUE_UNAVAILABLE_LONG,
            .cid = setupDataCallCid(),
            .active = aidl::SetupDataCallResult::DATA_CONNECTION_STATUS_ACTIVE,
            .type = aidl::PdpProtocolType::IP,
            .ifname = "wwan0",
            .addresses = {{
                    .address = addrWithPrefix,
                    .addressProperties = 0,
                    .deprecationTime = RadioConst::VALUE_UNAVAILABLE_LONG,
                    .expirationTime = RadioConst::VALUE_UNAVAILABLE_LONG,
            }},
            .dnses = ipCfg.dnses,
            .gateways = gws,
            .pcscf = {},
            .mtuV4 = ipCfg.mtu,
            .mtuV6 = 0,
            .defaultQos = {},
            .qosSessions = {},
            .handoverFailureMode = aidl::SetupDataCallResult::HANDOVER_FAILURE_MODE_LEGACY,
            .pduSessionId = 0,
            .sliceInfo = {},
            .trafficDescriptors = {},
    };

    setupDataCallBase(result);
    respond()->setupDataCallResponse(noError(serial), result);
    return ok();
}

ScopedAStatus RadioData::deactivateDataCall(int32_t serial, int32_t cid,
                                            aidl::DataRequestReason reason) {
    LOG_CALL << cid << " " << static_cast<int32_t>(reason);
    mModem->disconnectData();
    netdevice::down("wwan0");
    deactivateDataCallBase(cid);
    respond()->deactivateDataCallResponse(noError(serial));
    return ok();
}

}  // namespace android::hardware::radio::service

#include "RadioNetwork.h"
#include <algorithm>
#include <libminradio/debug.h>
#include <libminradio/network/structs.h>
#include <libminradio/response.h>

#define RADIO_MODULE "NetworkImpl"

namespace android::hardware::radio::service {

using ::aidl::android::hardware::radio::AccessNetwork;
using ::aidl::android::hardware::radio::RadioConst;
using ::aidl::android::hardware::radio::RadioIndicationType;
using ::aidl::android::hardware::radio::RadioTechnology;
using ::android::hardware::radio::minimal::noError;
using ::ndk::ScopedAStatus;
namespace aidl = ::aidl::android::hardware::radio::network;
constexpr auto ok = &ScopedAStatus::ok;

namespace {

RadioTechnology mapDataClassToRat(uint32_t dc) {
    if (dc & 0x20u) return RadioTechnology::LTE;
    if (dc & 0x10u) return RadioTechnology::HSUPA;
    if (dc & 0x08u) return RadioTechnology::HSDPA;
    if (dc & 0x04u) return RadioTechnology::UMTS;
    if (dc & 0x02u) return RadioTechnology::EDGE;
    if (dc & 0x01u) return RadioTechnology::GPRS;
    return RadioTechnology::UNKNOWN;
}

aidl::RegState mapRegisterState(uint32_t rs) {
    switch (rs) {
        case 3: return aidl::RegState::REG_HOME;
        case 4:
        case 5: return aidl::RegState::REG_ROAMING;
        case 2: return aidl::RegState::NOT_REG_MT_SEARCHING_OP;
        case 6: return aidl::RegState::REG_DENIED;
        default: return aidl::RegState::NOT_REG_MT_NOT_SEARCHING_OP;
    }
}

}  // namespace

void RadioNetwork::notifyNetworkStateChanged() {
    indicate()->networkStateChanged(RadioIndicationType::UNSOLICITED);
}

ScopedAStatus RadioNetwork::getDataRegistrationState(int32_t serial) {
    LOG_CALL;
    auto reg = mModem->queryRegisterState();
    if (!reg.valid || (reg.registerState != 3 && reg.registerState != 4 && reg.registerState != 5)) {
        aidl::RegStateResult res{
                .regState = reg.valid ? mapRegisterState(reg.registerState)
                                      : aidl::RegState::NOT_REG_MT_NOT_SEARCHING_OP,
                .rat = RadioTechnology::UNKNOWN,
                .reasonForDenial = aidl::RegistrationFailCause::NONE,
        };
        respond()->getDataRegistrationStateResponse(noError(serial), res);
        return ok();
    }

    std::string mcc, mnc;
    if (reg.operatorNumeric.size() >= 5) {
        mcc = reg.operatorNumeric.substr(0, 3);
        mnc = reg.operatorNumeric.substr(3);
    }
    aidl::CellIdentityLte cellid{
            .mcc = mcc,
            .mnc = mnc,
            .ci = 1,
            .pci = 1,
            .tac = 1,
            .earfcn = 100,
            .operatorNames =
                    {
                            .alphaLong = reg.operatorName,
                            .alphaShort = reg.operatorName,
                            .operatorNumeric = reg.operatorNumeric,
                            .status = aidl::OperatorInfo::STATUS_CURRENT,
                    },
            .bandwidth = 10000,
    };
    aidl::RegStateResult res{
            .regState = mapRegisterState(reg.registerState),
            .rat = mapDataClassToRat(reg.availableDataClasses),
            .reasonForDenial = aidl::RegistrationFailCause::NONE,
            .cellIdentity = cellid,
            .registeredPlmn = reg.operatorNumeric,
            .accessTechnologySpecificInfo = aidl::EutranRegistrationInfo{},
    };
    respond()->getDataRegistrationStateResponse(noError(serial), res);
    return ok();
}

ScopedAStatus RadioNetwork::getNetworkSelectionMode(int32_t serial) {
    LOG_CALL;
    respond()->getNetworkSelectionModeResponse(noError(serial), mManualMode);
    return ok();
}

ScopedAStatus RadioNetwork::setNetworkSelectionModeAutomatic(int32_t serial) {
    LOG_CALL;
    mManualMode = false;
    respond()->setNetworkSelectionModeAutomaticResponse(noError(serial));
    return ok();
}

ScopedAStatus RadioNetwork::setNetworkSelectionModeManual(int32_t serial, const std::string&,
                                                          AccessNetwork) {
    LOG_CALL;
    mManualMode = true;
    respond()->setNetworkSelectionModeManualResponse(noError(serial));
    return ok();
}

ScopedAStatus RadioNetwork::getSignalStrength(int32_t serial) {
    LOG_CALL;
    auto sig = minimal::structs::makeSignalStrength();
    auto mbimSig = mModem->querySignalState();
    if (mbimSig.valid && mbimSig.rssi <= 31) {
        int rsrp = std::clamp(113 - 2 * static_cast<int>(mbimSig.rssi), 44, 140);
        sig.lte = {
                static_cast<int32_t>(mbimSig.rssi),
                rsrp,
                10,
                100,
                10,
                RadioConst::VALUE_UNAVAILABLE,
                RadioConst::VALUE_UNAVAILABLE,
        };
    }
    respond()->getSignalStrengthResponse(noError(serial), sig);
    return ok();
}

}  // namespace android::hardware::radio::service

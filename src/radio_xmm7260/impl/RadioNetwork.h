#pragma once
#include "MbimModem.h"
#include <libminradio/network/RadioNetwork.h>
#include <memory>

namespace android::hardware::radio::service {

class RadioNetwork : public minimal::RadioNetwork {
  public:
    RadioNetwork(std::shared_ptr<minimal::SlotContext> context,
                 std::shared_ptr<xmm7260::MbimModem> modem)
        : minimal::RadioNetwork(std::move(context)), mModem(std::move(modem)) {}

    void notifyNetworkStateChanged();

  protected:
    ::ndk::ScopedAStatus getDataRegistrationState(int32_t serial) override;
    ::ndk::ScopedAStatus getNetworkSelectionMode(int32_t serial) override;
    ::ndk::ScopedAStatus setNetworkSelectionModeAutomatic(int32_t serial) override;
    ::ndk::ScopedAStatus setNetworkSelectionModeManual(
            int32_t serial, const std::string& operatorNumeric,
            ::aidl::android::hardware::radio::AccessNetwork ran) override;
    ::ndk::ScopedAStatus getSignalStrength(int32_t serial) override;

  private:
    std::shared_ptr<xmm7260::MbimModem> mModem;
    bool mManualMode = false;
};

}  // namespace android::hardware::radio::service

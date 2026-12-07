#pragma once
#include "MbimModem.h"
#include <libminradio/modem/RadioModem.h>
#include <memory>

namespace android::hardware::radio::service {

class RadioModem : public minimal::RadioModem {
  public:
    RadioModem(std::shared_ptr<minimal::SlotContext> context,
               std::shared_ptr<xmm7260::MbimModem> modem);

    void notifyRadioState();

  protected:
    void onUpdatedResponseFunctions() override;
    ::ndk::ScopedAStatus getImei(int32_t serial) override;
    ::ndk::ScopedAStatus getBasebandVersion(int32_t serial) override;
    ::ndk::ScopedAStatus setRadioPower(int32_t serial, bool powerOn, bool forEmergencyCall,
                                       bool preferredForEmergencyCall) override;

  private:
    std::shared_ptr<xmm7260::MbimModem> mModem;
};

}  // namespace android::hardware::radio::service

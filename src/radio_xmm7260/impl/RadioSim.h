#pragma once
#include "MbimModem.h"
#include <libminradio/sim/RadioSim.h>
#include <memory>

namespace android::hardware::radio::service {

class RadioSim : public minimal::RadioSim {
  public:
    RadioSim(std::shared_ptr<minimal::SlotContext> context,
             std::shared_ptr<xmm7260::MbimModem> modem);

    void notifySimStatusChanged();

  protected:
    ::ndk::ScopedAStatus getIccCardStatus(int32_t serial) override;
    ::ndk::ScopedAStatus getImsiForApp(int32_t serial, const std::string& aid) override;

  private:
    std::shared_ptr<xmm7260::MbimModem> mModem;
};

}  // namespace android::hardware::radio::service

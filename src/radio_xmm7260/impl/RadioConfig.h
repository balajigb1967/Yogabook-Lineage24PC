#pragma once
#include "MbimModem.h"
#include <libminradio/config/RadioConfig.h>
#include <memory>

namespace android::hardware::radio::service {

class RadioConfig : public minimal::RadioConfig {
  public:
    explicit RadioConfig(std::shared_ptr<xmm7260::MbimModem> modem) : mModem(std::move(modem)) {}

  protected:
    ::ndk::ScopedAStatus getSimSlotsStatus(int32_t serial) override;

  private:
    std::shared_ptr<xmm7260::MbimModem> mModem;
};

}  // namespace android::hardware::radio::service

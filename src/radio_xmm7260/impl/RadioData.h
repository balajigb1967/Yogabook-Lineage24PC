#pragma once
#include "MbimModem.h"
#include <libminradio/data/RadioData.h>
#include <memory>

namespace android::hardware::radio::service {

class RadioData : public minimal::RadioData {
  public:
    RadioData(std::shared_ptr<minimal::SlotContext> context,
              std::shared_ptr<xmm7260::MbimModem> modem)
        : minimal::RadioData(std::move(context)), mModem(std::move(modem)) {}

  protected:
    ::ndk::ScopedAStatus setupDataCall(
            int32_t serial, ::aidl::android::hardware::radio::AccessNetwork accessNetwork,
            const ::aidl::android::hardware::radio::data::DataProfileInfo& dataProfileInfo,
            bool roamingAllowed, ::aidl::android::hardware::radio::data::DataRequestReason reason,
            const std::vector<::aidl::android::hardware::radio::data::LinkAddress>& addresses,
            const std::vector<std::string>& dnses, int32_t pduSessionId,
            const std::optional<::aidl::android::hardware::radio::data::SliceInfo>& sliceInfo,
            bool matchAllRuleAllowed) override;

    ::ndk::ScopedAStatus deactivateDataCall(
            int32_t serial, int32_t cid,
            ::aidl::android::hardware::radio::data::DataRequestReason reason) override;

  private:
    std::shared_ptr<xmm7260::MbimModem> mModem;
};

}  // namespace android::hardware::radio::service

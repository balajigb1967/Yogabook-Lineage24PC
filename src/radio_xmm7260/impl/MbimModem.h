#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace android::hardware::radio::xmm7260 {

struct DeviceCaps {
    bool valid = false;
    std::string imei;
    std::string firmware;
    std::string hardware;
};

struct SubscriberStatus {
    bool valid = false;
    uint32_t readyState = 2;  // 0=NotInit, 1=Initialized, 2=SimNotInserted, 3=BadSim, 4=Locked, 5=Blocked, 6=Failure
    std::string imsi;
    std::string iccid;
    std::string msisdn;
};

struct RadioHwState {
    bool valid = false;
    bool hwOn = true;
    bool swOn = true;
};

struct RegisterStatus {
    bool valid = false;
    uint32_t nwError = 0;
    uint32_t registerState = 1;  // 0=Unknown,1=Dereg,2=Searching,3=Home,4=Roaming,5=Partner,6=Denied
    uint32_t availableDataClasses = 0;
    std::string operatorNumeric;
    std::string operatorName;
};

struct SignalStatus {
    bool valid = false;
    uint32_t rssi = 99;       // 0..31, 99=unknown
    uint32_t errorRate = 99;  // 0..7, 99=unknown
};

struct IpConfigInfo {
    bool valid = false;
    std::string ip;
    int prefixLen = 24;
    std::string gateway;
    std::vector<std::string> dnses;
    int32_t mtu = 1500;
};

class MbimModem {
  public:
    explicit MbimModem(std::string devPath = "/dev/cdc-wdm0");
    ~MbimModem();

    bool ensureOpen();
    void closeDevice();

    DeviceCaps queryDeviceCaps();
    SubscriberStatus querySubscriberStatus();
    RadioHwState queryRadioState();
    bool setRadioState(bool on);
    RegisterStatus queryRegisterState();
    SignalStatus querySignalState();

    bool connectData(const std::string& apn, IpConfigInfo& outIp);
    bool disconnectData();

  private:
    bool openLocked();
    void closeLocked();
    bool transactLocked(uint32_t cid, uint32_t cmdType, const std::vector<uint8_t>& reqInfo,
                        uint32_t& outStatus, std::vector<uint8_t>& outInfo);
    bool readPacketLocked(std::vector<uint8_t>& pkt, int timeoutMs);

    std::string mDevPath;
    int mFd = -1;
    uint32_t mTid = 1;
    std::mutex mLock;
};

}  // namespace android::hardware::radio::xmm7260

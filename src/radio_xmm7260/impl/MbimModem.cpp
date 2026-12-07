#include "MbimModem.h"

#include <android-base/logging.h>
#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

namespace android::hardware::radio::xmm7260 {

namespace {

constexpr uint32_t kMbimOpenMsg = 0x00000001u;
constexpr uint32_t kMbimCloseMsg = 0x00000002u;
constexpr uint32_t kMbimCommandMsg = 0x00000003u;
constexpr uint32_t kMbimOpenDone = 0x80000001u;
constexpr uint32_t kMbimCloseDone = 0x80000002u;
constexpr uint32_t kMbimCommandDone = 0x80000003u;

constexpr uint32_t kCmdQuery = 0u;
constexpr uint32_t kCmdSet = 1u;

constexpr uint32_t kCidDeviceCaps = 1u;
constexpr uint32_t kCidSubscriberReadyStatus = 2u;
constexpr uint32_t kCidRadioState = 3u;
constexpr uint32_t kCidRegisterState = 9u;
constexpr uint32_t kCidPacketService = 10u;
constexpr uint32_t kCidSignalState = 11u;
constexpr uint32_t kCidConnect = 12u;
constexpr uint32_t kCidIpConfig = 15u;

// UUID_BASIC_CONNECT: a289cc33-bcbb-8b4f-b6b0-133ec2aae6df
constexpr uint8_t kUuidBasicConnect[16] = {
        0xa2, 0x89, 0xcc, 0x33, 0xbc, 0xbb, 0x8b, 0x4f,
        0xb6, 0xb0, 0x13, 0x3e, 0xc2, 0xaa, 0xe6, 0xdf,
};

// MBIM_CONTEXT_TYPE_INTERNET: 7e5e2a7e-4e6f-7272-736b-656e7e5e2a7e
constexpr uint8_t kUuidContextInternet[16] = {
        0x7e, 0x5e, 0x2a, 0x7e, 0x4e, 0x6f, 0x72, 0x72,
        0x73, 0x6b, 0x65, 0x6e, 0x7e, 0x5e, 0x2a, 0x7e,
};

inline uint32_t readU32(const uint8_t* p) {
    uint32_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

inline void writeU32(uint8_t* p, uint32_t v) {
    std::memcpy(p, &v, sizeof(v));
}

std::string readUtf16String(const std::vector<uint8_t>& buf, uint32_t offset, uint32_t size) {
    if (size == 0 || offset + size > buf.size()) return "";
    std::string out;
    out.reserve(size / 2);
    for (uint32_t i = 0; i + 1 < size; i += 2) {
        uint16_t ch = static_cast<uint16_t>(buf[offset + i]) |
                      (static_cast<uint16_t>(buf[offset + i + 1]) << 8);
        if (ch == 0) break;
        if (ch < 0x80) {
            out.push_back(static_cast<char>(ch));
        } else {
            out.push_back('?');
        }
    }
    return out;
}

std::string formatIpv4(const uint8_t* bytes) {
    char buf[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, bytes, buf, sizeof(buf));
    return std::string(buf);
}

}  // namespace

MbimModem::MbimModem(std::string devPath) : mDevPath(std::move(devPath)) {}

MbimModem::~MbimModem() {
    closeDevice();
}

void MbimModem::closeDevice() {
    std::lock_guard<std::mutex> lock(mLock);
    closeLocked();
}

void MbimModem::closeLocked() {
    if (mFd >= 0) {
        uint8_t closeMsg[12] = {};
        writeU32(closeMsg + 0, kMbimCloseMsg);
        writeU32(closeMsg + 4, sizeof(closeMsg));
        writeU32(closeMsg + 8, mTid++);
        (void)write(mFd, closeMsg, sizeof(closeMsg));
        std::vector<uint8_t> pkt;
        (void)readPacketLocked(pkt, 500);
        close(mFd);
        mFd = -1;
    }
}

bool MbimModem::readPacketLocked(std::vector<uint8_t>& pkt, int timeoutMs) {
    pkt.resize(4096);
    struct pollfd pfd{mFd, POLLIN, 0};
    int pr = poll(&pfd, 1, timeoutMs);
    if (pr <= 0) return false;
    ssize_t n = read(mFd, pkt.data(), pkt.size());
    if (n < 12) return false;
    pkt.resize(static_cast<size_t>(n));
    return true;
}

bool MbimModem::openLocked() {
    if (mFd >= 0) return true;
    int fd = open(mDevPath.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        LOG(WARNING) << "Failed to open " << mDevPath << " errno=" << errno;
        return false;
    }
    mFd = fd;
    uint32_t tid = mTid++;
    uint8_t msg[16] = {};
    writeU32(msg + 0, kMbimOpenMsg);
    writeU32(msg + 4, sizeof(msg));
    writeU32(msg + 8, tid);
    writeU32(msg + 12, 4096);
    if (write(mFd, msg, sizeof(msg)) != sizeof(msg)) {
        close(mFd);
        mFd = -1;
        return false;
    }
    for (int tries = 0; tries < 6; tries++) {
        std::vector<uint8_t> resp;
        if (!readPacketLocked(resp, 1500)) break;
        if (resp.size() >= 16 && readU32(resp.data()) == kMbimOpenDone &&
            readU32(resp.data() + 8) == tid) {
            uint32_t st = readU32(resp.data() + 12);
            if (st == 0) {
                LOG(INFO) << "Opened MBIM session on " << mDevPath;
                return true;
            }
            LOG(WARNING) << "MBIM_OPEN_DONE failed status=" << st;
            break;
        }
    }
    close(mFd);
    mFd = -1;
    return false;
}

bool MbimModem::ensureOpen() {
    std::lock_guard<std::mutex> lock(mLock);
    return openLocked();
}

bool MbimModem::transactLocked(uint32_t cid, uint32_t cmdType, const std::vector<uint8_t>& reqInfo,
                               uint32_t& outStatus, std::vector<uint8_t>& outInfo) {
    if (!openLocked()) return false;
    uint32_t tid = mTid++;
    std::vector<uint8_t> msg(48 + reqInfo.size(), 0);
    writeU32(msg.data() + 0, kMbimCommandMsg);
    writeU32(msg.data() + 4, static_cast<uint32_t>(msg.size()));
    writeU32(msg.data() + 8, tid);
    writeU32(msg.data() + 12, 1);  // total fragments
    writeU32(msg.data() + 16, 0);  // current fragment
    std::memcpy(msg.data() + 20, kUuidBasicConnect, 16);
    writeU32(msg.data() + 36, cid);
    writeU32(msg.data() + 40, cmdType);
    writeU32(msg.data() + 44, static_cast<uint32_t>(reqInfo.size()));
    if (!reqInfo.empty()) {
        std::memcpy(msg.data() + 48, reqInfo.data(), reqInfo.size());
    }

    if (write(mFd, msg.data(), msg.size()) != static_cast<ssize_t>(msg.size())) {
        LOG(WARNING) << "MBIM write error errno=" << errno << ", reopening";
        closeLocked();
        return false;
    }

    for (int tries = 0; tries < 12; tries++) {
        std::vector<uint8_t> pkt;
        if (!readPacketLocked(pkt, 3000)) {
            if (tries == 0) continue;
            LOG(WARNING) << "MBIM read timeout on cid=" << cid;
            return false;
        }
        if (pkt.size() < 48) continue;
        uint32_t mtype = readU32(pkt.data() + 0);
        uint32_t mtid = readU32(pkt.data() + 8);
        if (mtype == kMbimCommandDone && mtid == tid) {
            outStatus = readU32(pkt.data() + 40);
            uint32_t ilen = readU32(pkt.data() + 44);
            if (48 + ilen <= pkt.size()) {
                outInfo.assign(pkt.begin() + 48, pkt.begin() + 48 + ilen);
            } else {
                outInfo.clear();
            }
            return true;
        }
        // Ignore unsolicited indications while waiting for command response
    }
    return false;
}

DeviceCaps MbimModem::queryDeviceCaps() {
    std::lock_guard<std::mutex> lock(mLock);
    DeviceCaps res;
    uint32_t st = 0;
    std::vector<uint8_t> info;
    if (!transactLocked(kCidDeviceCaps, kCmdQuery, {}, st, info) || st != 0 || info.size() < 64) {
        return res;
    }
    res.imei = readUtf16String(info, readU32(info.data() + 40), readU32(info.data() + 44));
    res.firmware = readUtf16String(info, readU32(info.data() + 48), readU32(info.data() + 52));
    res.hardware = readUtf16String(info, readU32(info.data() + 56), readU32(info.data() + 60));
    res.valid = true;
    return res;
}

SubscriberStatus MbimModem::querySubscriberStatus() {
    std::lock_guard<std::mutex> lock(mLock);
    SubscriberStatus res;
    uint32_t st = 0;
    std::vector<uint8_t> info;
    if (!transactLocked(kCidSubscriberReadyStatus, kCmdQuery, {}, st, info) || st != 0 ||
        info.size() < 28) {
        return res;
    }
    res.readyState = readU32(info.data() + 0);
    res.imsi = readUtf16String(info, readU32(info.data() + 4), readU32(info.data() + 8));
    res.iccid = readUtf16String(info, readU32(info.data() + 12), readU32(info.data() + 16));
    uint32_t telCnt = readU32(info.data() + 24);
    if (telCnt > 0 && info.size() >= 36) {
        res.msisdn = readUtf16String(info, readU32(info.data() + 28), readU32(info.data() + 32));
    }
    res.valid = true;
    return res;
}

RadioHwState MbimModem::queryRadioState() {
    std::lock_guard<std::mutex> lock(mLock);
    RadioHwState res;
    uint32_t st = 0;
    std::vector<uint8_t> info;
    if (!transactLocked(kCidRadioState, kCmdQuery, {}, st, info) || st != 0 || info.size() < 8) {
        return res;
    }
    res.hwOn = (readU32(info.data() + 0) != 0);
    res.swOn = (readU32(info.data() + 4) != 0);
    res.valid = true;
    return res;
}

bool MbimModem::setRadioState(bool on) {
    std::lock_guard<std::mutex> lock(mLock);
    std::vector<uint8_t> req(4, 0);
    writeU32(req.data(), on ? 1u : 0u);
    uint32_t st = 0;
    std::vector<uint8_t> info;
    return transactLocked(kCidRadioState, kCmdSet, req, st, info) && st == 0;
}

RegisterStatus MbimModem::queryRegisterState() {
    std::lock_guard<std::mutex> lock(mLock);
    RegisterStatus res;
    uint32_t st = 0;
    std::vector<uint8_t> info;
    if (!transactLocked(kCidRegisterState, kCmdQuery, {}, st, info) || st != 0 || info.size() < 48) {
        return res;
    }
    res.nwError = readU32(info.data() + 0);
    res.registerState = readU32(info.data() + 4);
    res.availableDataClasses = readU32(info.data() + 12);
    res.operatorNumeric =
            readUtf16String(info, readU32(info.data() + 20), readU32(info.data() + 24));
    res.operatorName =
            readUtf16String(info, readU32(info.data() + 28), readU32(info.data() + 32));
    res.valid = true;
    return res;
}

SignalStatus MbimModem::querySignalState() {
    std::lock_guard<std::mutex> lock(mLock);
    SignalStatus res;
    uint32_t st = 0;
    std::vector<uint8_t> info;
    if (!transactLocked(kCidSignalState, kCmdQuery, {}, st, info) || st != 0 || info.size() < 8) {
        return res;
    }
    res.rssi = readU32(info.data() + 0);
    res.errorRate = readU32(info.data() + 4);
    res.valid = true;
    return res;
}

bool MbimModem::connectData(const std::string& apn, IpConfigInfo& outIp) {
    std::lock_guard<std::mutex> lock(mLock);
    std::vector<uint8_t> apnUtf16;
    for (char c : apn) {
        apnUtf16.push_back(static_cast<uint8_t>(c));
        apnUtf16.push_back(0);
    }
    uint32_t baseSize = 60;
    std::vector<uint8_t> req(baseSize + apnUtf16.size(), 0);
    writeU32(req.data() + 0, 0);                            // SessionId
    writeU32(req.data() + 4, 1);                            // ActivationCommand = Activate
    writeU32(req.data() + 8, apnUtf16.empty() ? 0 : baseSize);  // AccessStringOffset
    writeU32(req.data() + 12, static_cast<uint32_t>(apnUtf16.size()));
    // User/Password offset+size = 0
    writeU32(req.data() + 32, 0);                           // Compression = None
    writeU32(req.data() + 36, 0);                           // AuthProtocol = None
    writeU32(req.data() + 40, 1);                           // IPType = IPv4
    std::memcpy(req.data() + 44, kUuidContextInternet, 16);
    if (!apnUtf16.empty()) {
        std::memcpy(req.data() + baseSize, apnUtf16.data(), apnUtf16.size());
    }

    uint32_t st = 0;
    std::vector<uint8_t> info;
    if (!transactLocked(kCidConnect, kCmdSet, req, st, info) || st != 0) {
        LOG(WARNING) << "MBIM CONNECT activate failed status=" << st;
        return false;
    }

    std::vector<uint8_t> ipReq(60, 0);
    writeU32(ipReq.data() + 0, 0);  // SessionId
    if (!transactLocked(kCidIpConfig, kCmdQuery, ipReq, st, info) || st != 0 || info.size() < 60) {
        LOG(WARNING) << "MBIM IP_CONFIGURATION query failed status=" << st;
        return false;
    }

    uint32_t v4Avail = readU32(info.data() + 4);
    uint32_t addrCnt = readU32(info.data() + 12);
    uint32_t addrOff = readU32(info.data() + 16);
    uint32_t gwOff = readU32(info.data() + 28);
    uint32_t dnsCnt = readU32(info.data() + 36);
    uint32_t dnsOff = readU32(info.data() + 40);
    uint32_t mtu = readU32(info.data() + 52);

    if ((v4Avail & 0x1u) && addrCnt > 0 && addrOff + 8 <= info.size()) {
        outIp.prefixLen = static_cast<int>(readU32(info.data() + addrOff));
        outIp.ip = formatIpv4(info.data() + addrOff + 4);
        outIp.valid = !outIp.ip.empty();
    }
    if ((v4Avail & 0x2u) && gwOff != 0 && gwOff + 4 <= info.size()) {
        outIp.gateway = formatIpv4(info.data() + gwOff);
    }
    if ((v4Avail & 0x4u) && dnsCnt > 0 && dnsOff != 0) {
        for (uint32_t i = 0; i < dnsCnt && dnsOff + (i + 1) * 4 <= info.size(); i++) {
            outIp.dnses.push_back(formatIpv4(info.data() + dnsOff + i * 4));
        }
    }
    if (mtu >= 576 && mtu <= 9000) outIp.mtu = static_cast<int32_t>(mtu);
    return outIp.valid;
}

bool MbimModem::disconnectData() {
    std::lock_guard<std::mutex> lock(mLock);
    std::vector<uint8_t> req(60, 0);
    writeU32(req.data() + 0, 0);  // SessionId
    writeU32(req.data() + 4, 0);  // ActivationCommand = Deactivate
    writeU32(req.data() + 40, 1); // IPv4
    std::memcpy(req.data() + 44, kUuidContextInternet, 16);
    uint32_t st = 0;
    std::vector<uint8_t> info;
    return transactLocked(kCidConnect, kCmdSet, req, st, info) && st == 0;
}

}  // namespace android::hardware::radio::xmm7260

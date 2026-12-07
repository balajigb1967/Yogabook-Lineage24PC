#pragma once
#include <android-base/macros.h>
#include <android/log.h>
#include <cstdlib>
#include <sstream>
#include <string>

namespace android::base {
enum LogSeverity { VERBOSE, DEBUG, INFO, WARNING, ERROR, FATAL_WITHOUT_ABORT, FATAL };
struct LogdLogger { explicit LogdLogger(int = 0) {} };
static constexpr int RADIO = 1;
inline void InitLogging(char**, LogdLogger) {}
inline void SetDefaultTag(const char*) {}
inline void SetMinimumLogSeverity(LogSeverity) {}

class LogMessage {
  public:
    LogMessage(const char* file, unsigned int line, LogSeverity sev)
        : mFile(file), mLine(line), mSev(sev) {}
    ~LogMessage() {
        int prio = ANDROID_LOG_INFO;
        switch (mSev) {
            case VERBOSE: prio = ANDROID_LOG_VERBOSE; break;
            case DEBUG: prio = ANDROID_LOG_DEBUG; break;
            case INFO: prio = ANDROID_LOG_INFO; break;
            case WARNING: prio = ANDROID_LOG_WARN; break;
            case ERROR: prio = ANDROID_LOG_ERROR; break;
            case FATAL_WITHOUT_ABORT:
            case FATAL: prio = ANDROID_LOG_FATAL; break;
        }
        std::string s = mStream.str();
        __android_log_print(prio, "xmm7260-radio", "%s:%u: %s", mFile, mLine, s.c_str());
        if (mSev == FATAL) std::abort();
    }
    std::ostream& stream() { return mStream; }
  private:
    const char* mFile;
    unsigned int mLine;
    LogSeverity mSev;
    std::ostringstream mStream;
};
}  // namespace android::base

#define LOG(severity) \
    ::android::base::LogMessage(__FILE__, __LINE__, [&]() { using namespace ::android::base; return (severity); }()).stream()
#define CHECK(cond) \
    if (!(cond)) ::android::base::LogMessage(__FILE__, __LINE__, ::android::base::FATAL).stream() << "Check failed: " #cond " "
#define CHECK_EQ(a, b) CHECK((a) == (b))
#define CHECK_NE(a, b) CHECK((a) != (b))

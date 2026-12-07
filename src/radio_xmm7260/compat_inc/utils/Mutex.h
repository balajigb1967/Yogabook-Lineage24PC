#pragma once
#include <mutex>
namespace android {
class Mutex {
  public:
    using Autolock = std::lock_guard<std::mutex>;
    void lock() { m.lock(); }
    void unlock() { m.unlock(); }
    operator std::mutex&() { return m; }
  private:
    std::mutex m;
};
using AutoMutex = std::lock_guard<Mutex>;
}  // namespace android

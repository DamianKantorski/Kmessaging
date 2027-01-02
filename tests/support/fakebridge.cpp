// A bridge library that does nothing by itself: what the app asks is kept for
// the test, and the test says what comes back, and when. Loaded by the app's
// own code (src/bridge/bridge.cpp) through the same functions as the real one.
#include "kmbridge.h"

#include <deque>
#include <mutex>
#include <string>

namespace {
std::mutex lock;
std::deque<std::string> asked;
kmb_callback callback = nullptr;
void *context = nullptr;
int64_t answer = 1; // what kmb_start() gives
int started = 0, stopped = 0;
}

#define OUT __attribute__((visibility("default")))

extern "C" {
OUT int32_t kmb_abi_version(void) { return KMB_ABI; }

OUT int64_t kmb_start(const uint8_t *, int32_t, kmb_callback cb, void *ctx)
{
    const std::lock_guard<std::mutex> l(lock);
    ++started;
    if (answer > 0) {
        callback = cb;
        context = ctx;
    }
    return answer;
}

OUT int32_t kmb_send(int64_t, const uint8_t *data, int32_t size)
{
    const std::lock_guard<std::mutex> l(lock);
    asked.emplace_back(reinterpret_cast<const char *>(data), size_t(size));
    return KMB_OK;
}

OUT int32_t kmb_stop(int64_t)
{
    const std::lock_guard<std::mutex> l(lock);
    ++stopped;
    callback = nullptr;
    return KMB_OK;
}

// ---- for the test

OUT void fake_reset(int64_t start)
{
    const std::lock_guard<std::mutex> l(lock);
    asked.clear();
    answer = start;
    started = stopped = 0;
}
OUT int fake_started() { return started; }
OUT int fake_stopped() { return stopped; }

// the next thing asked, or false
OUT bool fake_asked(std::string *out)
{
    const std::lock_guard<std::mutex> l(lock);
    if (asked.empty())
        return false;
    *out = asked.front();
    asked.pop_front();
    return true;
}

// from the bridge to the app, on whatever thread this is; false once stopped
OUT bool fake_say(const char *data, int32_t size)
{
    kmb_callback cb;
    void *ctx;
    {
        const std::lock_guard<std::mutex> l(lock);
        cb = callback;
        ctx = context;
    }
    if (!cb)
        return false;
    cb(ctx, reinterpret_cast<const uint8_t *>(data), size);
    return true;
}
}

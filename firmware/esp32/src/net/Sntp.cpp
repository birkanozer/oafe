#include "net/Log.hpp"
#include "net/Sntp.hpp"

#include <Arduino.h>
#include <esp_sntp.h>
#include <sys/time.h>

#include <atomic>

#include "BridgeConfig.hpp"

namespace bridge::sntp
{
namespace
{
bool started = false;
std::atomic<bool> synced{false};  // set in the lwIP task by the sync callback

void onSync(struct timeval *)
{
    synced = true;
}
}  // namespace

void poll(bool staUp)
{
    if (started || !staUp)
        return;
    started = true;
    sntp_set_time_sync_notification_cb(onSync);
    configTime(0, 0, cfg::kNtpServer1, cfg::kNtpServer2);  // UTC; retries on its own while there is no internet
    blog::printf("sntp: started (%s, %s)\n", cfg::kNtpServer1, cfg::kNtpServer2);
}

int64_t utcMs()
{
    if (!synced)  // the system clock may still hold an earlier boot's time (RTC across a soft reset): not trusted
        return 0;
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    return static_cast<int64_t>(tv.tv_sec) * 1000 + tv.tv_usec / 1000;
}
}  // namespace bridge::sntp

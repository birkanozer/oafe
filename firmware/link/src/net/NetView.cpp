#include "net/NetView.hpp"

#include <freertos/FreeRTOS.h>

#include <atomic>
#include <cstdio>

namespace bridge::netview
{
namespace
{
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
View view{};
Nets nets{};
Mount mount{};
nights::Site site{};
std::atomic<bool> quiet{false};
std::atomic<bool> moving{false};
}  // namespace

void dotted(uint32_t ip, char *out, size_t cap)
{
    std::snprintf(out, cap, "%u.%u.%u.%u", static_cast<unsigned>(ip & 0xFF), static_cast<unsigned>((ip >> 8) & 0xFF),
                  static_cast<unsigned>((ip >> 16) & 0xFF), static_cast<unsigned>(ip >> 24));
}

void setMountQuiet(bool q)
{
    quiet.store(q);
}

bool mountQuiet()
{
    return quiet.load();
}

void setMountMoving(bool m)
{
    moving.store(m);
}

bool mountMoving()
{
    return moving.load();
}

void publish(const View &v)
{
    portENTER_CRITICAL(&lock);
    view = v;
    portEXIT_CRITICAL(&lock);
}

View read()
{
    portENTER_CRITICAL(&lock);
    const View v = view;
    portEXIT_CRITICAL(&lock);
    return v;
}

void publishNets(const Nets &n)
{
    portENTER_CRITICAL(&lock);
    nets = n;
    portEXIT_CRITICAL(&lock);
}

void publishMount(const Mount &m)
{
    portENTER_CRITICAL(&lock);
    mount = m;
    portEXIT_CRITICAL(&lock);
}

Mount readMount()
{
    portENTER_CRITICAL(&lock);
    const Mount m = mount;
    portEXIT_CRITICAL(&lock);
    return m;
}

void publishSite(const nights::Site &s)
{
    portENTER_CRITICAL(&lock);
    site = s;
    portEXIT_CRITICAL(&lock);
}

nights::Site readSite()
{
    portENTER_CRITICAL(&lock);
    const nights::Site s = site;
    portEXIT_CRITICAL(&lock);
    return s;
}

Nets readNets()
{
    portENTER_CRITICAL(&lock);
    const Nets n = nets;
    portEXIT_CRITICAL(&lock);
    return n;
}
}  // namespace bridge::netview

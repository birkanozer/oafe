#include "net/NetView.hpp"

#include <freertos/FreeRTOS.h>

#include <atomic>

namespace bridge::netview
{
namespace
{
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
View view{};
Nets nets{};
std::atomic<bool> quiet{false};
std::atomic<bool> moving{false};
}  // namespace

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

Nets readNets()
{
    portENTER_CRITICAL(&lock);
    const Nets n = nets;
    portEXIT_CRITICAL(&lock);
    return n;
}
}  // namespace bridge::netview

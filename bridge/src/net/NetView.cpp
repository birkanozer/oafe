#include "net/NetView.hpp"

#include <freertos/FreeRTOS.h>

#include <atomic>

namespace bridge::netview
{
namespace
{
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
View view{};
std::atomic<bool> quiet{false};
}  // namespace

void setMountQuiet(bool q)
{
    quiet.store(q);
}

bool mountQuiet()
{
    return quiet.load();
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
}  // namespace bridge::netview

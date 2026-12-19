#pragma once

#include <cstdint>

#include "core/CamTemp.hpp"

// The camera's NTC temperature sensor on cfg::kCamTempPin (GPIO2, ADC1 channel 1; -1 = the board has none), divider
// 3.3 V -> rFixed -> pin -> NTC -> GND. The setting (on, NtcCfg) is in NVS ("ntc1"), Off by default: a board whose IO2
// LED hangs on the pin reads a plausible but wrong temperature with no NTC fitted. core/CamTemp does the maths.
namespace bridge::camtemp
{
struct Reading
{
    bool on;       // the setting
    bool have;     // celsius is a reading (on, a pin, and the node voltage in range)
    float celsius;
    int mv;        // the last node voltage, 0 until the first one
    NtcCfg ntc;    // the setting, in the same snapshot
};
struct Cfg
{
    bool on;
    NtcCfg ntc;
};

void setup();           // setup(): loads the setting from NVS (internal stack); the pin needs no setup (analogRead)
void tick(uint32_t now);  // the loop task: every 2 s, the average of 32 ADC reads
Reading read();         // any task
Cfg cfg();              // any task
// Any task (httpd's too): false when a value is out of range (core ntcCfgValid), else the setting is live at once and
// stored by a short task of its own (never an NVS write from the caller).
bool set(bool on, const NtcCfg &ntc);
}  // namespace bridge::camtemp

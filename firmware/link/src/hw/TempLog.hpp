#pragma once

#include <esp_http_server.h>

#include <cstdint>

#include "core/TempLog.hpp"

// The temperature log (m30). add() runs in the loop task every 10 s (at the die timer): the ESP32 die temperature the
// loop just read (temperatureRead() stays there) and the camera NTC (camtemp::read(), only when trusted) become one
// sample in a PSRAM ring (the newest 2160 = 6 h) and in a short queue for the writer task, which appends a line to
// /OAFE/LOGS/TEMP_<yyyymmdd>.csv (UTC date; TEMP_NODATE.csv with no clock) through sd::job, only while sd::writable().
// A full queue (card slow or gone) drops its oldest sample; no card: RAM only.
// GET /api/temps (httpd task, open to every page): the ring as one-minute means (core slotMeans: step 60, 360 one-minute slots by UTC time, ~4 KB),
// oldest first, from a PSRAM copy taken under the mutex and sent in chunks. The loop's push never waits for that copy: a busy
// mutex skips the ring push (the card still gets the sample). The writer task's stack is in PSRAM (it never touches flash).
// When the clock first turns valid add() stamps this boot's earlier samples; the writer task then reads the card's CSV tail once and puts the
// last 6 h of earlier rows into the ring before them (a reboot keeps the chart).
namespace bridge::templog
{
bool begin();  // setup(): the ring, the queue and the writer task; false when out of memory (the log is then off)
void add(float chipC, uint32_t nowMs);
esp_err_t getTemps(httpd_req_t *req);
}  // namespace bridge::templog

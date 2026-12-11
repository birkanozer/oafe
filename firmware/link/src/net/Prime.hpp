#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Prime.hpp"

// The prime phone on the board (core/Prime, plans/m12-prime-phone/design.md): the state under one lock for the httpd task
// (role checks, /api/prime, the WebSocket upgrade) and the loop (tick, Stellarium, slot roles); the stored id in NVS
// (`prime`, namespace cfg::kNvsNamespace), written by a short task of its own (never from the loop or the httpd task).
// No function waits.
namespace bridge::prime
{
void begin();  // setup(), before the RAW DMA reserve: loads the stored id

// Any task. id may be null or invalid (no id).
bool control(const char *id);
bool claim(const char *id);  // a WebSocket upgrade with a valid id while none is stored; saves
bool has();
void clear();  // console `prime clear`; saves (erases the key)

// Loop task.
void primeLive(bool open);      // ws::poll, every pass
void tick();                    // the take window and the lease; saves a handover
uint32_t handovers();           // the loop ends the leased runs when it changes
void stellarium(const char *cmd, size_t len);  // net/Tcp4030, every client command

// Any task (httpd): POST /api/prime actions and the bodies.
Take take(const char *id);
bool keep(const char *id);
bool give(const char *id);
bool cancel(const char *id);
size_t getBody(const char *id, char *out, size_t cap);  // also renews the requester's lease
size_t pushBody(char *out, size_t cap);

struct View
{
    bool has;
    bool pending;
    bool live;
    uint32_t left;
};
View view();  // console `prime`: flags only, never the id

// Reads a phone id from a header or query value (16 lowercase hex); out is "" when there is none.
void idFrom(const char *value, char out[kIdLen + 1]);
}  // namespace bridge::prime

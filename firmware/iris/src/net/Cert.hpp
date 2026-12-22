#pragma once

#include <cstdint>

#include "core/Cert.hpp"

// The device's TLS certificate and key, in NVS "oac" key "tlspair" (core/Cert: one blob, so never half written). Made
// once, never when the stored pair still parses and matches; a damaged, half-written, other-version or non-matching
// entry is made again (one more warning on the phones). The private key is never logged and never leaves the device; the
// buffers that held it are zeroed after use.
namespace iris::cert
{
// setup(), after wifi::begin() and before the camera takes its memory, with the radio and the ADC not yet started (the
// task runs the SAR ADC noise source for the RNG meanwhile and stops it again). Checks the stored pair and makes and
// stores one when needed, in a task of its own with a stack big enough for the curve maths (NVS needs an internal one);
// waits for it (the work is bounded). True when a good pair is stored. One log line: time, internal heap used, stack left.
bool begin();

// The front door, once: the pair begin() settled on, which then exists only in `out` (the caller wipes it when the TLS
// context has its copy). When none could be stored or read it is one made for this boot only, so the page stays
// reachable over HTTPS (one more warning on the phones). False: not even that could be made.
bool take(Pair &out);
}  // namespace iris::cert

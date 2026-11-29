#pragma once

#include <cstddef>

// Just enough JSON for the bridge's small API bodies, bounded and allocation-free.
namespace bridge
{
// Reads the string value of `key` from a flat JSON object: {"k":"v", ...}. Number, true, false and null values are
// skipped; a nested object or array, a duplicate key, bad escapes or trailing text make the whole body invalid.
// Returns false when the body is invalid or the value (UTF-8, NUL-terminated) does not fit `cap`. On true, `found` says
// whether the key was there; `out` holds its value when found.
bool jsonFlatString(const char *json, size_t n, const char *key, char *out, size_t cap, bool &found);

// Writes `in` as a JSON string body (no quotes): '"' and '\\' escaped, control bytes as \u00XX. False when it does not
// fit `cap` (with NUL).
bool jsonEscape(const char *in, char *out, size_t cap);
}  // namespace bridge

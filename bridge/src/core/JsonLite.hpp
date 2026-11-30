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

// Like jsonFlatString for a key whose value is an integer: optional '-', 1..9 digits, nothing else (no fraction,
// exponent or leading '+'). A string, true/false/null or any other number there makes it false.
bool jsonFlatInt(const char *json, size_t n, const char *key, long &out, bool &found);

// Like jsonFlatInt for a plain decimal: optional '-', 1..6 digits, optionally '.' and 1..6 digits (no exponent, no
// leading '+' or '.').
bool jsonFlatDecimal(const char *json, size_t n, const char *key, double &out, bool &found);

// Like jsonFlatString for a key whose value is true or false.
bool jsonFlatBool(const char *json, size_t n, const char *key, bool &out, bool &found);
}  // namespace bridge

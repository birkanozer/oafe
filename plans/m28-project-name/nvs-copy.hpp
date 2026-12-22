#pragma once
// One-time bench helper for the m28 rename: copies every NVS key of "oae" to "oac" and reads it back. "oae" is never
// changed, so the old firmware keeps working. Runs at each boot: "oae" is the source until m28 is installed.
#include <Arduino.h>
#include <cstring>
#include <memory>
#include <nvs.h>
namespace bridge::spike
{
inline bool copyKey(nvs_handle_t from, nvs_handle_t to, const nvs_entry_info_t &e)
{
#define OAC_INT(T, t, name) \
    case T: { t a{}, b{}; \
        return nvs_get_##name(from, e.key, &a) == ESP_OK && nvs_set_##name(to, e.key, a) == ESP_OK && \
               nvs_get_##name(to, e.key, &b) == ESP_OK && a == b; }
    switch (e.type)
    {
        OAC_INT(NVS_TYPE_U8, uint8_t, u8)
        OAC_INT(NVS_TYPE_I8, int8_t, i8)
        OAC_INT(NVS_TYPE_U16, uint16_t, u16)
        OAC_INT(NVS_TYPE_I16, int16_t, i16)
        OAC_INT(NVS_TYPE_U32, uint32_t, u32)
        OAC_INT(NVS_TYPE_I32, int32_t, i32)
        OAC_INT(NVS_TYPE_U64, uint64_t, u64)
        OAC_INT(NVS_TYPE_I64, int64_t, i64)
        case NVS_TYPE_STR:
        case NVS_TYPE_BLOB:
        {
            const bool s = e.type == NVS_TYPE_STR;
            size_t n = 0, m = 0;
            if ((s ? nvs_get_str(from, e.key, nullptr, &n) : nvs_get_blob(from, e.key, nullptr, &n)) != ESP_OK)
                return false;
            m = n;
            std::unique_ptr<char[]> a(new char[n + 1]()), b(new char[n + 1]());
            if (s)
                return nvs_get_str(from, e.key, a.get(), &n) == ESP_OK && nvs_set_str(to, e.key, a.get()) == ESP_OK &&
                       nvs_get_str(to, e.key, b.get(), &m) == ESP_OK && n == m && std::memcmp(a.get(), b.get(), n) == 0;
            return nvs_get_blob(from, e.key, a.get(), &n) == ESP_OK && nvs_set_blob(to, e.key, a.get(), n) == ESP_OK &&
                   nvs_get_blob(to, e.key, b.get(), &m) == ESP_OK && n == m && std::memcmp(a.get(), b.get(), n) == 0;
        }
        default: return false;
    }
#undef OAC_INT
}
inline int copied = 0, failed = 0;  // printed later too: the USB port may not be up at boot
inline void copyNvs()
{
    nvs_handle_t from, to;
    if (nvs_open("oae", NVS_READONLY, &from) != ESP_OK) { Serial.println("nvs copy: no oae"); return; }
    if (nvs_open("oac", NVS_READWRITE, &to) != ESP_OK) { nvs_close(from); Serial.println("nvs copy: oac FAILED"); return; }
    int ok = 0, bad = 0;
    nvs_iterator_t it = nullptr;
    for (esp_err_t r = nvs_entry_find("nvs", "oae", NVS_TYPE_ANY, &it); r == ESP_OK; r = nvs_entry_next(&it))
    {
        nvs_entry_info_t e;
        nvs_entry_info(it, &e);
        if (copyKey(from, to, e)) ++ok;
        else { ++bad; Serial.printf("nvs copy: %s FAILED\n", e.key); }
    }
    nvs_release_iterator(it);
    const bool c = nvs_commit(to) == ESP_OK;
    nvs_close(to);
    nvs_close(from);
    copied = ok; failed = bad + !c;
}
}  // namespace bridge::spike

#include "net/Cert.hpp"

#include <Arduino.h>
#include <bootloader_random.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <mbedtls/asn1.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/ecp.h>
#include <mbedtls/entropy.h>
#include <mbedtls/oid.h>
#include <mbedtls/pk.h>
#include <mbedtls/platform_util.h>
#include <mbedtls/x509_crt.h>
#include <nvs.h>
#include <nvs_flash.h>

#include <cstdio>
#include <cstring>

#include "IrisConfig.hpp"
#include "net/Log.hpp"
#include "net/TlsMem.hpp"

namespace iris::cert
{
namespace
{
constexpr const char *kKey          = "tlspair";  // NVS key, at most 15 chars
constexpr uint32_t kStack           = 8192;       // internal (NVS needs it); the log line reports the stack left, check it on the board

struct Job
{
    TaskHandle_t caller;
    volatile bool ok;
    Pair pair;  // this boot's, until take()
};
Job job;

struct Rng
{
    mbedtls_entropy_context ent;
    mbedtls_ctr_drbg_context drbg;
    Rng()
    {
        mbedtls_entropy_init(&ent);
        mbedtls_ctr_drbg_init(&drbg);
    }
    ~Rng()
    {
        mbedtls_ctr_drbg_free(&drbg);
        mbedtls_entropy_free(&ent);
    }
    bool seed()
    {
        return mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &ent, nullptr, 0) == 0;
    }
};

// ESP_OK: the blob was read and `e` says what it is. ESP_ERR_NVS_NOT_FOUND: nothing stored. Anything else: NVS could
// not be read, which says nothing about the pair.
esp_err_t read(Pair &p, Entry &e)
{
    uint8_t blob[kEntryMax];
    size_t n = 0;
    nvs_handle_t h;
    esp_err_t r = nvs_open(cfg::kNvsNamespace, NVS_READONLY, &h);
    if (r != ESP_OK)
        return r;
    r = nvs_get_blob(h, kKey, nullptr, &n);
    if (r == ESP_OK && n <= sizeof(blob))
        r = nvs_get_blob(h, kKey, blob, &n);
    nvs_close(h);
    if (r == ESP_OK)
        e = n > sizeof(blob) ? Entry::Size : unpack(blob, n, p);  // too long: Entry::Size
    mbedtls_platform_zeroize(blob, sizeof(blob));
    return r;
}

bool noMemory(int rc)
{
    return rc == MBEDTLS_ERR_PK_ALLOC_FAILED || rc == MBEDTLS_ERR_X509_ALLOC_FAILED || rc == MBEDTLS_ERR_ECP_ALLOC_FAILED ||
           rc == MBEDTLS_ERR_MPI_ALLOC_FAILED;
}

// 1: the key parses, the certificate parses and holds this key's public half. 0: it does not. -1: mbedTLS ran out of
// memory, which says nothing about the pair (a good pair must not be thrown away for that). pk_parse_key reports an
// allocation failure as KEY_INVALID_FORMAT, so any failure with a new allocation failure in this task counts as memory.
int matches(const Pair &p, Rng &rng)
{
    const uint32_t fails = tlsmem::taskFails();
    mbedtls_pk_context k;
    mbedtls_x509_crt c;
    mbedtls_pk_init(&k);
    mbedtls_x509_crt_init(&c);
    int rc = mbedtls_pk_parse_key(&k, p.key, p.keyLen, nullptr, 0, mbedtls_ctr_drbg_random, &rng.drbg);
    if (rc == 0)
        rc = mbedtls_x509_crt_parse_der(&c, p.cert, p.certLen);
    if (rc == 0)
        rc = mbedtls_pk_check_pair(&c.pk, &k, mbedtls_ctr_drbg_random, &rng.drbg);
    mbedtls_x509_crt_free(&c);
    mbedtls_pk_free(&k);  // zeroes the private scalar
    return rc == 0 ? 1 : noMemory(rc) || tlsmem::taskFails() != fails ? -1 : 0;
}

// DER written at the end of a buffer of `cap` bytes, `n` long (a negative n is an mbedTLS error): moved to the front, the
// rest zeroed.
size_t toFront(uint8_t *buf, size_t cap, int n)
{
    if (n <= 0 || size_t(n) > cap)
        return 0;
    std::memmove(buf, buf + cap - n, n);
    mbedtls_platform_zeroize(buf + n, cap - n);
    return size_t(n);
}

bool make(Pair &p, Rng &rng)
{
    p.wipe();
    char dns[40], subject[48];
    uint8_t serial[kSerialLen];
    const size_t dn = dnsName(cfg::kMdnsHost, dns, sizeof(dns));
    if (!dn)
        return false;
    std::snprintf(subject, sizeof(subject), "CN=%s", dns);
    if (mbedtls_ctr_drbg_random(&rng.drbg, serial, sizeof(serial)) != 0)
        return false;
    fixSerial(serial);

    mbedtls_pk_context pk;
    mbedtls_x509write_cert w;
    mbedtls_pk_init(&pk);
    mbedtls_x509write_crt_init(&w);
    mbedtls_asn1_sequence eku{};
    eku.buf.tag = MBEDTLS_ASN1_OID;
    eku.buf.p   = reinterpret_cast<unsigned char *>(const_cast<char *>(MBEDTLS_OID_SERVER_AUTH));
    eku.buf.len = MBEDTLS_OID_SIZE(MBEDTLS_OID_SERVER_AUTH);
    eku.next    = nullptr;
    // SAN: dNSName oac.local, then iPAddress (the buffers outlive the call: the list is only read by it).
    mbedtls_x509_san_list ipSan{}, dnsSan{};
    ipSan.node.type                              = MBEDTLS_X509_SAN_IP_ADDRESS;
    ipSan.node.san.unstructured_name.p           = const_cast<unsigned char *>(kApIp);
    ipSan.node.san.unstructured_name.len         = sizeof(kApIp);
    dnsSan.node.type                             = MBEDTLS_X509_SAN_DNS_NAME;
    dnsSan.node.san.unstructured_name.p          = reinterpret_cast<unsigned char *>(dns);
    dnsSan.node.san.unstructured_name.len        = dn;
    dnsSan.next                                  = &ipSan;

    bool ok = mbedtls_pk_setup(&pk, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY)) == 0 &&
              mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(pk), mbedtls_ctr_drbg_random, &rng.drbg) == 0;
    if (ok)
    {
        mbedtls_x509write_crt_set_version(&w, MBEDTLS_X509_CRT_VERSION_3);
        mbedtls_x509write_crt_set_md_alg(&w, MBEDTLS_MD_SHA256);
        mbedtls_x509write_crt_set_subject_key(&w, &pk);
        mbedtls_x509write_crt_set_issuer_key(&w, &pk);
        ok = mbedtls_x509write_crt_set_subject_name(&w, subject) == 0 &&
             mbedtls_x509write_crt_set_issuer_name(&w, subject) == 0 &&
             mbedtls_x509write_crt_set_serial_raw(&w, serial, sizeof(serial)) == 0 &&
             mbedtls_x509write_crt_set_validity(&w, kNotBefore, kNotAfter) == 0 &&
             mbedtls_x509write_crt_set_basic_constraints(&w, 0, -1) == 0 &&
             mbedtls_x509write_crt_set_subject_key_identifier(&w) == 0 &&
             mbedtls_x509write_crt_set_key_usage(&w, MBEDTLS_X509_KU_DIGITAL_SIGNATURE) == 0 &&
             mbedtls_x509write_crt_set_ext_key_usage(&w, &eku) == 0 &&
             mbedtls_x509write_crt_set_subject_alternative_name(&w, &dnsSan) == 0;
    }
    if (ok)
    {
        p.certLen = toFront(p.cert, kCertMax,
                            mbedtls_x509write_crt_der(&w, p.cert, kCertMax, mbedtls_ctr_drbg_random, &rng.drbg));
        p.keyLen  = toFront(p.key, kKeyMax, mbedtls_pk_write_key_der(&pk, p.key, kKeyMax));
        ok        = p.certLen && p.keyLen;
    }
    mbedtls_x509write_crt_free(&w);
    mbedtls_pk_free(&pk);
    mbedtls_platform_zeroize(serial, sizeof(serial));
    if (!ok)
        p.wipe();
    return ok;
}

bool store(const Pair &p)
{
    uint8_t blob[kEntryMax];
    const size_t n = pack(p, blob, sizeof(blob));
    bool ok        = false;
    Preferences prefs;
    if (n && prefs.begin(cfg::kNvsNamespace, false))
    {
        ok = prefs.putBytes(kKey, blob, n) == n;
        prefs.end();
    }
    mbedtls_platform_zeroize(blob, sizeof(blob));
    return ok;
}

void task(void *)
{
    const uint32_t t0   = millis();
    const uint32_t free0 = tlsmem::heap().free;
    tlsmem::lowReset();
    // The radio is not started yet (wifi::begin() only prepares it), so the hardware RNG would not be truly random: the
    // SAR ADC noise source runs for the key's sake, and is off again before the ADC or the radio is used.
    bootloader_random_enable();
    Pair p;
    Rng rng;
    const char *how = "FAILED, no pair";
    bool ok         = false;
    if (!rng.seed())
        blog::printf("cert: random generator failed to seed\n");
    else
    {
        how               = "kept";
        Entry e           = Entry::Missing;
        const esp_err_t r = read(p, e);
        const bool stored = r == ESP_OK;
        const int m       = stored && e == Entry::Ok ? matches(p, rng) : 0;
        ok                = m != 0 && stored && e == Entry::Ok;
        if (r != ESP_OK && r != ESP_ERR_NVS_NOT_FOUND)  // could not read: whatever is stored stays
            blog::printf("cert: NVS read failed (%s), stored pair kept\n", esp_err_to_name(r));
        else if (m < 0)  // the pair is there and was not judged
            how = "kept, unchecked (out of memory)";
        else if (!ok)
        {
            how = stored ? "made again" : "made (first boot)";
            if (stored && e == Entry::Ok)
                blog::printf("cert: stored key and certificate do not match\n");
            else if (stored)
                blog::printf("cert: stored entry refused (%s)\n", entryName(e));
            ok = make(p, rng) && store(p);
            if (ok)  // read it back the way the front door will
            {
                ok = read(p, e) == ESP_OK && e == Entry::Ok && matches(p, rng) != 0;
                if (!ok)
                    blog::printf("cert: read-back of the new pair failed\n");
            }
            else
                blog::printf("cert: could not make or store a pair\n");
        }
        // The page must stay reachable: a pair of this boot only, stored nowhere (NVS broken or unreadable). The next
        // boot tries the stored one again; the phone warns once more meanwhile.
        if (ok)
            job.pair = p;
        else if (make(p, rng))
        {
            how      = "FAILED, a temporary pair for this boot";
            job.pair = p;
        }
        else
            how = "FAILED, no pair";
    }
    p.wipe();
    bootloader_random_disable();
    const uint32_t low = tlsmem::low();
    nvs_stats_t ns{};
    nvs_get_stats(nullptr, &ns);
    blog::printf("cert: %s in %u ms, internal heap used by mbedTLS %u B (free before %u), stack left %u B, NVS %u of %u entries used\n",
                 how, unsigned(millis() - t0), unsigned(free0 > low ? free0 - low : 0), unsigned(free0),
                 unsigned(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t)), unsigned(ns.used_entries),
                 unsigned(ns.total_entries));
    job.ok = ok;
    xTaskNotifyGive(job.caller);
    vTaskDelete(nullptr);
}
}  // namespace

bool begin()
{
    job.caller = xTaskGetCurrentTaskHandle();
    job.ok     = false;
    ulTaskNotifyTake(pdTRUE, 0);  // a stale notification from an earlier task
    if (xTaskCreatePinnedToCore(task, "oaccert", kStack, nullptr, tskIDLE_PRIORITY + 1, nullptr, 0) != pdPASS)
    {
        blog::printf("cert: task not created\n");
        return false;
    }
    // No timeout: the task enables the ADC noise source and must disable it before setup() goes on; its work is bounded.
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    return job.ok;
}

bool take(Pair &out)
{
    out = job.pair;
    job.pair.wipe();
    return out.keyLen > 0;
}
}  // namespace iris::cert

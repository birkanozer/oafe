// THROWAWAY bench spike for the OAE bridge (ESP32-S3 CAM). Never merged. No tests, no polish.
// Answers the checklist in plans/bridge-webui/plan.md "Slice 1: spike-bridge". See ../README.md.
#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>

// ---------------------------------------------------------------------------------------------
// *** SET THESE FOR YOUR BOARD ***
// !!! ROBIN_RX_PIN / ROBIN_TX_PIN are PLACEHOLDERS. Pick two FREE GPIOs on YOUR board.
// !!! Not the camera pins, not flash/PSRAM (26-37 on octal-PSRAM modules), not USB (19/20).
// !!! On Freenove-style ESP32-S3 CAM boards 17/18 are camera data lines (Y8/Y7), do NOT use them.
// !!! Recording which two GPIOs work with the camera attached is a checklist item.
// ---------------------------------------------------------------------------------------------
#define ROBIN_RX_PIN 1  // ESP32 RX  <- Robin USART2 TX (PA2)   PLACEHOLDER
#define ROBIN_TX_PIN 2  // ESP32 TX  -> Robin USART2 RX (PA3)   PLACEHOLDER
#define ROBIN_BAUD   115200

// Hotspot to join first (leave SSID empty to go straight to the access point).
#define SPIKE_STA_SSID ""
#define SPIKE_STA_PASS ""
#define SPIKE_AP_SSID  "OAE-Bridge"
#define SPIKE_AP_PASS  "oae12345"
#define STA_TIMEOUT_MS 20000

// 1: DNS catch-all on the AP + /generate_204 (204) and /hotspot-detect.html (200 "Success").
#define SPIKE_CAPTIVE_RESPONDER 0
// 1: init esp32-camera and serve /stream (MJPEG) on port 81.
#define SPIKE_CAMERA 0

// The GitHub Pages hop (see README). Origin is what the page checks event.origin against.
#define PAGES_ORIGIN "https://birkanozer.github.io"
#define PAGES_HOP_URL PAGES_ORIGIN "/oae-firmware/loc.html"

#if SPIKE_CAPTIVE_RESPONDER
#include <DNSServer.h>
static DNSServer dns;
#endif

#if SPIKE_CAMERA
#include "esp_camera.h"
// Placeholder: Freenove ESP32-S3 WROOM CAM pin map. CHECK YOUR BOARD.
#define CAM_PIN_PWDN  -1
#define CAM_PIN_RESET -1
#define CAM_PIN_XCLK  15
#define CAM_PIN_SIOD  4
#define CAM_PIN_SIOC  5
#define CAM_PIN_D7    16  // Y9
#define CAM_PIN_D6    17  // Y8
#define CAM_PIN_D5    18  // Y7
#define CAM_PIN_D4    12  // Y6
#define CAM_PIN_D3    10  // Y5
#define CAM_PIN_D2    8   // Y4
#define CAM_PIN_D1    9   // Y3
#define CAM_PIN_D0    11  // Y2
#define CAM_PIN_VSYNC 6
#define CAM_PIN_HREF  7
#define CAM_PIN_PCLK  13
#endif

static const char PAGE[] = R"HTML(<!doctype html>
<html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>OAE bridge spike</title>
<style>body{font:16px system-ui;margin:12px}input{font:inherit;padding:6px}button{font:inherit;padding:6px 10px;margin:2px 0}
pre{background:#eee;padding:6px;white-space:pre-wrap;word-break:break-all;max-height:30vh;overflow:auto}
#st{font-weight:bold}.ok{color:#080}.bad{color:#b00}</style></head><body>
<h3>OAE bridge spike</h3>
<div>WebSocket: <span id="st" class="bad">closed</span></div>
<p><input id="cmd" value=":GVP#" size="14"> <button id="send">Send</button></p>
<p><label><input type="checkbox" id="poll"> Poll :GR#/:GD# every second</label></p>
<pre id="log"></pre>
<p><button id="loc">Use phone location (popup)</button>
<button id="loc2">Use phone location (same tab)</button></p>
<pre id="locout">no location yet</pre>
<pre id="info"></pre>
<script>
const PAGES_ORIGIN = "__PAGES_ORIGIN__", HOP = "__HOP__";
const $ = id => document.getElementById(id);
const log = s => { const l = $('log'); l.textContent = (new Date().toISOString().slice(11,23) + ' ' + s + '\n' + l.textContent).slice(0, 4000); };
let ws;
function connect() {
  ws = new WebSocket('ws://' + location.host + '/ws');
  ws.onopen = () => { $('st').textContent = 'open'; $('st').className = 'ok'; };
  ws.onclose = () => { $('st').textContent = 'closed'; $('st').className = 'bad'; setTimeout(connect, 1500); };
  ws.onmessage = e => log('< ' + JSON.stringify(e.data));
}
connect();
function send(s) { if (ws.readyState === 1) { ws.send(s); log('> ' + JSON.stringify(s)); } else log('ws not open'); }
$('send').onclick = () => send($('cmd').value);
setInterval(() => { if ($('poll').checked) send(':GR#:GD#'); }, 1000);
function showLoc(src, d) { $('locout').textContent = src + ': ' + JSON.stringify(d); }
window.addEventListener('message', e => {
  if (e.origin !== PAGES_ORIGIN) { log('ignored message from ' + e.origin); return; }
  showLoc('postMessage', e.data);
});
const back = () => HOP + '?r=' + encodeURIComponent(location.href.split('#')[0]);
$('loc').onclick = () => { const w = window.open(back(), '_blank'); if (!w) location.href = back(); };
$('loc2').onclick = () => { location.href = back(); };
const m = location.hash.match(/^#loc=(.*)$/);
if (m) { const p = m[1].split(','); showLoc('hash', { lat: p[0], lon: p[1], alt: p[2], acc: p[3] }); history.replaceState(null, '', location.pathname); }
$('info').textContent = 'userAgent: ' + navigator.userAgent + '\nisSecureContext: ' + isSecureContext + '\nurl: ' + location.href;
</script></body></html>)HTML";

static AsyncWebServer http(80);
static AsyncWebSocket ws("/ws");
static WiFiServer tcp(4030);
static WiFiClient tcpClient;

// WebSocket replies: bytes from the Robin within 300 ms of a WS send go back to that client.
static volatile uint32_t wsClientId = 0;
static volatile uint32_t wsDeadline = 0;
static String wsReply;

static void onWs(AsyncWebSocket *, AsyncWebSocketClient *c, AwsEventType type, void *arg, uint8_t *data, size_t len) {
  if (type == WS_EVT_CONNECT) {
    Serial.printf("ws connect %u\n", c->id());
  } else if (type == WS_EVT_DATA) {
    auto *info = (AwsFrameInfo *)arg;
    if (info->final && info->index == 0 && info->len == len) {
      Serial1.write(data, len);
      wsClientId = c->id();
      wsDeadline = millis() + 300;
    }
  }
}

static void startNet() {
  WiFi.setHostname("oae");
  bool sta = false;
  if (strlen(SPIKE_STA_SSID)) {
    WiFi.mode(WIFI_STA);
    WiFi.begin(SPIKE_STA_SSID, SPIKE_STA_PASS);
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < STA_TIMEOUT_MS) delay(250);
    sta = WiFi.status() == WL_CONNECTED;
    if (!sta) { WiFi.disconnect(true); Serial.println("STA failed, falling back to AP"); }
  }
  if (sta) {
    Serial.printf("STA joined %s, IP %s\n", SPIKE_STA_SSID, WiFi.localIP().toString().c_str());
  } else {
    WiFi.mode(WIFI_AP);
    bool ok = WiFi.softAP(SPIKE_AP_SSID, SPIKE_AP_PASS);
    Serial.printf("softAP=%d AP %s / %s, IP %s\n", ok, SPIKE_AP_SSID, SPIKE_AP_PASS, WiFi.softAPIP().toString().c_str());
#if SPIKE_CAPTIVE_RESPONDER
    dns.start(53, "*", WiFi.softAPIP());
    Serial.println("DNS catch-all on");
#endif
  }
  if (MDNS.begin("oae")) { MDNS.addService("http", "tcp", 80); Serial.println("mDNS oae.local"); }
}

#if SPIKE_CAMERA
static void streamTask(void *) {
  WiFiServer s(81);
  s.begin();
  for (;;) {
    WiFiClient c = s.accept();
    if (!c) { delay(20); continue; }
    uint32_t t0 = millis();
    while (c.connected() && !c.available() && millis() - t0 < 1000) delay(5);
    while (c.available()) c.read();  // swallow the request
    c.print("HTTP/1.1 200 OK\r\nContent-Type: multipart/x-mixed-replace;boundary=frame\r\n"
            "Access-Control-Allow-Origin: *\r\nCache-Control: no-cache\r\n\r\n");
    uint32_t frames = 0, tf = millis();
    while (c.connected()) {
      camera_fb_t *fb = esp_camera_fb_get();
      if (!fb) { delay(10); continue; }
      size_t len = fb->len;
      c.printf("--frame\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n", (unsigned)len);
      size_t w = c.write(fb->buf, len);
      c.print("\r\n");
      esp_camera_fb_return(fb);
      if (w != len) break;
      frames++;
      if (millis() - tf >= 1000) {
        Serial.printf("mjpeg %.1f fps\n", frames * 1000.0 / (millis() - tf));
        frames = 0;
        tf = millis();
      }
    }
    c.stop();
  }
}

static void startCamera() {
  camera_config_t cfg = {};
  cfg.ledc_channel = LEDC_CHANNEL_0;
  cfg.ledc_timer = LEDC_TIMER_0;
  cfg.pin_d0 = CAM_PIN_D0; cfg.pin_d1 = CAM_PIN_D1; cfg.pin_d2 = CAM_PIN_D2; cfg.pin_d3 = CAM_PIN_D3;
  cfg.pin_d4 = CAM_PIN_D4; cfg.pin_d5 = CAM_PIN_D5; cfg.pin_d6 = CAM_PIN_D6; cfg.pin_d7 = CAM_PIN_D7;
  cfg.pin_xclk = CAM_PIN_XCLK; cfg.pin_pclk = CAM_PIN_PCLK; cfg.pin_vsync = CAM_PIN_VSYNC;
  cfg.pin_href = CAM_PIN_HREF; cfg.pin_sccb_sda = CAM_PIN_SIOD; cfg.pin_sccb_scl = CAM_PIN_SIOC;
  cfg.pin_pwdn = CAM_PIN_PWDN; cfg.pin_reset = CAM_PIN_RESET;
  cfg.xclk_freq_hz = 20000000;
  cfg.pixel_format = PIXFORMAT_JPEG;
  cfg.frame_size = FRAMESIZE_VGA;  // 640x480
  cfg.jpeg_quality = 12;
  cfg.fb_count = 2;
  cfg.fb_location = CAMERA_FB_IN_PSRAM;
  cfg.grab_mode = CAMERA_GRAB_LATEST;
  esp_err_t e = esp_camera_init(&cfg);
  if (e != ESP_OK) { Serial.printf("camera init failed 0x%x\n", e); return; }
  Serial.println("camera ok, MJPEG on :81/stream");
  xTaskCreatePinnedToCore(streamTask, "mjpeg", 8192, nullptr, 1, nullptr, 0);
}
#endif

void setup() {
  Serial.begin(115200);
  delay(300);  // do not rely on the host catching boot lines: loop() repeats everything (heartbeat)
  Serial.printf("\n== OAE bridge spike ==\nchip %s rev %d, %d cores\nflash %u bytes\nPSRAM %u bytes (free %u)\n",
                ESP.getChipModel(), ESP.getChipRevision(), ESP.getChipCores(), (unsigned)ESP.getFlashChipSize(),
                (unsigned)ESP.getPsramSize(), (unsigned)ESP.getFreePsram());
  Serial1.begin(ROBIN_BAUD, SERIAL_8N1, ROBIN_RX_PIN, ROBIN_TX_PIN);
  Serial.printf("Robin UART: RX GPIO%d TX GPIO%d @ %d\n", ROBIN_RX_PIN, ROBIN_TX_PIN, ROBIN_BAUD);

  startNet();

  ws.onEvent(onWs);
  http.addHandler(&ws);
  http.on("/", HTTP_GET, [](AsyncWebServerRequest *r) {
    String p(PAGE);
    p.replace("__PAGES_ORIGIN__", PAGES_ORIGIN);
    p.replace("__HOP__", PAGES_HOP_URL);
    r->send(200, "text/html", p);
  });
#if SPIKE_CAPTIVE_RESPONDER
  http.on("/generate_204", HTTP_GET, [](AsyncWebServerRequest *r) { r->send(204); });
  http.on("/hotspot-detect.html", HTTP_GET, [](AsyncWebServerRequest *r) {
    r->send(200, "text/html", "<HTML><HEAD><TITLE>Success</TITLE></HEAD><BODY>Success</BODY></HTML>");
  });
#endif
  http.onNotFound([](AsyncWebServerRequest *r) { r->send(404, "text/plain", "not found"); });
  http.begin();
  tcp.begin();
  tcp.setNoDelay(true);
  Serial.println("HTTP :80, WS /ws, TCP :4030 up");

#if SPIKE_CAMERA
  startCamera();
#endif
}

void loop() {
#if SPIKE_CAPTIVE_RESPONDER
  dns.processNextRequest();
#endif
  // TCP :4030, one client (a newer one replaces the old one).
  WiFiClient nc = tcp.accept();
  if (nc) {
    if (tcpClient) tcpClient.stop();
    tcpClient = nc;
    tcpClient.setNoDelay(true);
    Serial.println("tcp client connected");
  }
  if (tcpClient && !tcpClient.connected()) { tcpClient.stop(); Serial.println("tcp client gone"); }
  if (tcpClient && tcpClient.available()) {
    uint8_t b[256];
    int n = tcpClient.read(b, sizeof b);
    if (n > 0) Serial1.write(b, n);
  }

  // UART -> TCP client and (within 300 ms of a WS send) -> that WS client.
  uint8_t rb[256];
  size_t n = 0;
  while (Serial1.available() && n < sizeof rb) rb[n++] = Serial1.read();
  if (n) {
    if (tcpClient) tcpClient.write(rb, n);
    if ((int32_t)(wsDeadline - millis()) > 0) wsReply.concat((const char *)rb, n);
  }
  if (wsClientId && (int32_t)(wsDeadline - millis()) <= 0) {
    if (wsReply.length()) { ws.text(wsClientId, wsReply); wsReply = ""; }
    wsClientId = 0;
  }
  static uint32_t hb = 0;
  if (millis() - hb >= 2000) {
    hb = millis();
    Serial.printf("hb %lu ms mode=%d ap=%s clients=%d sta=%d ip=%s heap=%u psram=%u flash=%u reset=%d\n",
                  (unsigned long)millis(), (int)WiFi.getMode(), WiFi.softAPIP().toString().c_str(),
                  WiFi.softAPgetStationNum(), (int)WiFi.status(), WiFi.localIP().toString().c_str(),
                  (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getPsramSize(), (unsigned)ESP.getFlashChipSize(),
                  (int)esp_reset_reason());
  }
  static uint32_t tc = 0;
  if (millis() - tc > 2000) { tc = millis(); ws.cleanupClients(); }
  delay(1);
}

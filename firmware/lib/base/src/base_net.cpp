#include "base_net.h"
#include "base_config.h"
#include <ESP8266WiFi.h>
#include <WiFiUdp.h>
#include <DNSServer.h>

static NetMode g_mode = NetMode::AP;
static DNSServer g_dns;
static bool g_dnsActive = false;

// Stock retries for 5 minutes when the connection drops; we keep it simpler and
// just fall back to AP, which is also the rescue path. ponytail: no background
// reconnect loop, add one if devices end up unreachable after a router reboot.
NetMode netBegin(uint32_t staTimeoutMs) {
    WiFi.persistent(false);            // config lives in LittleFS, not SDK flash slots
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin();                      // previously saved credentials
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < staTimeoutMs) delay(250);

    if (WiFi.status() == WL_CONNECTED) { g_mode = NetMode::STA; return g_mode; }

    WiFi.mode(WIFI_AP_STA);
    WiFi.softAP(AP_SSID);              // open on purpose: setup network, see README
    IPAddress ap = WiFi.softAPIP();
    g_dns.start(53, "*", ap);   // resolve every name to us: captive portal
    g_dnsActive = true;
    g_mode = NetMode::AP;
    return g_mode;
}

NetMode netMode() { return g_mode; }

String netIP()  { return g_mode == NetMode::STA ? WiFi.localIP().toString() : WiFi.softAPIP().toString(); }
String netRssi(){ return String(WiFi.RSSI()); }

bool netConnect(const char *ssid, const char *pass) {
    if (!ssid || !*ssid) return false;
    WiFi.disconnect();                 // clears SDK-stored creds so begin() below is the only pair
    WiFi.persistent(true);
    if (pass && *pass) WiFi.begin(ssid, pass); else WiFi.begin(ssid);
    WiFi.persistent(false);
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 12000) delay(250);
    return WiFi.status() == WL_CONNECTED;
}

String netScanJson() {
    int n = WiFi.scanNetworks(false, false);    String s = "{\"aps\":[";
    for (int i = 0; i < n; i++) {
        if (i) s += ",";
        s += "{\"ss\":\""; s += WiFi.SSID(i);
        s += "\",\"r\":";  s += WiFi.RSSI(i);
        s += ",\"e\":";    s += (WiFi.encryptionType(i) == ENC_TYPE_NONE ? 0 : 1);
        s += "}";
    }
    WiFi.scanDelete();
    return s + "]}";
}

void netTick() { if (g_dnsActive) g_dns.processNextRequest(); }

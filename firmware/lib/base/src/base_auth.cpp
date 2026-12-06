#include "base_http.h"
#include "base_config.h"
#include "base_net.h"
#include "base_store.h"
#include <Updater.h>
#include <MD5Builder.h>
#include <base64.h>

static ESP8266WebServer *g_srv = nullptr;
static uint32_t g_failUntil = 0;            // auth throttle lock, ms
static uint8_t  g_fails = 0;
static String   g_nonce;                    // boot-unique, see note below

// ponytail: one nonce per uptime, no replay table (no RAM for it). An attacker who
// captures one request can replay it until reboot. If that matters, keep a small
// LRU of used nc/cnonce pairs.
static String md5s(const String &s);

void authInit() {
    g_nonce = md5s(String(ESP.getChipId()) + ":" + ESP.getSketchMD5()).substring(0, 16);
}

static String md5s(const String &s) {
    MD5Builder m;
    m.begin();
    m.add(s);
    m.calculate();
    return m.toString();
}

// base64.h has encode() only; decode by hand for the Basic fallback (~20 lines).
static String b64decode(const String &in) {
    auto val = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    String out;
    uint32_t acc = 0;
    int bits = 0;
    for (char c : in) {
        int v = val(c);
        if (v < 0) continue;                      // skips '=' padding and whitespace
        acc = (acc << 6) | v;
        bits += 6;
        if (bits >= 8) { bits -= 8; out += char((acc >> bits) & 0xFF); }
    }
    return out;
}

static String authHeader() {
    return "Digest realm=\"" + String(AUTH_REALM) + "\", qop=\"auth\", nonce=\"" + g_nonce + "\", stale=false";
}

static bool firstBoot() {
    Cred c = credLoad();
    return c.user.isEmpty() || c.pass.isEmpty();
}

static String fieldOf(const String &h, const String &k) {
    int i = h.indexOf(k + "=");
    if (i < 0) return String();
    i += k.length() + 1;
    if (h[i] == '"') {
        i++;
        return h.substring(i, h.indexOf('"', i));
    }
    int e = h.indexOf(',', i);
    String v = h.substring(i, e < 0 ? h.length() : e);
    v.trim();
    return v;
}

// Digest first (browser-native login dialog), Basic as fallback for curl -u.
static bool checkCreds() {
    Cred c = credLoad();
    String h = g_srv->header("Authorization");

    if (h.startsWith("Basic ")) {
        String dec = b64decode(h.substring(6));
        int s = dec.indexOf(':');
        return s > 0 && dec.substring(0, s) == c.user && dec.substring(s + 1) == c.pass;
    }

    if (!h.startsWith("Digest")) return false;
    String uri = fieldOf(h, "uri"), nc = fieldOf(h, "nc"), cn = fieldOf(h, "cnonce"),
           qop = fieldOf(h, "qop"), rsp = fieldOf(h, "response");
    if (rsp.isEmpty() || fieldOf(h, "nonce") != g_nonce) return false;
    if (uri.isEmpty()) uri = g_srv->uri();

    String ha1 = md5s(c.user + ":" + AUTH_REALM + ":" + c.pass);
    String ha2 = md5s(g_srv->method()==HTTP_POST ? String("POST") : g_srv->method()==HTTP_GET ? String("GET") : String("OTHER") + ":" + uri);
    String want = qop.isEmpty() ? md5s(ha1 + ":" + g_nonce + ":" + ha2)
                                : md5s(ha1 + ":" + g_nonce + ":" + nc + ":" + cn + ":" + qop + ":" + ha2);
    return want == rsp;
}

static bool hostOk() {
    String hh = g_srv->hostHeader();
    if (hh.isEmpty()) return true;
    int c = hh.indexOf(':');
    if (c > 0) hh = hh.substring(0, c);
    return hh == "localhost" || hh == netIP() || hh.endsWith(".local");
}

// Gate for every non-static route. Counts only wrong credentials as failures, so the
// lock cannot be used as an oracle and a hostile Host header does not burn the budget.
bool authorize() {
    if (firstBoot()) return true;                       // setup window, before creds exist
    if (!hostOk()) { g_srv->send(403, "text/plain", "bad host"); return false; }

    uint32_t now = millis();
    if (g_failUntil && now < g_failUntil) {
        g_srv->sendHeader("Retry-After", String((g_failUntil - now) / 1000 + 1));
        g_srv->send(429, "text/plain", "too many failures");
        return false;
    }
    if (checkCreds()) { g_fails = 0; g_failUntil = 0; return true; }

    if (++g_fails >= 5) { g_failUntil = now + 30000; g_fails = 0; }
    g_srv->sendHeader("WWW-Authenticate", authHeader());
    g_srv->send(401, "text/plain", "unauthorized");
    return false;
}

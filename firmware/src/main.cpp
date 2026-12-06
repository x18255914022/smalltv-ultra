#include <Arduino.h>
#include <ESP8266WebServer.h>
#include "base_config.h"
#include "base_gfx.h"
#include "base_net.h"
#include "base_store.h"
#include "base_http.h"

static ESP8266WebServer server(80);

// Boot-loop guard: if the previous boot never reached markHealthy(), stay in a
// minimal mode that serves /update only. Without this, a bad build means opening
// the case and going UART-first. Ported idea from glancebox safe_mode.cpp.
static bool bootGuard() {
    if (!fsExists("/etc/healthy")) return false;      // last attempt never reported health
    return true;
}

void setup() {
    Serial.begin(115200);
    fsBegin();

    if (!bootGuard()) {
        gfxBegin();
        gfxClear(C_BLACK);
        gfxText("SAFE MODE", 40, 100, C_YELLOW, C_BLACK);
        gfxText("OTA only", 48, 130, C_WHITE, C_BLACK);
        netBegin(3000);
        httpBegin(server);                            // /update still mounted
        return;
    }

    gfxBegin();
    gfxBacklight(60);
    gfxClear(C_BLACK);
    gfxText(FW_MODEL, 52, 96, C_CYAN, C_BLACK);
    gfxText(FW_VERSION, 60, 124, C_WHITE, C_BLACK);

    NetMode m = netBegin(15000);
    gfxText(m == NetMode::STA ? WiFi.SSID().c_str() : AP_SSID, 20, 160, C_GREEN, C_BLACK);
    gfxText(netIP().c_str(), 40, 184, C_WHITE, C_BLACK);

    httpBegin(server);
    fsWrite("/etc/healthy", (const uint8_t *)"1", 1);
}

void loop() {
    httpTick();
    static uint32_t t = 0;
    if (millis() - t > 1000) {                        // clock is the one offline feature worth keeping
        t = millis();
        char buf[16];
        time_t now = time(nullptr);
        struct tm *lt = localtime(&now);
        if (lt) {
            strftime(buf, sizeof buf, "%H:%M:%S", lt);
            gfxText(buf, 70, 60, C_WHITE, C_BLACK);
        }
    }
}

#include "base_gfx.h"
#include "base_config.h"
#include <TFT_eSPI.h>

static TFT_eSPI tft;

void gfxBegin() {
    pinMode(PIN_BACKLIGHT, OUTPUT);
    digitalWrite(PIN_BACKLIGHT, HIGH);   // active-LOW backlight: HIGH = lamp off
    tft.init();
    tft.setRotation(0);
    tft.fillScreen(C_BLACK);
}

void gfxClear(uint16_t c) { tft.fillScreen(c); }

void gfxText(const char *s, int x, int y, uint16_t fg, uint16_t bg) {
    tft.setTextColor(fg, bg);
    tft.setCursor(x, y);
    tft.print(s);
}

// px is little-endian RGB565 as TFT_eSPI expects. Band height must stay small:
// the caller holds the band in heap, and heap is ~40KB at runtime.
void gfxPushWindow(int x, int y, int w, int h, const uint8_t *px, size_t len) {
    tft.pushImage((int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h,
                  reinterpret_cast<const uint16_t *>(px));
    (void)len;
}

void gfxBacklight(uint8_t pct) {
    if (pct > 100) pct = 100;
    analogWrite(PIN_BACKLIGHT, map(100 - pct, 0, 100, 0, 1023));  // inverted
}

uint32_t gfxFreeHeap() { return ESP.getFreeHeap(); }

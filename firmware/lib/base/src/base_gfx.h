#pragma once
#include <Arduino.h>

// Frame push. 240x240x2 = 115KB > 80KB ESP8266 heap, so the caller draws in
// bands and we blit band-by-band; there is deliberately no full-frame buffer.
// RGB565, so callers do not need TFT_eSPI in scope.
static constexpr uint16_t C_BLACK = 0x0000, C_WHITE = 0xFFFF, C_RED = 0xF800,
                          C_GREEN = 0x07E0, C_BLUE = 0x001F, C_CYAN = 0x07FF,
                          C_YELLOW = 0xFFE0;

void gfxBegin();
void gfxClear(uint16_t rgb565);
void gfxText(const char *s, int x, int y, uint16_t fg, uint16_t bg);
void gfxPushWindow(int x, int y, int w, int h, const uint8_t *bgr565le, size_t len);
void gfxBacklight(uint8_t pct);   // 0..100, PWM on PIN_BACKLIGHT (inverted)
uint32_t gfxFreeHeap();

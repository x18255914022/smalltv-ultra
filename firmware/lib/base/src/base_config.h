#pragma once
#include <Arduino.h>

// ---- Hardware (ESP8266EX + 1.5" ST7789V 240x240, no touchscreen) ----
static constexpr int      SCREEN_W = 240;
static constexpr int      SCREEN_H = 240;
static constexpr int      PIN_BACKLIGHT = 5;    // active-LOW
static constexpr uint32_t SPI_HZ = 40000000;

// ---- Identity: must match what clients expect, see docs/research/* ----
// Set by the release workflow from the git tag; keep this default for local builds.
#ifndef FW_VERSION
#define FW_VERSION "Base-dev"
#endif
static constexpr const char *FW_MODEL   = "SmallTV-Ultra";
static constexpr const char *AP_SSID    = "GIFTV";        // same as stock: setup + rescue path
static constexpr const char *FS_ROOT    = "/www";          // static UI lives in LittleFS

// ---- OTA ----
// Stock accepts images up to ~1MB (glancebox size-limit.txt = 1011696).
static constexpr uint32_t OTA_MAX_BYTES = 1024u * 1024u;

// ---- Auth ----
// Stock V9.0.46/V9.0.50 have NO web auth at all: POST /update is accepted from any
// LAN host (verified against a live device). The base adds it deliberately.
static constexpr const char *AUTH_USER       = "admin";
static constexpr const char *AUTH_DEFAULT_PW = "giftv";
static constexpr const char *AUTH_REALM      = "SmallTV-Ultra";
static constexpr const char *CRED_FILE       = "/etc/auth.json";
static constexpr const char *CFG_DIR         = "/etc";

// ---- Files -------------------------------------------------------------
// Stock accepts an arbitrary ?dir= on /doUpload, which is how a client could reach
// any path in LittleFS. The base pins uploads to one directory.
static constexpr const char *IMAGE_DIR = "/image";

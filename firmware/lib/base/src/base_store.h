#pragma once
#include <Arduino.h>

bool     fsBegin();                                   // mount, format-on-fail
bool     fsWrite(const char *path, const uint8_t *, size_t);
String   fsRead(const char *path);
bool     fsExists(const char *path);
bool     fsRemove(const char *path);                  // file or recursive dir
uint32_t fsTotal();
uint32_t fsFree();

// Credentials live in LittleFS. Empty user means auth is disabled (first boot only).
struct Cred { String user, pass; };
Cred   credLoad();
bool   credSave(const char *user, const char *pass);

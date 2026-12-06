#pragma once
#include <Arduino.h>

enum class NetMode { STA, AP };

// Try saved STA credentials; on failure fall back to the open setup AP so the
// device is always reachable. Returns the mode we ended in.
NetMode netBegin(uint32_t staTimeoutMs = 15000);
NetMode netMode();
bool    netConnect(const char *ssid, const char *pass);   // save + reboot path
String  netScanJson();                                    // {"aps":[...]}
String  netIP();
String  netRssi();
void    netTick();   // services the captive-portal DNS server in AP mode

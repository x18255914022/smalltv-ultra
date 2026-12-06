#pragma once
#include <Arduino.h>
#include <ESP8266WebServer.h>

// Mount the base routes on a server and start serving.
//   GET  /v.json /app.json /space.json /wifi.json /config.json
//   GET  /filelist?dir=   POST /doUpload?dir=   GET /delete?file=
//   GET  /set?...         GET /update   POST /update   (OTA)
//   GET  /www/*           static UI from LittleFS
// Routes are stock-compatible where it is free; auth is NOT stock, see README.
// Implemented in base_auth.cpp; gates every non-static route.
bool authorize();
void authInit();

void httpBegin(ESP8266WebServer &srv);
void httpTick();                        // call from loop()

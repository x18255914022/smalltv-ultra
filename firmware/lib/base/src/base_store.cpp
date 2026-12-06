#include "base_store.h"
#include "base_config.h"
#include <LittleFS.h>
#include <ArduinoJson.h>

bool fsBegin() {
    if (!LittleFS.begin()) {
        LittleFS.format();
        if (!LittleFS.begin()) return false;       // hardware problem, caller decides
    }
    LittleFS.mkdir(CFG_DIR);
    LittleFS.mkdir(FS_ROOT);
    return true;
}

bool fsWrite(const char *path, const uint8_t *d, size_t n) {
    File f = LittleFS.open(path, "w");
    if (!f) return false;
    size_t w = f.write(d, n);
    f.close();
    return w == n;
}

String fsRead(const char *path) {
    File f = LittleFS.open(path, "r");
    if (!f) return String();
    String s = f.readString();
    f.close();
    return s;
}

bool fsExists(const char *path) { return LittleFS.exists(path); }

// LittleFS has no removeTree; one-level recursion covers /www and its files,
// which is all the base stores. Deeper trees are rejected rather than leaked.
bool fsRemove(const char *path) {
    if (!LittleFS.exists(path)) return false;
    File d = LittleFS.open(path, "r");
    if (d && d.isDirectory()) {
        File c = d.openNextFile();
        while (c) {
            String name = c.name();
            c.close();
            if (!fsRemove(("/" + name).c_str())) return false;   // child paths come back absolute
            d = LittleFS.open(path, "r");
            c = d.openNextFile();
        }
        d.close();
    } else if (d) d.close();
    return LittleFS.remove(path);
}

uint32_t fsTotal() { FSInfo i; return LittleFS.info(i) ? i.totalBytes : 0; }
uint32_t fsFree()  { FSInfo i; return LittleFS.info(i) ? i.totalBytes - i.usedBytes : 0; }

Cred credLoad() {
    JsonDocument doc;
    String raw = fsRead(CRED_FILE);
    if (raw.isEmpty() || deserializeJson(doc, raw)) return {};
    return {doc["u"].as<String>(), doc["p"].as<String>()};
}

bool credSave(const char *user, const char *pass) {
    JsonDocument doc;
    doc["u"] = user;
    doc["p"] = pass;
    String out;
    serializeJson(doc, out);
    return fsWrite(CRED_FILE, (const uint8_t *)out.c_str(), out.length());
}

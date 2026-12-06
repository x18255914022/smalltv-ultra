#include "base_http.h"
#include "base_config.h"
#include "base_net.h"
#include "base_store.h"
#include <LittleFS.h>
#include <Updater.h>

static ESP8266WebServer *g = nullptr;
static File              g_up;          // open handle during a file upload
static String            g_otaErr;      // set once OTA fails, then we only drain bytes

static void json(const String &s) { g->send(200, "application/json", s); }
// Rejects traversal and non-absolute paths; indexOf returns -1 when absent.
static bool safePath(const String &p) { return p.startsWith("/") && p.indexOf("..") < 0; }

// ---- OTA ----------------------------------------------------------------
// Stock V9.0.46/V9.0.50 accept POST /update from any LAN host with no credentials
// (verified against a live device). The base requires auth here: a stranger on the
// wifi must not be able to reflash it.
static void otaUpload() {
    HTTPUpload &up = g->upload();
    if (up.status == UPLOAD_FILE_START) {
        g_otaErr = "";
        if (!authorize()) { g_otaErr = "unauthorized"; return; }
        uint32_t space = (ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000;
        if (space > OTA_MAX_BYTES) space = OTA_MAX_BYTES;   // never trust a bigger slot
        if (!Update.begin(space, U_FLASH)) g_otaErr = Update.getErrorString();
    } else if (up.status == UPLOAD_FILE_WRITE) {
        if (!g_otaErr.isEmpty()) return;
        if (Update.write(up.buf, up.currentSize) != up.currentSize) g_otaErr = Update.getErrorString();
    } else if (up.status == UPLOAD_FILE_END) {
        if (g_otaErr.isEmpty() && Update.end(true) && !Update.hasError()) {
            g->send(200, "text/html",
                    "<META http-equiv=\"refresh\" content=\"15;URL=/\">Update Success! Rebooting...");
            delay(200);
            ESP.restart();
            return;
        }
        if (Update.isRunning()) Update.end(false);          // release state after a mismatch
        g->send(400, "text/plain", "Update error: " + g_otaErr + "\n");
    } else if (up.status == UPLOAD_FILE_ABORTED) {
        if (Update.isRunning()) Update.end(false);
    }
}

static void otaForm() {
    if (!authorize()) return;
    g->send(200, "text/html",
        "<!DOCTYPE html><html><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'/></head><body>"
        "<form method='POST' action='' enctype='multipart/form-data'>"
        "CHECK PRODUCT MODEL BEFORE UPDATE!!!<p>"
        "Current: " + String(FW_MODEL) + " " + String(FW_VERSION) + "<p>"
        "Firmware:<br><input type='file' accept='.bin,.bin.gz' name='firmware'>"
        "<input type='submit' value='Update'></form></body></html>");
}

// ---- files --------------------------------------------------------------
// Uploads land in IMAGE_DIR only, under a sanitised name: stock takes an arbitrary
// ?dir=, which is how a client could reach CRED_FILE.
static void fileUpload() {
    HTTPUpload &up = g->upload();
    if (up.status == UPLOAD_FILE_START) {
        if (!authorize()) { g_up = File(); return; }
        String name = up.filename;
        name.replace('/', '_');
        name.replace('\\', '_');
        if (name.isEmpty() || name[0] == '.' || name.indexOf("..") >= 0) { g_up = File(); return; }
        LittleFS.mkdir(IMAGE_DIR);
        g_up = LittleFS.open(String(IMAGE_DIR) + "/" + name, "w");
    } else if (up.status == UPLOAD_FILE_WRITE) {
        if (g_up) g_up.write(up.buf, up.currentSize);
    } else if (up.status == UPLOAD_FILE_END) {
        if (!g_up) { g->send(400, "text/plain", "upload refused"); return; }
        g_up.close(); g_up = File();
        json("{\"ok\":true,\"size\":" + String(up.totalSize) + "}");
    } else if (up.status == UPLOAD_FILE_ABORTED && g_up) {
        g_up.close(); g_up = File();
    }
}

static void hList() {
    if (!authorize()) return;
    String dir = g->arg("dir");
    if (dir.isEmpty()) dir = "/";
    if (!safePath(dir)) { g->send(400, "text/plain", "bad dir"); return; }
    String out;
    File d = LittleFS.open(dir, "r");
    if (d && d.isDirectory()) {
        for (File c = d.openNextFile(); c; c = d.openNextFile()) {
            if (!out.isEmpty()) out += ",";
            out += "{\"n\":\"" + String(c.name()) + "\",\"s\":" + String(c.size()) + "}";
            c.close();
        }
        d.close();
    }
    g->send(200, "application/json", "[" + out + "]");
}

static void hDelete() {
    if (!authorize()) return;
    String p = g->arg("file");
    if (p.isEmpty()) p = g->arg("name");
    if (!safePath(p) || p == "/" || p.startsWith(CFG_DIR) || p == String(CRED_FILE)) {
        g->send(400, "text/plain", "refused");       // never remove our own credentials
        return;
    }
    json(fsRemove(p.c_str()) ? "{\"ok\":true}" : "{\"ok\":false}");
}

// ---- settings -----------------------------------------------------------
static void hSet() {
    if (!authorize()) return;
    String u = g->arg("user"), pw = g->arg("pass");
    if (!u.isEmpty() && !pw.isEmpty()) {
        if (pw.length() < 6) { json("{\"ok\":false,\"err\":\"password too short\"}"); return; }
        credSave(u.c_str(), pw.c_str());
    }
    json("{\"ok\":true}");
    if (g->hasArg("reboot")) { delay(100); ESP.restart(); }
}

static void hWifiSave() {
    if (!authorize()) return;
    bool ok = netConnect(g->arg("s").c_str(), g->arg("p").c_str());
    json(ok ? "{\"ok\":true}" : "{\"ok\":false,\"err\":\"connect failed\"}");
}

// ---- static UI ----------------------------------------------------------
// Assets live in LittleFS under FS_ROOT so a broken page can be fixed by
// re-uploading it instead of reflashing.
static void serveStatic() {
    String path = g->uri();
    if (path == "/") path = "/index.html";
    if (!safePath(path)) { g->send(400, "text/plain", "bad path"); return; }
    File f = LittleFS.open(String(FS_ROOT) + path, "r");
    if (!f) { g->send(404, "text/plain", "no asset " + path); return; }
    const char *ct = path.endsWith(".css") ? "text/css" : path.endsWith(".js") ? "application/javascript"
                   : path.endsWith(".json") ? "application/json" : "text/html";
    if (path.endsWith(".gz")) g->sendHeader("Content-Encoding", "gzip");
    g->sendHeader("Cache-Control", "max-age=3600");
    g->streamFile(f, ct);
    f.close();
}

// ---- wiring -------------------------------------------------------------
void httpBegin(ESP8266WebServer &srv) {
    g = &srv;
    authInit();

    srv.on("/v.json", HTTP_GET, [](){
        json("{\"m\":\"" + String(FW_MODEL) + "\",\"v\":\"" + String(FW_VERSION) + "\"}");
    });
    srv.on("/app.json",   HTTP_GET, [](){ if (authorize()) json("{\"theme\":1}"); });
    srv.on("/space.json", HTTP_GET, [](){ if (authorize()) json("{\"total\":" + String(fsTotal()) + ",\"free\":" + String(fsFree()) + "}"); });
    srv.on("/wifi.json",  HTTP_GET, [](){ if (authorize()) json(netMode() == NetMode::STA ? "{\"ip\":\"" + netIP() + "\",\"r\":" + netRssi() + "}" : netScanJson()); });
    srv.on("/config.json",HTTP_GET, [](){ if (authorize()) json("{\"a\":\"" + netIP() + "\",\"p\":\"****\"}"); });
    srv.on("/set",        HTTP_GET, hSet);
    srv.on("/wifisave",   HTTP_GET, hWifiSave);
    srv.on("/filelist",   HTTP_GET, hList);
    srv.on("/delete",     HTTP_GET, hDelete);
    srv.on("/update",     HTTP_GET, otaForm);
    srv.on("/update",     HTTP_POST, [](){}, otaUpload);      // response comes from otaUpload at END
    srv.on("/doUpload",   HTTP_POST, [](){}, fileUpload);
    srv.on("/hotspot-detect.html", HTTP_GET, [](){
        g->sendHeader("Location", "http://" + netIP() + "/", true);
        g->send(302, "text/plain", "");
    });
    srv.onNotFound([](){
        if (netMode() == NetMode::AP) {                       // captive portal redirects everything
            g->sendHeader("Location", "http://" + netIP() + "/", true);
            g->send(302, "text/plain", "");
            return;
        }
        serveStatic();
    });

    srv.begin();
}

void httpTick() { netTick(); if (g) g->handleClient(); }

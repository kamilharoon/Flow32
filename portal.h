#pragma once
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include "config.h"
#include "storage.h"
#include "webpage.h"

namespace portal {
  WebServer server(80);
  DNSServer dns;
  bool active = false, routesSet = false;
  uint32_t lastHit = 0;

  void page() {
    lastHit = millis();
    server.send_P(200, "text/html", PAGE_HTML);
  }

  // Streams the log in small chunks so RAM use stays flat.
  void streamLog(bool csv) {
    lastHit = millis();
    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    if (csv) server.sendHeader("Content-Disposition", "attachment; filename=flow32.csv");
    server.send(200, csv ? "text/csv" : "application/json", "");
    String out = csv ? "unix_time,focus_seconds,planned_min,preset,pauses,completed\n" : "{\"sessions\":[";
    File f;
    if (store::fsOk) f = LittleFS.open(store::LOG_PATH, "r");
    Record r;
    bool first = true;
    char line[80];
    while (f && f.read((uint8_t*)&r, sizeof r) == sizeof r) {
      uint8_t p = r.preset < 3 ? r.preset : 1;
      if (csv) {
        snprintf(line, sizeof line, "%lu,%lu,%u,%s,%u,%u\n", r.synced ? (unsigned long)r.stamp : 0UL,
                 (unsigned long)r.focusSec, r.plannedMin, PRESET_NAMES[p], r.pauses, r.completed);
      } else {
        snprintf(line, sizeof line, "%s[%lu,%lu,%u,%u,%u,%u]", first ? "" : ",", (unsigned long)r.stamp,
                 (unsigned long)r.focusSec, p, r.pauses, r.completed, r.synced);
      }
      first = false;
      out += line;
      if (out.length() > 1024) { server.sendContent(out); out = ""; }
    }
    if (f) f.close();
    if (!csv) out += "]}";
    if (out.length()) server.sendContent(out);
    server.sendContent("");
  }

  void setRoutes() {
    server.on("/", HTTP_GET, page);
    server.on("/api/data", HTTP_GET, [] { streamLog(false); });
    server.on("/export.csv", HTTP_GET, [] { streamLog(true); });
    server.on("/api/time", HTTP_POST, [] {
      lastHit = millis();
      store::syncClock(strtoul(server.arg("epoch").c_str(), nullptr, 10));
      server.send(204);
    });
    server.onNotFound([] {   // captive portal redirect
      server.sendHeader("Location", "http://192.168.4.1/");
      server.send(302, "text/plain", "");
    });
    routesSet = true;
  }

  bool start() {
    WiFi.mode(WIFI_AP);
    if (!WiFi.softAP(WIFI_NAME)) { WiFi.mode(WIFI_OFF); return false; }
    dns.start(53, "*", WiFi.softAPIP());
    if (!routesSet) setRoutes();
    server.begin();
    active = true;
    lastHit = millis();
    return true;
  }

  void stop() {
    if (!active) return;
    server.stop();
    dns.stop();
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_OFF);
    active = false;
  }

  void update() {
    if (!active) return;
    dns.processNextRequest();
    server.handleClient();
  }

  int clients() { return active ? WiFi.softAPgetStationNum() : 0; }
  bool timedOut() { return active && millis() - lastHit > PORTAL_IDLE_MS; }
}

#pragma once
// Networking: Wi-Fi (stored creds, AP fallback, Improv BLE), MQTT for Home Assistant, OTA.
#include <Arduino.h>
#include <WebServer.h>
#include <vector>

// Race snapshot the network layer publishes (filled by main.cpp under its lock).
struct RaceSnapshot {
  const char* state;  // "armed" | "running" | "finished"
  std::vector<uint32_t> laps;
  uint32_t elapsedMs;
  uint32_t crossings;  // changes on every crossing, reset or racers change
  String racer;        // who is driving now ("" = nobody)
  String leader;       // fastest lap overall ("" = no runs)
};
RaceSnapshot getRaceSnapshot();
void resetRace();
void stopCamera();  // before a software restart

void netBegin(WebServer& server);  // call after camera init, before server.begin()
void netLoop();                    // call from loop()
String netStatusJson();

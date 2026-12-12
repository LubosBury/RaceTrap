#pragma once
#include <Arduino.h>

void improvBegin(const char* name);
// Returns true once when HA/app sent new credentials.
bool improvTakePending(String& ssid, String& pass);
// Report connection result (url = device UI on success).
void improvFinish(bool ok, const String& url);

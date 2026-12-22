// Buttons, battery, room sensor and clock chip.
#pragma once
#include <cstdint>
void boardInit();
bool keyDown();       // the middle button, GPIO18
bool bootDown();      // the right button, GPIO0
bool readRoom(float& celsius, float& humidity);
int64_t rtcRead();    // unix seconds, 0 if the clock chip has lost its time
void rtcWrite(int64_t t);
int batteryPercent(); // -1 without a battery
int batteryMillivolts();

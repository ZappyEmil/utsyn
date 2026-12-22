// Local time from POSIX TZ strings, and the sun and moon. No libc time zone needed.
#pragma once
#include <cstdint>
#include <string>

namespace utsyn {

struct Civil { int year, month, day, hour, minute, second, weekday, yday; };  // weekday 0 = Sunday

int64_t daysFromCivil(int y, int m, int d);
int offsetAt(const std::string& posixTz, int64_t t);        // seconds east of UTC
Civil local(const std::string& posixTz, int64_t t);
int64_t localMidnight(const std::string& posixTz, int64_t t);
const char* posixTz(const std::string& iana);               // nullptr if unknown

struct SkyPos { double alt, az; };                          // degrees
SkyPos sun(int64_t t, double lat, double lon);
SkyPos moon(int64_t t, double lat, double lon);
double moonPhase(int64_t t);                                // 0 new, 0.5 full, 1 new

// Next upward (rise) or downward crossing of the horizon in [from, from + span]; 0 if none.
int64_t nextSun(int64_t from, double lat, double lon, bool rise, int64_t span = 86400);
int dayLength(int64_t midnight, double lat, double lon);    // seconds of daylight that day

}  // namespace utsyn

// JSON from the public sources, into the model. Each returns false and leaves `out` alone on bad input.
#pragma once
#include "utsyn/model.h"

namespace utsyn {

bool parsePlace(const std::string& json, Config& cfg);                       // Open-Meteo geocoding
bool parseWeather(const std::string& json, int64_t now, Weather& out);       // Open-Meteo forecast
bool parsePrices(const std::string& json, const std::string& area, Prices& out, bool append);
bool parseTrips(const std::string& json, int64_t now, bool homeward, Trips& out);   // Entur
bool parseStop(const std::string& json, std::string& id, std::string& name);
bool parseAurora(const std::string& json, int64_t now, Aurora& out);         // NOAA SWPC
bool parseWarnings(const std::string& json, int64_t now, Warnings& out);     // MET Norway
bool parseNote(const std::string& json, int64_t now, Note& out);             // POST /api/note

std::string placeUrl(const Config& c);
std::string weatherUrl(const Config& c);
std::string pricesUrl(const Config& c, int64_t day);                         // empty if no area
std::string tripsQuery(const Config& c, bool homeward);
std::string warningsUrl(const Config& c);                                    // empty outside Norway
std::string urlEncode(const std::string& s);
std::vector<std::pair<std::string, std::string>> watchList(const std::string& text);

std::string saveConfig(const Config& c);
bool loadConfig(const std::string& json, Config& c);

int64_t isoTime(const char* s);     // "2026-12-22T15:10:00+01:00"; 0 on error

}  // namespace utsyn

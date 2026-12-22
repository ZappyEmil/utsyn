// State shared between the drawing loop, the network loop and the web server.
#pragma once
#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#include "utsyn/canvas.h"
#include "utsyn/model.h"

enum class Page { Scene, Numbers, Settings };
enum class Link { None, Setup, Connecting, Online, Failed };   // None: nothing saved yet

struct App {
  std::mutex lock;                       // guards everything down to the atomics
  utsyn::World world;
  utsyn::Config cfg;
  std::string apName, apPass, ip, token, pin, joinError;
  int64_t settingsUntil = 0;             // uptime in ms; the settings page only answers before this
  int pinMisses = 0;
  utsyn::Canvas shown;                   // what is on the panel, for screenshots

  std::atomic<Page> page{Page::Scene};
  std::atomic<Link> link{Link::None};
  std::atomic<bool> dirty{true};         // redraw as soon as possible
  std::atomic<bool> refetch{false};      // settings changed, get everything again
  std::atomic<int> press{0};             // simulated buttons from the console: 1 KEY, 2 BOOT, 3 long KEY
  std::atomic<int> demo{-1};             // scene number from the console, -1 for real data
  std::atomic<int> drawMs{0};
};
extern App app;

int64_t nowSec();                        // unix time, 0 until it is known
int64_t upMs();
void storeConfig();                      // call with the lock held
void openSettings();
bool settingsOpen();
const char* version();

void netStart();
bool netJoin(const std::string& ssid, const std::string& pass);   // from the setup page
void netForget();                        // drops the Wi-Fi and restarts in setup
std::vector<std::string> netScan();

void usbNetStart();                      // only with CONFIG_UTSYN_USB_NET, see usbnet.cpp
void usbNetInput(const char* base64);

void webStart();
void consoleStart();

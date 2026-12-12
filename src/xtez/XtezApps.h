#pragma once
// XT-EZ section and app activities.

#include <array>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "activities/Activity.h"

// ---- Inbox ------------------------------------------------------------------
// Shows notifications stored in /.xtez/inbox.txt and the notification mode.
// The ANCS link (XT-EZ 0.3) appends to the same file.
class XtezInboxActivity final : public Activity {
  std::vector<std::string> items;
  int selected = 0;  // 0 = mode row, 1.. = items, last = clear
  int mode = 1;

 public:
  static const char* modeName(int mode);
  static int loadMode();
  static int unreadCount();
  XtezInboxActivity(GfxRenderer& r, MappedInputManager& m) : Activity("XtezInbox", r, m) {}
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
};

// ---- Today ------------------------------------------------------------------
// Date, priorities (checkable) and agenda from /.xtez/priorities.txt and
// /.xtez/agenda.txt.
class XtezTodayActivity final : public Activity {
  std::vector<std::string> priorities;  // "[x] text" or "[ ] text"
  std::vector<std::string> agenda;
  int selected = 0;
  void save() const;

 public:
  static std::string summary();
  XtezTodayActivity(GfxRenderer& r, MappedInputManager& m) : Activity("XtezToday", r, m) {}
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
};

// ---- Daily word game ----------------------------------------------------------
class XtezWordActivity final : public Activity {
  static constexpr int kRows = 6;
  static constexpr int kLen = 5;
  char answer[kLen + 1] = {};
  int puzzleNumber = 0;
  std::array<std::string, kRows> guesses;
  std::string current;
  int row = 0;
  bool finished = false;
  bool won = false;
  int keyIndex = 0;  // position on the on-screen keyboard
  std::string message;
  // per letter: 0 unknown, 1 absent, 2 present, 3 correct
  std::array<uint8_t, 26> letterState{};

  void score(const std::string& guess, uint8_t out[kLen]) const;
  void submit();
  void pressKey(int key);
  void load();
  void save() const;
  void recordResult();

 public:
  static std::string summary();
  XtezWordActivity(GfxRenderer& r, MappedInputManager& m) : Activity("XtezWord", r, m) {}
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
};

// ---- Sudoku -----------------------------------------------------------------
class XtezSudokuActivity final : public Activity {
  std::array<uint8_t, 81> cells{};
  std::array<uint8_t, 81> solution{};
  std::array<bool, 81> given{};
  int cursor = 0;
  int difficulty = 1;  // 0 easy, 1 medium, 2 hard
  bool solved = false;
  void newGame();
  void load();
  void save() const;
  bool conflicts(int idx) const;

 public:
  XtezSudokuActivity(GfxRenderer& r, MappedInputManager& m) : Activity("XtezSudoku", r, m) {}
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
};

// ---- Minesweeper ------------------------------------------------------------
class XtezMinesActivity final : public Activity {
  static constexpr int kCols = 10;
  static constexpr int kRowsN = 14;
  static constexpr int kMines = 22;
  std::array<uint8_t, kCols * kRowsN> board{};  // bit0 mine, bit1 open, bit2 flag; high nibble count
  int cursor = 0;
  bool started = false;
  bool lost = false;
  bool won = false;
  void reset();
  void placeMines(int safe);
  void open(int idx);
  void checkWin();

 public:
  XtezMinesActivity(GfxRenderer& r, MappedInputManager& m) : Activity("XtezMines", r, m) {}
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
};

// ---- 2048 -------------------------------------------------------------------
class Xtez2048Activity final : public Activity {
  std::array<uint16_t, 16> tiles{};
  uint32_t scoreValue = 0;
  uint32_t best = 0;
  bool over = false;
  void reset();
  void spawn();
  bool move(int dir);  // 0 up 1 right 2 down 3 left
  bool canMove() const;
  void save() const;
  void load();

 public:
  Xtez2048Activity(GfxRenderer& r, MappedInputManager& m) : Activity("Xtez2048", r, m) {}
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
};

// ---- Calculator / Measurement calculator -------------------------------------
class XtezCalcActivity final : public Activity {
  bool measure;  // feet-inch-fraction mode
  std::string expr;
  std::string result;
  std::string detail;
  int keyIndex = 0;
  void pressKey(int key);
  void evaluate();

 public:
  XtezCalcActivity(GfxRenderer& r, MappedInputManager& m, bool measureMode)
      : Activity(measureMode ? "XtezMeasure" : "XtezCalc", r, m), measure(measureMode) {}
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
};

// ---- Unit converter ---------------------------------------------------------
class XtezConvertActivity final : public Activity {
  int category = 0;
  int fromUnit = 0;
  std::string value = "1";
  int keyIndex = 0;
  void pressKey(int key);

 public:
  XtezConvertActivity(GfxRenderer& r, MappedInputManager& m) : Activity("XtezConvert", r, m) {}
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
};

// ---- Focus / Timer / Stopwatch ----------------------------------------------
class XtezTimerActivity final : public Activity {
 public:
  enum class Mode : uint8_t { Focus, Countdown, Stopwatch };

 private:
  Mode mode;
  bool running = false;
  bool onBreak = false;
  uint32_t durationMs = 0;   // countdown / focus length
  uint32_t elapsedMs = 0;    // accumulated while paused
  uint32_t startedAt = 0;    // millis() at last start
  uint32_t lastDrawSecond = UINT32_MAX;
  std::vector<uint32_t> laps;
  int minutes = 25;
  bool done = false;
  uint32_t current() const;
  void complete();

 public:
  XtezTimerActivity(GfxRenderer& r, MappedInputManager& m, Mode mode);
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override { return running; }
};

// ---- Habits -----------------------------------------------------------------
class XtezHabitsActivity final : public Activity {
  struct Habit {
    std::string name;
    uint8_t history = 0;  // bit0 = today, bit1 = yesterday ... bit6
  };
  std::vector<Habit> habits;
  int selected = 0;
  int storedDay = -1;
  void load();
  void save() const;
  void shiftDays(int days);

 public:
  XtezHabitsActivity(GfxRenderer& r, MappedInputManager& m) : Activity("XtezHabits", r, m) {}
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
};

// ---- Time sync ----------------------------------------------------------------
// Sets the clock over Wi-Fi (SNTP). The X4 has no RTC chip, so this is what
// gives Today, Daily Word and Habits a real date. Joins Wi-Fi through
// CrossPoint's network picker when not connected, then restarts quietly to
// free the Wi-Fi memory, as CrossPoint's own clock sync does.
class XtezTimeSyncActivity final : public Activity {
  enum class State { Syncing, Success, Failed };
  State state = State::Syncing;
  bool ownsWifi = false;
  bool waitingForWifi = false;
  void runSync();

 public:
  XtezTimeSyncActivity(GfxRenderer& r, MappedInputManager& m) : Activity("XtezTimeSync", r, m) {}
  void onEnter() override;
  void onExit() override;
  void loop() override;
  bool skipLoopDelay() override { return true; }
  void render(RenderLock&&) override;
};

// ---- Sleep backgrounds (Settings > Sleep background) -------------------------
// Lists the images in /sleep and /.sleep with a full-screen preview, plus the
// built-in sleep styles. The pick is stored in /.xtez/sleep.txt and honoured
// by SleepActivity in Custom mode.
class XtezBackgroundsActivity final : public Activity {
  struct Row {
    enum Kind { Photo, Shuffle, Image, Cover, Dark, Light, Blank, Download } kind;
    int image;
    std::string title;
    std::string subtitle;
  };
  std::vector<std::string> images;
  std::vector<Row> rows;
  int selected = 0;
  int previewIndex = -1;  // >= 0 while an image is shown full screen
  void rebuild();
  void choose(const Row& row);

 public:
  XtezBackgroundsActivity(GfxRenderer& r, MappedInputManager& m) : Activity("XtezBackgrounds", r, m) {}
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
};

// Fetches XT-EZ's sleep backgrounds into /sleep over Wi-Fi.
class XtezBackgroundDownloadActivity final : public Activity {
  enum class State { Working, Done, Partial, Failed };
  State state = State::Working;
  int done = 0;
  int failed = 0;
  bool ownsWifi = false;
  bool waitingForWifi = false;
  void runDownloads();

 public:
  XtezBackgroundDownloadActivity(GfxRenderer& r, MappedInputManager& m) : Activity("XtezBgDownload", r, m) {}
  void onEnter() override;
  void onExit() override;
  void loop() override;
  bool skipLoopDelay() override { return true; }
  void render(RenderLock&&) override;
};

// ---- About / device ----------------------------------------------------------
class XtezAboutActivity final : public Activity {
 public:
  XtezAboutActivity(GfxRenderer& r, MappedInputManager& m) : Activity("XtezAbout", r, m) {}
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
};

// ---- iPhone alerts test (Tools > iPhone alerts (test)) ---------------------
// Validates Apple's ANCS on the X4 before the full XT-EZ Link is built:
// pairs with an iPhone over Bluetooth LE and shows new alerts, kept in RAM
// only. Leaving the screen restarts the X4 quietly to free Bluetooth memory.
class NimBLERemoteCharacteristic;
class XtezLinkActivity final : public Activity {
 public:
  struct Alert {
    std::string app, title, message;
  };
  enum class Phase { Starting, Waiting, Securing, Discovering, Ready, Failed };

  XtezLinkActivity(GfxRenderer& r, MappedInputManager& m) : Activity("XtezLink", r, m) {}
  void onEnter() override;
  void onExit() override;
  void loop() override;
  bool skipLoopDelay() override { return true; }
  bool preventAutoSleep() override { return true; }
  void render(RenderLock&&) override;

  // Called from the Bluetooth task.
  void onLinkConnect(uint16_t handle);
  void onLinkDisconnect(int reason);
  void onLinkSecured(bool isEncrypted, bool isBonded);
  void onNotificationSource(const uint8_t* data, size_t len);
  void onDataSource(const uint8_t* data, size_t len);

 private:
  static constexpr size_t kMaxAlerts = 6;
  bool startRadio();
  bool discoverAncs();
  void requestNext();

  std::mutex mu;  // guards everything the Bluetooth task touches
  Phase phase = Phase::Starting;
  uint32_t phaseSince = 0;
  uint16_t connHandle = 0xFFFF;
  bool started = false;
  bool encrypted = false;
  bool bonded = false;
  bool subscribed = false;
  bool securityAsked = false;
  bool needAdvertise = false;
  bool dirty = false;
  std::string error;
  NimBLERemoteCharacteristic* controlPoint = nullptr;
  std::vector<uint32_t> pendingUids;
  bool inFlight = false;
  uint32_t inFlightUid = 0;
  uint32_t inFlightSince = 0;
  std::vector<uint8_t> rx;
  std::vector<Alert> alerts;
  int received = 0, preExisting = 0, fetched = 0, timeouts = 0, lastReason = 0;
  size_t heapBefore = 0, heapAfterStart = 0, heapConnected = 0;
};

// ---- Photo from iPhone (Settings > Photo from iPhone) ----------------------
// The X4 opens its own password-protected Wi-Fi (WPA2, new password each
// time) and shows two codes: one the iPhone camera uses to join it, one that
// opens the photo page in Safari. The page crops, converts and dithers the
// photo to the panel's four grays in the browser, then sends a ready-made
// 480x800 image, which becomes the sleep screen. No app, no internet.
class WebServer;
class DNSServer;
class HalFile;
class XtezPhotoDropActivity final : public Activity {
 public:
  enum class State { Starting, Join, Open, Receiving, Received, Failed };
  XtezPhotoDropActivity(GfxRenderer& r, MappedInputManager& m) : Activity("XtezPhotoDrop", r, m) {}
  ~XtezPhotoDropActivity() override;
  void onEnter() override;
  void onExit() override;
  void loop() override;
  bool skipLoopDelay() override { return true; }
  bool preventAutoSleep() override { return true; }
  void render(RenderLock&&) override;

 private:
  void startNetwork();
  void handleUpload();
  void finishUpload();

  State state = State::Starting;
  std::string ssid, password, error, lastPath, tmpPath;
  WebServer* server = nullptr;
  DNSServer* dns = nullptr;
  HalFile* upFile = nullptr;
  bool fileOpen = false;
  bool uploadOk = false;
  size_t uploadBytes = 0;
  int received = 0;
};

namespace xtez {
// Full-screen sleep-image preview (four grays) with the given button hints.
bool drawSleepPreview(GfxRenderer& renderer, const MappedInputManager& input, const std::string& path,
                      const char* back, const char* confirm);
// Makes the image the sleep screen (Custom mode).
void useSleepImage(const std::string& path);
}  // namespace xtez

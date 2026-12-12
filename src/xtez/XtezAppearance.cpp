// XT-EZ Settings: sleep backgrounds (preview + select + download) and reading
// fonts (CrossPoint's own font picker and font downloader), plus a way into
// the full CrossPoint settings.

#include <Bitmap.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Arduino.h>
#include <WiFi.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

#include "CrossPointSettings.h"
#include "SdCardFontSystem.h"
#include "SilentRestart.h"
#include "XtezApps.h"
#include "XtezCommon.h"
#include "XtezHomeActivity.h"
#include "activities/network/WifiSelectionActivity.h"
#include "activities/settings/ClockSettingsActivity.h"
#include "activities/settings/FontDownloadActivity.h"
#include "activities/settings/TextSettingsActivity.h"
#include "fontIds.h"
#include "network/HttpDownloader.h"

using xtez::Btn;
using SleepMode = CrossPointSettings::SLEEP_SCREEN_MODE;

namespace {

constexpr const char* kChoiceFile = "sleep.txt";  // in /.xtez: an image path or "shuffle"
constexpr const char* kSleepDirs[] = {"/sleep", "/.sleep"};

// XT-EZ's own backgrounds, downloaded on request from the XT-EZ source
// repository (the same files the build's SD-card bundle carries).
constexpr const char* kBackgroundBaseUrl =
    "https://raw.githubusercontent.com/Lolacanola1/crosspoint-reader/xt-ez/xtez/sleep/";
constexpr const char* kBackgroundFiles[] = {
    "01-wordmark.bmp", "02-bookshelf.bmp", "03-mountains.bmp", "04-night-sky.bmp", "05-topography.bmp",
    "06-waves.bmp",    "07-sunrise.bmp",   "08-truchet.bmp",   "09-halftone.bmp",
};
constexpr int kBackgroundCount = sizeof(kBackgroundFiles) / sizeof(kBackgroundFiles[0]);

bool hasBmpExt(const char* name) {
  const size_t n = strlen(name);
  return n > 4 && strcasecmp(name + n - 4, ".bmp") == 0;
}

// "03-night-sky.bmp" -> "Night sky"
std::string prettyName(const std::string& path) {
  std::string base = path.substr(path.find_last_of('/') + 1);
  if (base.size() > 4) base.resize(base.size() - 4);
  size_t i = 0;
  while (i < base.size() && (isdigit(static_cast<unsigned char>(base[i])) || base[i] == '-' || base[i] == '_')) ++i;
  if (i < base.size()) base = base.substr(i);
  for (auto& c : base)
    if (c == '-' || c == '_') c = ' ';
  if (!base.empty()) base[0] = static_cast<char>(toupper(static_cast<unsigned char>(base[0])));
  return base;
}

std::string trimmed(std::string s) {
  while (!s.empty() && isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
  size_t i = 0;
  while (i < s.size() && isspace(static_cast<unsigned char>(s[i]))) ++i;
  return s.substr(i);
}

std::vector<std::string> listBackgrounds() {
  std::vector<std::string> out;
  char name[128];
  for (const char* dirPath : kSleepDirs) {
    auto dir = Storage.open(dirPath);
    if (!dir || !dir.isDirectory()) continue;
    for (auto f = dir.openNextFile(); f; f = dir.openNextFile()) {
      if (f.isDirectory()) continue;
      f.getName(name, sizeof(name));
      if (name[0] == '.' || !hasBmpExt(name)) continue;
      out.push_back(std::string(dirPath) + "/" + name);
      if (out.size() >= 60) break;
    }
  }
  std::sort(out.begin(), out.end());
  return out;
}

std::string currentChoice() { return trimmed(xtez::readText(kChoiceFile)); }

void applyChoice(const uint8_t mode, const std::string& choice) {
  SETTINGS.sleepScreen = mode;
  SETTINGS.saveToFile();
  xtez::writeText(kChoiceFile, choice + "\n");
}

std::string choiceLabel() {
  switch (SETTINGS.sleepScreen) {
    case SleepMode::CUSTOM: {
      const std::string c = currentChoice();
      if (c.empty() || c == "shuffle") return "Shuffle all backgrounds";
      return prettyName(c);
    }
    case SleepMode::COVER:
    case SleepMode::COVER_CUSTOM:
      return "Book cover";
    case SleepMode::LIGHT:
      return "Light logo";
    case SleepMode::BLANK:
      return "Blank";
    case SleepMode::QUICK_RESUME:
      return "Last screen";
    default:
      return "Dark logo";
  }
}

std::string fontLabel() {
  if (SETTINGS.sdFontFamilyName[0] != '\0') return SETTINGS.sdFontFamilyName;
  return "Built-in";
}

const char* cleanLevelHint() {
  switch (xtez::cleanLevel()) {
    case xtez::kCleanStandard:
      return "  -  fewest flashes";
    case xtez::kCleanMaximum:
      return "  -  no ghosting, flashes often";
    default:
      return "  -  balanced (Confirm to change)";
  }
}

std::string clockSummary() {
  const std::string clock = xtez::clockLabel();
  const std::string zone = SETTINGS.clockTimezone == 255 ? "time zone not set" : "time zone set";
  return (clock.empty() ? std::string("not synced") : clock) + "  -  " + zone;
}

int installedFontFamilies() { return static_cast<int>(sdFontSystem.registry().getFamilies().size()); }

// Draws a sleep image full screen with the panel's gray levels, the way the
// sleep screen will show it.
bool drawPreview(GfxRenderer& renderer, const MappedInputManager& input, const std::string& path,
                 const char* back = "Back", const char* confirm = "Use this", const char* prev = "Prev",
                 const char* next = "Next") {
  HalFile file;
  if (!Storage.openFileForRead("XTEZ", path, file)) return false;
  Bitmap bitmap(file, true);
  if (bitmap.parseHeaders() != BmpReaderError::Ok) return false;

  const int W = renderer.getScreenWidth();
  const int H = renderer.getScreenHeight();
  const int x = std::max(0, (W - bitmap.getWidth()) / 2);
  const int y = std::max(0, (H - bitmap.getHeight()) / 2);

  renderer.clearScreen();
  renderer.displayBuffer(HalDisplay::HALF_REFRESH);  // clean slate: nothing ghosts into the preview
  renderer.clearScreen();
  if (!renderer.drawBitmap(bitmap, x, y, W, H)) return false;
  // Button hints ride in the B/W pass, so they show over the image.
  xtez::drawHints(renderer, input, back, confirm, prev, next);
  if (!bitmap.hasGreyscale()) {
    renderer.displayBuffer(HalDisplay::HALF_REFRESH);
    return true;
  }

  const auto mode = renderer.grayscaleCapabilities(HalDisplay::GrayscaleMode::Direct).supported()
                        ? HalDisplay::GrayscaleMode::Direct
                        : HalDisplay::GrayscaleMode::Absolute;
  const bool absolute = renderer.grayscaleCapabilities(mode).supported();
  bool stored = false;
  if (absolute) {
    if (!renderer.displayGrayscaleBase(mode)) return true;
  } else {
    stored = renderer.storeBwBuffer();
    if (!stored) {
      renderer.displayBuffer(HalDisplay::HALF_REFRESH);
      return true;
    }
    renderer.displayGrayscaleBase(HalDisplay::HALF_REFRESH);
  }
  bool ready = true;
  for (const auto plane : {GfxRenderer::GRAYSCALE_LSB, GfxRenderer::GRAYSCALE_MSB}) {
    if (bitmap.rewindToData() != BmpReaderError::Ok) {
      ready = false;
      break;
    }
    renderer.clearScreen(absolute ? 0xFF : 0x00);
    renderer.setRenderMode(plane);
    if (!renderer.drawBitmap(bitmap, x, y, W, H)) {
      ready = false;
      break;
    }
    if (plane == GfxRenderer::GRAYSCALE_LSB)
      renderer.copyGrayscaleLsbBuffers();
    else
      renderer.copyGrayscaleMsbBuffers();
  }
  if (ready) renderer.displayGrayBuffer();
  renderer.setRenderMode(GfxRenderer::BW);
  if (stored) renderer.restoreBwBuffer();
  return true;
}

}  // namespace

namespace xtez {
bool drawSleepPreview(GfxRenderer& renderer, const MappedInputManager& input, const std::string& path,
                      const char* back, const char* confirm) {
  return drawPreview(renderer, input, path, back, confirm, "", "");
}
void useSleepImage(const std::string& path) { applyChoice(SleepMode::CUSTOM, path); }
}  // namespace xtez

// ===== Settings menu =============================================================

XtezSettingsActivity::XtezSettingsActivity(GfxRenderer& r, MappedInputManager& m)
    : XtezMenuActivity("XtezSettings", r, m, "Settings") {}

void XtezSettingsActivity::refreshEntries() {
  auto& r = renderer;
  auto& m = mappedInput;
  const int fonts = installedFontFamilies();
  entries = {
      {"Sleep background", "Now: " + choiceLabel() + "  -  preview and choose",
       [&r, &m] { activityManager.pushActivity(std::make_unique<XtezBackgroundsActivity>(r, m)); }},
      {"Photo from iPhone", "Turn a photo into your sleep screen - scan, pick, done",
       [&r, &m] { activityManager.pushActivity(std::make_unique<XtezPhotoDropActivity>(r, m)); }},
      {"Reading font", "Now: " + fontLabel() + "  -  " + std::to_string(fonts) + " fonts installed",
       [&r, &m] {
         activityManager.pushActivity(std::make_unique<TextSettingsActivity>(r, m, &sdFontSystem.registry(),
                                                                            TextSettingsActivity::Tab::Family));
       }},
      {"Download fonts", "Literata, Bitter, Lora and more over Wi-Fi",
       [&r, &m] { activityManager.pushActivity(std::make_unique<FontDownloadActivity>(r, m)); }},
      {"Text size and spacing", "Size, line spacing, margins",
       [&r, &m] {
         activityManager.pushActivity(std::make_unique<TextSettingsActivity>(r, m, &sdFontSystem.registry(),
                                                                            TextSettingsActivity::Tab::Size));
       }},
      {"Screen cleaning", std::string("Now: ") + xtez::cleanLevelName(xtez::cleanLevel()) + cleanLevelHint(),
       [] { xtez::setCleanLevel((xtez::cleanLevel() + 1) % 3); }},
      {"Sync time", "Set the date and clock over Wi-Fi",
       [&r, &m] { activityManager.pushActivity(std::make_unique<XtezTimeSyncActivity>(r, m)); }},
      {"Clock and time zone", "Now: " + clockSummary(),
       [&r, &m] { activityManager.pushActivity(std::make_unique<ClockSettingsActivity>(r, m)); }},
      {"All settings", "Display, buttons, Wi-Fi, reader, system", [] { activityManager.goToSettings(); }},
  };
}

// ===== Backgrounds ===============================================================

void XtezBackgroundsActivity::rebuild() {
  rows.clear();
  images = listBackgrounds();
  const std::string choice = currentChoice();
  const bool custom = SETTINGS.sleepScreen == SleepMode::CUSTOM;
  auto mark = [](bool on) { return on ? std::string("In use") : std::string(); };

  rows.push_back({Row::Photo, -1, "Add a photo from your iPhone", "Scan a code, pick a photo - it is converted for you"});
  rows.push_back({Row::Shuffle, -1, "Shuffle all backgrounds",
                  images.empty() ? "No backgrounds yet - download them below"
                                 : (custom && (choice.empty() || choice == "shuffle") ? "In use - a different one each sleep"
                                                                                       : "A different one each sleep")});
  for (int i = 0; i < static_cast<int>(images.size()); ++i) {
    rows.push_back({Row::Image, i, prettyName(images[i]), custom && choice == images[i] ? "In use  -  preview or delete" : "Preview or delete"});
  }
  rows.push_back({Row::Cover, -1, "Book cover", mark(SETTINGS.sleepScreen == SleepMode::COVER_CUSTOM ||
                                                     SETTINGS.sleepScreen == SleepMode::COVER)});
  rows.push_back({Row::Dark, -1, "Dark logo", mark(SETTINGS.sleepScreen == SleepMode::DARK)});
  rows.push_back({Row::Light, -1, "Light logo", mark(SETTINGS.sleepScreen == SleepMode::LIGHT)});
  rows.push_back({Row::Blank, -1, "Blank", mark(SETTINGS.sleepScreen == SleepMode::BLANK)});
  rows.push_back({Row::Download, -1, "Download XT-EZ backgrounds",
                  std::to_string(kBackgroundCount) + " designs, about 1.7 MB, over Wi-Fi"});
  selected = std::clamp(selected, 0, static_cast<int>(rows.size()) - 1);
}

void XtezBackgroundsActivity::onEnter() {
  Activity::onEnter();
  previewIndex = -1;
  rebuild();
  requestUpdate(true);
}

void XtezBackgroundsActivity::choose(const Row& row) {
  switch (row.kind) {
    case Row::Shuffle:
      if (images.empty()) return;
      applyChoice(SleepMode::CUSTOM, "shuffle");
      break;
    case Row::Image:
      applyChoice(SleepMode::CUSTOM, images[row.image]);
      break;
    case Row::Cover:
      // Cover of the open book; outside a book, the XT-EZ backgrounds.
      applyChoice(SleepMode::COVER_CUSTOM, currentChoice().empty() ? "shuffle" : currentChoice());
      break;
    case Row::Dark:
      applyChoice(SleepMode::DARK, currentChoice());
      break;
    case Row::Light:
      applyChoice(SleepMode::LIGHT, currentChoice());
      break;
    case Row::Blank:
      applyChoice(SleepMode::BLANK, currentChoice());
      break;
    case Row::Photo:
      activityManager.pushActivity(std::make_unique<XtezPhotoDropActivity>(renderer, mappedInput));
      return;
    case Row::Download:
      activityManager.pushActivity(std::make_unique<XtezBackgroundDownloadActivity>(renderer, mappedInput));
      return;
  }
  {
    RenderLock lock(*this);
    rebuild();
  }
  requestUpdate();
}

void XtezBackgroundsActivity::deleteImage(const int index) {
  const std::string path = images[index];
  const bool inUse = SETTINGS.sleepScreen == SleepMode::CUSTOM && currentChoice() == path;
  Storage.remove(path.c_str());
  LOG_INF("XTEZ", "Deleted sleep image %s", path.c_str());
  {
    RenderLock lock(*this);
    rebuild();
  }
  if (inUse) {
    // The deleted image was the sleep screen: shuffle the rest, or fall back
    // to the dark logo when none are left.
    if (images.empty()) {
      applyChoice(SleepMode::DARK, "");
    } else {
      applyChoice(SleepMode::CUSTOM, "shuffle");
    }
    RenderLock lock(*this);
    rebuild();
  }
}

void XtezBackgroundsActivity::loop() {
  if (confirmDelete) {
    if (mappedInput.wasReleased(Btn::Confirm)) {
      deleteImage(previewIndex);
      confirmDelete = false;
      const int n = static_cast<int>(images.size());
      previewIndex = n == 0 ? -1 : std::min(previewIndex, n - 1);  // show the next one, if any
      xtez::markNewScreen();
      requestUpdate();
    } else if (mappedInput.wasReleased(Btn::Back)) {
      confirmDelete = false;
      xtez::markNewScreen();
      requestUpdate();
    }
    return;
  }
  if (previewIndex >= 0) {
    const int n = static_cast<int>(images.size());
    if (mappedInput.wasReleased(Btn::Back)) {
      previewIndex = -1;
      xtez::markNewScreen();
      requestUpdate();
    } else if (mappedInput.wasReleased(Btn::Confirm)) {
      applyChoice(SleepMode::CUSTOM, images[previewIndex]);
      previewIndex = -1;
      xtez::markNewScreen();
      {
        RenderLock lock(*this);
        rebuild();
      }
      requestUpdate();
    } else if (mappedInput.wasReleased(Btn::Left)) {
      confirmDelete = true;  // ask first
      xtez::markNewScreen();
      requestUpdate();
    } else if ((mappedInput.wasPressed(Btn::Right) || mappedInput.wasPressed(Btn::Down)) && n > 1) {
      previewIndex = (previewIndex + 1) % n;
      requestUpdate();
    } else if (mappedInput.wasPressed(Btn::Up) && n > 1) {
      previewIndex = (previewIndex + n - 1) % n;
      requestUpdate();
    }
    return;
  }

  const int n = static_cast<int>(rows.size());
  if (mappedInput.wasReleased(Btn::Back)) {
    finish();
  } else if (xtez::prevPressed(mappedInput)) {
    selected = (selected + n - 1) % n;
    requestUpdate();
  } else if (xtez::nextPressed(mappedInput)) {
    selected = (selected + 1) % n;
    requestUpdate();
  } else if (mappedInput.wasReleased(Btn::Confirm)) {
    const Row& row = rows[selected];
    if (row.kind == Row::Image) {
      previewIndex = row.image;  // look first, then Confirm again to use it
      requestUpdate();
    } else {
      choose(row);
    }
  }
}

void XtezBackgroundsActivity::render(RenderLock&&) {
  if (confirmDelete && previewIndex >= 0) {
    const Rect c = xtez::beginPage(renderer, "Delete photo?");
    const int mid = c.y + c.height / 3;
    renderer.drawCenteredText(UI_12_FONT_ID, mid, prettyName(images[previewIndex]).c_str(), true, EpdFontFamily::BOLD);
    renderer.drawCenteredText(SMALL_FONT_ID, mid + 44, "This removes it from the X4's SD card.");
    renderer.drawCenteredText(SMALL_FONT_ID, mid + 70, "It cannot be undone.");
    xtez::drawHints(renderer, mappedInput, "Keep", "Delete", "", "");
    xtez::present(renderer);
    return;
  }
  if (previewIndex >= 0) {
    if (drawPreview(renderer, mappedInput, images[previewIndex], "Back", "Use this", "Delete", "Next")) {
      return;
    }
    previewIndex = -1;  // unreadable file: fall back to the list
  }

  const Rect c = xtez::beginPage(renderer, "Sleep background");
  const int rowH = 74;
  const int perPage = std::max(1, c.height / rowH);
  const int n = static_cast<int>(rows.size());
  const int first = (selected / perPage) * perPage;
  for (int i = first; i < n && i < first + perPage; ++i) {
    xtez::drawRow(renderer, c.x + 8, c.y + (i - first) * rowH, c.width - 16, rowH - 6, rows[i].title, rows[i].subtitle,
                  i == selected);
  }
  const bool onImage = rows[selected].kind == Row::Image;
  xtez::drawHints(renderer, mappedInput, "Back", onImage ? "Preview" : "Use", "Up", "Down");
  xtez::present(renderer);
}

// ===== Background download ======================================================

void XtezBackgroundDownloadActivity::onEnter() {
  Activity::onEnter();
  state = State::Working;
  done = 0;
  failed = 0;
  if (WiFi.status() == WL_CONNECTED) {
    requestUpdate(true);
    return;
  }
  ownsWifi = true;
  waitingForWifi = true;
  startActivityForResult(std::make_unique<WifiSelectionActivity>(renderer, mappedInput),
                         [this](const ActivityResult& result) {
                           waitingForWifi = false;
                           if (result.isCancelled) {
                             finish();
                             return;
                           }
                           requestUpdate(true);
                         });
}

void XtezBackgroundDownloadActivity::onExit() {
  Activity::onExit();
  if (ownsWifi && WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(false);
    delay(30);
    silentRestart();  // frees the Wi-Fi and TLS memory
  }
}

void XtezBackgroundDownloadActivity::runDownloads() {
  if (WiFi.status() != WL_CONNECTED) {
    state = State::Failed;
    requestUpdate();
    return;
  }
  Storage.ensureDirectoryExists("/sleep");
  for (int i = 0; i < kBackgroundCount; ++i) {
    const std::string dest = std::string("/sleep/") + kBackgroundFiles[i];
    if (ESP.getFreeHeap() < HttpDownloader::MIN_TLS_FREE_HEAP ||
        ESP.getMaxAllocHeap() < HttpDownloader::MIN_TLS_MAX_ALLOC) {
      LOG_ERR("XTEZ", "Not enough memory for TLS download");
      ++failed;
      continue;
    }
    const auto err = HttpDownloader::downloadToFile(std::string(kBackgroundBaseUrl) + kBackgroundFiles[i], dest);
    if (err == HttpDownloader::OK) {
      ++done;
    } else {
      ++failed;
      LOG_ERR("XTEZ", "Background download failed: %s (%d)", kBackgroundFiles[i], static_cast<int>(err));
    }
    requestUpdateAndWait();
  }
  if (done > 0 && currentChoice().empty()) applyChoice(SleepMode::CUSTOM, "shuffle");
  state = failed == 0 ? State::Done : (done > 0 ? State::Partial : State::Failed);
  requestUpdate();
}

void XtezBackgroundDownloadActivity::loop() {
  if (state == State::Working) {
    if (waitingForWifi) return;
    requestUpdateAndWait();
    runDownloads();
    return;
  }
  if (mappedInput.wasReleased(Btn::Back) || mappedInput.wasReleased(Btn::Confirm)) finish();
}

void XtezBackgroundDownloadActivity::render(RenderLock&&) {
  const Rect c = xtez::beginPage(renderer, "Download backgrounds");
  const int mid = c.y + c.height / 2 - 60;
  char line[64];
  switch (state) {
    case State::Working:
      snprintf(line, sizeof(line), "Downloading %d of %d...", std::min(done + failed + 1, kBackgroundCount),
               kBackgroundCount);
      renderer.drawCenteredText(UI_12_FONT_ID, mid, line, true, EpdFontFamily::BOLD);
      break;
    case State::Done:
      renderer.drawCenteredText(UI_12_FONT_ID, mid, "All backgrounds downloaded", true, EpdFontFamily::BOLD);
      renderer.drawCenteredText(SMALL_FONT_ID, mid + 40, "Choose one in Settings > Sleep background.");
      break;
    case State::Partial:
      snprintf(line, sizeof(line), "%d downloaded, %d failed", done, failed);
      renderer.drawCenteredText(UI_12_FONT_ID, mid, line, true, EpdFontFamily::BOLD);
      renderer.drawCenteredText(SMALL_FONT_ID, mid + 40, "Run it again to fetch the rest.");
      break;
    case State::Failed:
      renderer.drawCenteredText(UI_12_FONT_ID, mid, "Download failed", true, EpdFontFamily::BOLD);
      renderer.drawCenteredText(SMALL_FONT_ID, mid + 40, "Check the Wi-Fi connection and try again.");
      break;
  }
  const bool busy = state == State::Working;
  xtez::drawHints(renderer, mappedInput, busy ? "" : "Back", busy ? "" : "Done", "", "");
  xtez::present(renderer);
}

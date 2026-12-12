// XT-EZ Tools > Dictionary: offline US English (Princeton WordNet 3.0).
//
// The dictionary is the StarDict build in xtez/dictionary/WordNet-US (made by
// tools/xtez/make_dictionary.py). The X4 downloads it once over Wi-Fi into
// /dictionaries/WordNet-US, or it can be copied there from a computer. Lookups
// use CrossPoint's own dictionary engine, so the same dictionary also serves
// word lookup in the reader (hold OK on a page, pick a word, press OK).

#include <Arduino.h>
#include <HalStorage.h>
#include <Logging.h>
#include <WiFi.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "CrossPointSettings.h"
#include "SilentRestart.h"
#include "XtezApps.h"
#include "XtezCommon.h"
#include "activities/ActivityManager.h"
#include "activities/network/WifiSelectionActivity.h"
#include "activities/reader/DictionaryWordSelectActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "fontIds.h"
#include "network/HttpDownloader.h"
#include "util/Dictionary.h"
#include "util/DictionaryRegistry.h"

using xtez::Btn;

namespace {

constexpr const char* kDictName = "WordNet-US";
constexpr const char* kDictDir = "/dictionaries/WordNet-US";
constexpr const char* kDictUrl =
    "https://raw.githubusercontent.com/Lolacanola1/crosspoint-reader/xt-ez/xtez/dictionary/WordNet-US/";
// Small files first; the definitions last, since they take longest.
constexpr const char* kDictFiles[] = {"wordnet.ifo", "wordnet.syn", "wordnet.idx", "wordnet.dict.dz"};
constexpr int kDictFileCount = sizeof(kDictFiles) / sizeof(kDictFiles[0]);
constexpr size_t kDictTotalBytes = 872 + 54191 + 3018045 + 7669245;

void indexYield(void*) { vTaskDelay(1); }

bool dictionaryInstalled() {
  std::string base;
  return DictionaryRegistry::resolveBasePath(kDictName, base);
}

}  // namespace

bool xtez::ensureDictionary() {
  if (!dictionaryInstalled()) return false;
  bool changed = false;
  std::string current;
  // Use WordNet when no dictionary is chosen, or the chosen one has gone.
  if (SETTINGS.dictionaryName[0] == '\0' || !DictionaryRegistry::resolveBasePath(SETTINGS.dictionaryName, current)) {
    strncpy(SETTINGS.dictionaryName, kDictName, sizeof(SETTINGS.dictionaryName) - 1);
    SETTINGS.dictionaryName[sizeof(SETTINGS.dictionaryName) - 1] = '\0';
    changed = true;
  }
  // Holding OK on a page picks a word to look up, unless the reader has
  // already chosen something else for that button.
  if (SETTINGS.longPressMenuFunction == CrossPointSettings::LP_MENU_DISABLED) {
    SETTINGS.longPressMenuFunction = CrossPointSettings::LP_MENU_DICTIONARY;
    changed = true;
  }
  if (changed) SETTINGS.saveToFile();
  return true;
}

void XtezDictionaryActivity::onEnter() {
  Activity::onEnter();
  state = xtez::ensureDictionary() ? State::Ready : State::Missing;
  xtez::markNewScreen();
  requestUpdate(true);
}

void XtezDictionaryActivity::onExit() {
  Activity::onExit();
  if (ownsWifi && WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(false);
    delay(30);
    silentRestart();  // frees the Wi-Fi and TLS memory
  }
}

void XtezDictionaryActivity::askWord() {
  auto keyboard = std::make_unique<KeyboardEntryActivity>(renderer, mappedInput, "Look up a word", "", 40,
                                                          InputType::Text);
  startActivityForResult(std::move(keyboard), [this](const ActivityResult& result) {
    if (result.isCancelled) {
      requestUpdate(true);
      return;
    }
    std::string word = std::get<KeyboardResult>(result.data).text;
    while (!word.empty() && word.back() == ' ') word.pop_back();
    while (!word.empty() && word.front() == ' ') word.erase(0, 1);
    if (word.empty()) {
      requestUpdate(true);
      return;
    }
    lastWord = word;
    startActivityForResult(
        std::make_unique<DictionaryWordSelectActivity>(renderer, mappedInput, nullptr, 0, 0, std::move(word)),
        [this](const ActivityResult&) {
          xtez::markNewScreen();
          requestUpdate(true);
        });
  });
}

void XtezDictionaryActivity::startDownload() {
  state = State::Downloading;
  fileIndex = 0;
  downloaded = 0;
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
                             state = State::Missing;
                           }
                           requestUpdate(true);
                         });
}

void XtezDictionaryActivity::runDownload() {
  if (WiFi.status() != WL_CONNECTED) {
    state = State::Failed;
    requestUpdate();
    return;
  }
  Storage.ensureDirectoryExists("/dictionaries");
  Storage.ensureDirectoryExists(kDictDir);
  size_t before = 0;
  unsigned long lastDraw = 0;
  for (fileIndex = 0; fileIndex < kDictFileCount; ++fileIndex) {
    if (ESP.getFreeHeap() < HttpDownloader::MIN_TLS_FREE_HEAP ||
        ESP.getMaxAllocHeap() < HttpDownloader::MIN_TLS_MAX_ALLOC) {
      LOG_ERR("XTEZ", "Not enough memory for TLS download");
      state = State::Failed;
      requestUpdate();
      return;
    }
    const std::string dest = std::string(kDictDir) + "/" + kDictFiles[fileIndex];
    const auto err = HttpDownloader::downloadToFile(
        std::string(kDictUrl) + kDictFiles[fileIndex], dest,
        [this, before, &lastDraw](size_t got, size_t) {
          downloaded = before + got;
          // Redraw every few seconds: often enough to show progress, rarely
          // enough not to slow the transfer.
          if (millis() - lastDraw > 4000) {
            lastDraw = millis();
            xtez::presentQuietly();
            requestUpdateAndWait();
          }
        });
    if (err != HttpDownloader::OK) {
      LOG_ERR("XTEZ", "Dictionary download failed: %s (%d)", kDictFiles[fileIndex], static_cast<int>(err));
      state = State::Failed;
      requestUpdate();
      return;
    }
    HalFile f;
    if (Storage.openFileForRead("XTEZ", dest, f)) before += f.fileSize();
    downloaded = before;
  }

  // Build the lookup index now, so the first lookup is instant.
  state = State::Preparing;
  requestUpdateAndWait();
  Dictionary dict;
  bool ok = dict.open(kDictName);
  if (ok && dict.needsIndex()) ok = dict.buildIndex(&indexYield, nullptr, nullptr);
  if (!ok) {
    LOG_ERR("XTEZ", "Dictionary index build failed");
    state = State::Failed;
    requestUpdate();
    return;
  }
  xtez::ensureDictionary();
  state = State::Installed;
  requestUpdate();
}

void XtezDictionaryActivity::loop() {
  switch (state) {
    case State::Downloading:
      if (waitingForWifi) return;
      requestUpdateAndWait();
      runDownload();
      return;
    case State::Preparing:
      return;
    case State::Ready:
      if (mappedInput.wasReleased(Btn::Back)) {
        finish();
      } else if (mappedInput.wasReleased(Btn::Confirm)) {
        askWord();
      }
      return;
    case State::Missing:
      if (mappedInput.wasReleased(Btn::Back)) {
        finish();
      } else if (mappedInput.wasReleased(Btn::Confirm)) {
        startDownload();
      }
      return;
    case State::Installed:
      if (mappedInput.wasReleased(Btn::Back) || mappedInput.wasReleased(Btn::Confirm)) finish();
      return;
    case State::Failed:
      if (mappedInput.wasReleased(Btn::Back)) {
        finish();
      } else if (mappedInput.wasReleased(Btn::Confirm)) {
        startDownload();
      }
      return;
  }
}

void XtezDictionaryActivity::render(RenderLock&&) {
  const Rect c = xtez::beginPage(renderer, "Dictionary");
  const int x = c.x + 24;
  const int w = c.width - 48;
  int y = c.y + 40;
  const auto para = [&](int font, const char* text, bool bold = false) {
    renderer.drawText(font, x, y, text, true, bold ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR);
    y += renderer.getLineHeight(font) + 6;
  };
  char line[96];

  switch (state) {
    case State::Ready: {
      // The search field: a rounded box, like the shelf books.
      renderer.fillRoundedRect(x, y, w, 64, 10, Color::Black);
      renderer.drawText(UI_12_FONT_ID, x + 24, y + 18, "Look up a word", false, EpdFontFamily::BOLD);
      y += 64 + 20;
      if (!lastWord.empty()) {
        snprintf(line, sizeof(line), "Last: %s", lastWord.c_str());
        para(SMALL_FONT_ID, xtez::fit(renderer, SMALL_FONT_ID, line, w).c_str());
      }
      y += 16;
      para(UI_10_FONT_ID, "Look up words while reading", true);
      para(SMALL_FONT_ID, "1. On a book page, hold OK.");
      para(SMALL_FONT_ID, "2. Move to the word with the arrows.");
      para(SMALL_FONT_ID, "3. Press OK to see its meaning.");
      para(SMALL_FONT_ID, "Also in the reader menu: Look Up.");
      y += 16;
      para(SMALL_FONT_ID, "WordNet 3.0, US English, 147,000 words.");
      para(SMALL_FONT_ID, "Works offline. (c) Princeton University.");
      xtez::drawHints(renderer, mappedInput, "Back", "Type", "", "");
      break;
    }
    case State::Missing:
      para(UI_12_FONT_ID, "Get the dictionary", true);
      y += 8;
      para(SMALL_FONT_ID, "WordNet 3.0: American English, 147,000");
      para(SMALL_FONT_ID, "words and phrases with meanings, examples");
      para(SMALL_FONT_ID, "and similar words. Works offline.");
      y += 12;
      para(SMALL_FONT_ID, "Download once over Wi-Fi (11 MB, a few");
      para(SMALL_FONT_ID, "minutes), or copy the WordNet-US folder");
      para(SMALL_FONT_ID, "into /dictionaries on the SD card.");
      xtez::drawHints(renderer, mappedInput, "Back", "Download", "", "");
      break;
    case State::Downloading: {
      para(UI_12_FONT_ID, "Downloading dictionary...", true);
      y += 16;
      const int pct = static_cast<int>(downloaded * 100 / kDictTotalBytes);
      renderer.drawRoundedRect(x, y, w, 28, 2, 8, true);
      const int fillW = (w - 8) * std::min(pct, 100) / 100;
      if (fillW > 0) renderer.fillRoundedRect(x + 4, y + 4, fillW, 20, 6, Color::Black);
      y += 28 + 16;
      snprintf(line, sizeof(line), "%d%%  -  %.1f of %.1f MB", std::min(pct, 100), downloaded / 1048576.0,
               kDictTotalBytes / 1048576.0);
      para(SMALL_FONT_ID, line);
      para(SMALL_FONT_ID, "Keep the X4 awake and near Wi-Fi.");
      xtez::drawHints(renderer, mappedInput, "", "", "", "");
      break;
    }
    case State::Preparing:
      para(UI_12_FONT_ID, "Preparing dictionary...", true);
      y += 8;
      para(SMALL_FONT_ID, "Building the word index. This happens");
      para(SMALL_FONT_ID, "once and takes about a minute.");
      xtez::drawHints(renderer, mappedInput, "", "", "", "");
      break;
    case State::Installed:
      para(UI_12_FONT_ID, "Dictionary installed", true);
      y += 8;
      para(SMALL_FONT_ID, "Press Done. XT-EZ restarts to turn Wi-Fi");
      para(SMALL_FONT_ID, "off, then look words up here or while");
      para(SMALL_FONT_ID, "reading: hold OK on a page.");
      xtez::drawHints(renderer, mappedInput, "Back", "Done", "", "");
      break;
    case State::Failed:
      para(UI_12_FONT_ID, "Download failed", true);
      y += 8;
      para(SMALL_FONT_ID, "Check the Wi-Fi connection and try again.");
      para(SMALL_FONT_ID, "Files already fetched are downloaded again.");
      xtez::drawHints(renderer, mappedInput, "Back", "Retry", "", "");
      break;
  }
  xtez::present(renderer);
}

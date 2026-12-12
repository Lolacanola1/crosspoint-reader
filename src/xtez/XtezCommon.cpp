#include "XtezCommon.h"

#include <HalClock.h>
#include <HalStorage.h>
#include <TrustedTime.h>

#include <algorithm>
#include <cstdio>
#include <ctime>

#include "CrossPointSettings.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace xtez {

namespace {
int fastRefreshes = 0;
std::string lastTitle;
bool screenChanged = true;
bool quietNext = false;
int cachedCleanLevel = -1;

std::string pathFor(const char* name) {
  std::string p = kDir;
  p += "/";
  p += name;
  return p;
}
}  // namespace

Rect beginPage(const GfxRenderer& renderer, const char* title) {
  if (lastTitle != title) {
    lastTitle = title;
    screenChanged = true;
  }
  renderer.clearScreen();
  const Rect header = UITheme::getInstance().getHeaderRect(renderer, true, false);
  GUI.drawHeader(renderer, header, title, nullptr, false);
  const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  const int top = header.y + header.height + 8;
  return Rect(safe.x, top, safe.width, safe.y + safe.height - top);
}

void drawHints(GfxRenderer& renderer, const MappedInputManager& input, const char* back, const char* confirm,
               const char* prev, const char* next) {
  const auto labels = input.mapLabels(back, confirm, prev, next);
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

int cleanLevel() {
  if (cachedCleanLevel < 0) {
    const std::string t = readText("clean.txt");
    cachedCleanLevel = t.empty() ? kCleanStrong : std::clamp(t[0] - '0', 0, 2);
  }
  return cachedCleanLevel;
}

void setCleanLevel(const int level) {
  cachedCleanLevel = std::clamp(level, 0, 2);
  writeText("clean.txt", std::to_string(cachedCleanLevel) + "\n");
}

const char* cleanLevelName(const int level) {
  switch (level) {
    case kCleanStandard:
      return "Standard";
    case kCleanMaximum:
      return "Maximum";
    default:
      return "Strong";
  }
}

void presentQuietly() { quietNext = true; }

// Refresh pacing. A FAST update only redraws pixels that changed, so traces
// of old content build up; HALF clears them with one flash, FULL with the
// complete multi-flash waveform.
//   Standard: HALF on a new screen, HALF after 16 fast updates.
//   Strong:   HALF on a new screen, HALF after 6 fast updates.   (default)
//   Maximum:  FULL on a new screen, every update HALF.
void present(const GfxRenderer& renderer, const bool forceClean) {
  const int level = cleanLevel();
  if (quietNext && !forceClean && !screenChanged) {
    // Clock tick: a fast update that does not count toward the next clean.
    quietNext = false;
    renderer.displayBuffer(HalDisplay::FAST_REFRESH);
    return;
  }
  quietNext = false;
  if (screenChanged || forceClean) {
    fastRefreshes = 0;
    screenChanged = false;
    renderer.displayBuffer(level == kCleanMaximum ? HalDisplay::FULL_REFRESH : HalDisplay::HALF_REFRESH);
    return;
  }
  const int every = level == kCleanStandard ? 16 : level == kCleanStrong ? 6 : 1;
  if (++fastRefreshes >= every) {
    fastRefreshes = 0;
    renderer.displayBuffer(HalDisplay::HALF_REFRESH);
  } else {
    renderer.displayBuffer(HalDisplay::FAST_REFRESH);
  }
}

bool prevPressed(const MappedInputManager& input) {
  return input.wasPressed(Btn::Up) || input.wasPressed(Btn::Left) || input.wasPressed(Btn::NavPrevious);
}

bool nextPressed(const MappedInputManager& input) {
  return input.wasPressed(Btn::Down) || input.wasPressed(Btn::Right) || input.wasPressed(Btn::NavNext);
}

std::string readText(const char* name) {
  const std::string path = pathFor(name);
  if (!Storage.exists(path.c_str())) return {};
  std::string out;
  if (!Storage.readFileToString("XTEZ", path, 16 * 1024, out)) return {};
  return out;
}

bool writeText(const char* name, const std::string& text) {
  Storage.ensureDirectoryExists(kDir);
  return Storage.writeFile(pathFor(name).c_str(), String(text.c_str()));
}

std::vector<std::string> readLines(const char* name) {
  std::vector<std::string> lines;
  const std::string text = readText(name);
  size_t start = 0;
  while (start < text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    std::string line = text.substr(start, end - start);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (!line.empty()) lines.push_back(line);
    start = end + 1;
  }
  return lines;
}

bool writeLines(const char* name, const std::vector<std::string>& lines) {
  std::string text;
  for (const auto& l : lines) {
    text += l;
    text += '\n';
  }
  return writeText(name, text);
}

void markNewScreen() { screenChanged = true; }

bool localNow(struct tm& out) {
  // Boards with a battery-backed RTC report through halClock. The X4 has none:
  // there the ESP32's own clock carries the time through sleep, set by SNTP on
  // any Wi-Fi connection and kept across power-off by TrustedTime's floor.
  if (halClock.isAvailable() && halClock.localTime(out) && out.tm_year >= 124) return true;
  const int64_t now = trustedtime::trustedNow();
  if (now <= 0) return false;
  const time_t t = static_cast<time_t>(now);
  localtime_r(&t, &out);
  return out.tm_year >= 124;
}

int todayNumber() {
  struct tm t {};
  if (!localNow(t)) return -1;
  // Days from civil (Howard Hinnant), avoids timegm and timezone drift.
  int y = t.tm_year + 1900;
  const int m = t.tm_mon + 1;
  const int d = t.tm_mday;
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int>(doe) - 719468;
}

std::string todayLabel() {
  struct tm t {};
  if (!localNow(t)) return {};
  char buf[40];
  strftime(buf, sizeof(buf), "%A, %B %d", &t);
  return buf;
}

std::string clockLabel() {
  struct tm t {};
  if (!localNow(t)) return {};
  char buf[12];
  if (SETTINGS.clockFormat == 1) {
    const int h12 = t.tm_hour % 12 == 0 ? 12 : t.tm_hour % 12;
    snprintf(buf, sizeof(buf), "%d:%02d %s", h12, t.tm_min, t.tm_hour >= 12 ? "PM" : "AM");
  } else {
    snprintf(buf, sizeof(buf), "%02d:%02d", t.tm_hour, t.tm_min);
  }
  return buf;
}

std::string fit(const GfxRenderer& renderer, const int fontId, const std::string& text, const int maxWidth,
                const EpdFontFamily::Style style) {
  if (renderer.getTextWidth(fontId, text.c_str(), style) <= maxWidth) return text;
  std::string s = text;
  while (!s.empty()) {
    // Drop a whole UTF-8 code point.
    do {
      s.pop_back();
    } while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80);
    const std::string candidate = s + "...";
    if (renderer.getTextWidth(fontId, candidate.c_str(), style) <= maxWidth) return candidate;
  }
  return "...";
}

// A row drawn as a book lying on a shelf: rounded cover, solid spine on the
// left, page edges on the right. Books differ a little in length (derived
// from the title, so a row keeps its length); the selected one is solid
// black with white type. Matches the device-wide list style.
void drawRow(const GfxRenderer& renderer, const int x, const int y, const int w, const int h,
             const std::string& title, const std::string& subtitle, const bool selected) {
  unsigned hash = 2166136261u;
  for (const char ch : title) hash = (hash ^ static_cast<unsigned char>(ch)) * 16777619u;
  const int bw = w - static_cast<int>(hash % 4) * 8;
  const bool ink = !selected;
  if (selected) {
    renderer.fillRoundedRect(x, y, bw, h, 7, Color::Black);
    renderer.drawLine(x + 11, y + 5, x + 11, y + h - 6, 2, false);
  } else {
    renderer.fillRoundedRect(x, y, bw, h, 7, Color::White);
    renderer.drawRoundedRect(x, y, bw, h, 2, 7, true);
    renderer.fillRoundedRect(x, y, 11, h, 7, true, false, true, false, Color::Black);
  }
  renderer.drawLine(x + bw - 8, y + 6, x + bw - 8, y + h - 7, ink);
  renderer.drawLine(x + bw - 12, y + 6, x + bw - 12, y + h - 7, ink);
  const int pad = 26;
  const int textW = bw - pad - 22;
  const int titleH = renderer.getLineHeight(UI_12_FONT_ID);
  if (subtitle.empty()) {
    renderer.drawText(UI_12_FONT_ID, x + pad, y + (h - titleH) / 2,
                      fit(renderer, UI_12_FONT_ID, title, textW, EpdFontFamily::BOLD).c_str(), ink,
                      EpdFontFamily::BOLD);
    return;
  }
  const int subH = renderer.getLineHeight(SMALL_FONT_ID);
  const int top = y + (h - titleH - subH - 2) / 2;
  renderer.drawText(UI_12_FONT_ID, x + pad, top,
                    fit(renderer, UI_12_FONT_ID, title, textW, EpdFontFamily::BOLD).c_str(), ink,
                    EpdFontFamily::BOLD);
  renderer.drawText(SMALL_FONT_ID, x + pad, top + titleH + 2, fit(renderer, SMALL_FONT_ID, subtitle, textW).c_str(),
                    ink);
}

}  // namespace xtez

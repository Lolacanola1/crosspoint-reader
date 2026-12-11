#include "XtezCommon.h"

#include <HalClock.h>
#include <HalStorage.h>

#include <ctime>

#include "CrossPointSettings.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace xtez {

namespace {
int fastRefreshes = 0;
constexpr int kCleanEvery = 24;

std::string pathFor(const char* name) {
  std::string p = kDir;
  p += "/";
  p += name;
  return p;
}
}  // namespace

Rect beginPage(const GfxRenderer& renderer, const char* title) {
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

void present(const GfxRenderer& renderer, const bool forceClean) {
  if (forceClean || ++fastRefreshes >= kCleanEvery) {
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

int todayNumber() {
  struct tm t {};
  if (!halClock.isAvailable() || !halClock.localTime(t)) return -1;
  if (t.tm_year < 124) return -1;  // clock never set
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
  if (!halClock.isAvailable() || !halClock.localTime(t) || t.tm_year < 124) return {};
  char buf[40];
  strftime(buf, sizeof(buf), "%A, %B %d", &t);
  return buf;
}

std::string clockLabel() {
  char buf[12];
  if (!halClock.isAvailable() || !halClock.formatTime(buf, sizeof(buf), SETTINGS.clockFormat == 1)) return {};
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

void drawRow(const GfxRenderer& renderer, const int x, const int y, const int w, const int h,
             const std::string& title, const std::string& subtitle, const bool selected) {
  if (selected) renderer.fillRoundedRect(x, y, w, h, 8, Color::Black);
  const int pad = 18;
  const bool white = !selected;
  const int titleH = renderer.getLineHeight(UI_12_FONT_ID);
  if (subtitle.empty()) {
    renderer.drawText(UI_12_FONT_ID, x + pad, y + (h - titleH) / 2,
                      fit(renderer, UI_12_FONT_ID, title, w - 2 * pad, EpdFontFamily::BOLD).c_str(), white,
                      EpdFontFamily::BOLD);
    return;
  }
  const int subH = renderer.getLineHeight(SMALL_FONT_ID);
  const int top = y + (h - titleH - subH - 2) / 2;
  renderer.drawText(UI_12_FONT_ID, x + pad, top,
                    fit(renderer, UI_12_FONT_ID, title, w - 2 * pad, EpdFontFamily::BOLD).c_str(), white,
                    EpdFontFamily::BOLD);
  renderer.drawText(SMALL_FONT_ID, x + pad, top + titleH + 2,
                    fit(renderer, SMALL_FONT_ID, subtitle, w - 2 * pad).c_str(), white);
  if (!selected) renderer.drawLine(x + pad, y + h - 1, x + w - pad, y + h - 1, true);
}

}  // namespace xtez

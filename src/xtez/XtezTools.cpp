#include <Arduino.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>

#include "XtezApps.h"
#include "XtezCommon.h"
#include "fontIds.h"

using xtez::Btn;

namespace {
constexpr unsigned long kHoldMs = 600;

// ---- Keypad shared by Calculator, Measure and Convert ----
struct Keypad {
  const std::vector<std::vector<const char*>>* rows;
  int count() const {
    int n = 0;
    for (const auto& r : *rows) n += static_cast<int>(r.size());
    return n;
  }
  void locate(int idx, int& row, int& col) const {
    row = 0;
    for (const auto& r : *rows) {
      if (idx < static_cast<int>(r.size())) {
        col = idx;
        return;
      }
      idx -= static_cast<int>(r.size());
      ++row;
    }
    row = 0;
    col = 0;
  }
  int index(int row, int col) const {
    int idx = 0;
    for (int r = 0; r < row; ++r) idx += static_cast<int>((*rows)[r].size());
    return idx + col;
  }
  const char* label(int idx) const {
    int r, c;
    locate(idx, r, c);
    return (*rows)[r][c];
  }
  // Returns true when the selection moved.
  bool navigate(const MappedInputManager& in, int& idx) const {
    int r, c;
    locate(idx, r, c);
    const int nRows = static_cast<int>(rows->size());
    const int len = static_cast<int>((*rows)[r].size());
    if (in.wasPressed(Btn::Left)) {
      idx = index(r, (c + len - 1) % len);
    } else if (in.wasPressed(Btn::Right)) {
      idx = index(r, (c + 1) % len);
    } else if (in.wasPressed(Btn::Up) || in.wasPressed(Btn::Down)) {
      const int nr = in.wasPressed(Btn::Up) ? (r + nRows - 1) % nRows : (r + 1) % nRows;
      const int oldLen = len;
      const int newLen = static_cast<int>((*rows)[nr].size());
      // Keep the horizontal position proportional across rows of different length.
      const int nc = std::min(newLen - 1, (c * newLen + newLen / 2) / std::max(1, oldLen));
      idx = index(nr, oldLen == newLen ? c : nc);
    } else {
      return false;
    }
    return true;
  }
  void draw(const GfxRenderer& r, int x, int y, int w, int keyH, int sel) const {
    const int gap = 6;
    int idx = 0;
    for (const auto& row : *rows) {
      const int n = static_cast<int>(row.size());
      const int kw = (w - (n - 1) * gap) / n;
      for (int i = 0; i < n; ++i, ++idx) {
        const int kx = x + i * (kw + gap);
        const bool s = idx == sel;
        if (s) {
          r.fillRoundedRect(kx, y, kw, keyH, 8, Color::Black);
        } else {
          r.drawRoundedRect(kx, y, kw, keyH, 2, 8, true);
        }
        const char* lab = row[i];
        const int font = strlen(lab) > 2 ? UI_10_FONT_ID : UI_12_FONT_ID;
        const int tw = r.getTextWidth(font, lab, EpdFontFamily::BOLD);
        r.drawText(font, kx + (kw - tw) / 2, y + (keyH - r.getLineHeight(font)) / 2, lab, !s, EpdFontFamily::BOLD);
      }
      y += keyH + gap;
    }
  }
};

const std::vector<std::vector<const char*>> kCalcRows = {
    {"7", "8", "9", "\xC3\xB7", "C"},  // ÷
    {"4", "5", "6", "\xC3\x97", "DEL"},  // ×
    {"1", "2", "3", "-", "("},
    {"0", ".", "%", "+", ")"},
    {"="},
};
const std::vector<std::vector<const char*>> kMeasureRows = {
    {"7", "8", "9", "'", "C"},
    {"4", "5", "6", "\"", "DEL"},
    {"1", "2", "3", "/", "SPACE"},
    {"0", "+", "-", "\xC3\x97", "\xC3\xB7"},
    {"="},
};

void popCodepoint(std::string& s) {
  while (!s.empty()) {
    const unsigned char ch = static_cast<unsigned char>(s.back());
    s.pop_back();
    if ((ch & 0xC0) != 0x80) break;
  }
}

// ---- Expression evaluator ----
// Calculator: + - × ÷ ( ) % and decimals.
// Measure:    values like 5' 3 1/2" (feet, inches, mixed fractions); plain numbers are inches.
class Parser {
  const std::string& s;
  size_t p = 0;
  bool measure;

 public:
  bool error = false;
  Parser(const std::string& text, bool measureMode) : s(text), measure(measureMode) {}

  void skip() {
    while (p < s.size() && s[p] == ' ') ++p;
  }
  bool peekOp(const char* op) {
    skip();
    const size_t n = strlen(op);
    if (s.compare(p, n, op) == 0) {
      p += n;
      return true;
    }
    return false;
  }
  bool atDigit() {
    skip();
    return p < s.size() && (isdigit(static_cast<unsigned char>(s[p])) || s[p] == '.');
  }
  double number() {
    skip();
    const size_t start = p;
    while (p < s.size() && (isdigit(static_cast<unsigned char>(s[p])) || s[p] == '.')) ++p;
    if (start == p) {
      error = true;
      return 0;
    }
    return atof(s.substr(start, p - start).c_str());
  }
  // number with optional /denominator (measure mode only).
  double fraction() {
    double v = number();
    if (measure && p < s.size() && s[p] == '/') {
      ++p;
      const double d = number();
      if (d == 0) {
        error = true;
        return 0;
      }
      v /= d;
    }
    return v;
  }
  double value() {
    if (!measure) return number();
    // A run of terms with no operator between them is summed: 5' 3 1/2"
    double total = 0;
    bool any = false;
    while (atDigit()) {
      double v = fraction();
      skip();
      if (p < s.size() && s[p] == '\'') {
        v *= 12;
        ++p;
      } else if (p < s.size() && s[p] == '"') {
        ++p;
      }
      total += v;
      any = true;
    }
    if (!any) error = true;
    return total;
  }
  double factor() {
    skip();
    if (peekOp("-")) return -factor();
    if (peekOp("(")) {
      const double v = expr();
      if (!peekOp(")")) error = true;
      return v;
    }
    double v = value();
    if (!measure && peekOp("%")) v /= 100.0;
    return v;
  }
  double term() {
    double v = factor();
    while (!error) {
      if (peekOp("\xC3\x97")) {
        v *= factor();
      } else if (peekOp("\xC3\xB7")) {
        const double d = factor();
        if (d == 0) {
          error = true;
          return 0;
        }
        v /= d;
      } else {
        break;
      }
    }
    return v;
  }
  double expr() {
    double v = term();
    while (!error) {
      if (peekOp("+")) {
        v += term();
      } else if (peekOp("-")) {
        v -= term();
      } else {
        break;
      }
    }
    return v;
  }
  bool done() {
    skip();
    return p >= s.size();
  }
};

std::string formatNumber(double v) {
  char b[40];
  if (std::fabs(v) >= 1e12 || (std::fabs(v) < 1e-6 && v != 0)) {
    snprintf(b, sizeof(b), "%.6g", v);
  } else {
    snprintf(b, sizeof(b), "%.6f", v);
    // trim trailing zeros
    char* e = b + strlen(b) - 1;
    while (e > b && *e == '0') *e-- = 0;
    if (*e == '.') *e = 0;
  }
  return b;
}

// Feet-inches-fraction to the nearest 1/denom inch: 5' 3-1/2"
std::string formatFeetInches(double inches, int denom) {
  const bool neg = inches < 0;
  long units = lround(std::fabs(inches) * denom);
  const long perFoot = 12L * denom;
  const long feet = units / perFoot;
  units %= perFoot;
  const long whole = units / denom;
  long num = units % denom;
  long den = denom;
  while (num && num % 2 == 0) {
    num /= 2;
    den /= 2;
  }
  char b[48];
  if (num) {
    snprintf(b, sizeof(b), "%s%ld' %ld-%ld/%ld\"", neg ? "-" : "", feet, whole, num, den);
  } else {
    snprintf(b, sizeof(b), "%s%ld' %ld\"", neg ? "-" : "", feet, whole);
  }
  return b;
}

// Large seven-segment digits for the timers (no large font needed).
void drawSegDigit(const GfxRenderer& r, int x, int y, int w, int h, char ch) {
  static const uint8_t seg[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
  const int t = std::max(6, w / 6);
  if (ch == ':') {
    r.fillRect(x + w / 2 - t / 2, y + h / 3 - t / 2, t, t, true);
    r.fillRect(x + w / 2 - t / 2, y + 2 * h / 3 - t / 2, t, t, true);
    return;
  }
  if (ch < '0' || ch > '9') return;
  const uint8_t m = seg[ch - '0'];
  const int half = h / 2;
  if (m & 0x01) r.fillRect(x + t, y, w - 2 * t, t, true);                     // a
  if (m & 0x02) r.fillRect(x + w - t, y + t, t, half - t, true);              // b
  if (m & 0x04) r.fillRect(x + w - t, y + half, t, half - t, true);           // c
  if (m & 0x08) r.fillRect(x + t, y + h - t, w - 2 * t, t, true);             // d
  if (m & 0x10) r.fillRect(x, y + half, t, half - t, true);                   // e
  if (m & 0x20) r.fillRect(x, y + t, t, half - t, true);                      // f
  if (m & 0x40) r.fillRect(x + t, y + half - t / 2, w - 2 * t, t, true);      // g
}

void drawSegText(const GfxRenderer& r, int centerX, int y, int digitW, int h, const char* text) {
  const int gap = digitW / 4;
  int total = 0;
  for (const char* p = text; *p; ++p) total += (*p == ':' ? digitW / 2 : digitW) + gap;
  total -= gap;
  int x = centerX - total / 2;
  for (const char* p = text; *p; ++p) {
    const int w = *p == ':' ? digitW / 2 : digitW;
    drawSegDigit(r, x, y, w, h, *p);
    x += w + gap;
  }
}
}  // namespace

// ===== Calculator / Measure =========================================================

void XtezCalcActivity::onEnter() {
  Activity::onEnter();
  expr.clear();
  result.clear();
  detail.clear();
  keyIndex = 0;
  requestUpdate(true);
}

void XtezCalcActivity::evaluate() {
  if (expr.empty()) return;
  Parser p(expr, measure);
  const double v = p.expr();
  if (p.error || !p.done() || std::isnan(v) || std::isinf(v)) {
    result = "Error";
    detail = measure ? "Example: 10' 4 1/2\" - 3' 7/8\"" : "Check the expression";
    return;
  }
  if (!measure) {
    result = formatNumber(v);
    detail.clear();
    return;
  }
  result = formatFeetInches(v, 16);
  char b[96];
  snprintf(b, sizeof(b), "%s in   %s ft   %s mm", formatNumber(std::round(v * 1000) / 1000).c_str(),
           formatNumber(std::round(v / 12 * 1000) / 1000).c_str(), formatNumber(std::round(v * 25.4 * 10) / 10).c_str());
  detail = b;
  detail += "\nNearest 1/8: " + formatFeetInches(v, 8);
}

void XtezCalcActivity::pressKey(const int key) {
  Keypad kp{measure ? &kMeasureRows : &kCalcRows};
  const std::string k = kp.label(key);
  if (k == "C") {
    expr.clear();
    result.clear();
    detail.clear();
  } else if (k == "DEL") {
    popCodepoint(expr);
  } else if (k == "=") {
    evaluate();
  } else if (k == "SPACE") {
    if (!expr.empty() && expr.back() != ' ') expr += ' ';
  } else {
    if (!result.empty() && result != "Error" && expr.size() && (k == "+" || k == "-" || k == "\xC3\x97" || k == "\xC3\xB7")) {
      // Continue from the previous answer.
      if (!measure) expr = result;
    }
    if (expr.size() < 48) expr += k;
  }
}

void XtezCalcActivity::loop() {
  Keypad kp{measure ? &kMeasureRows : &kCalcRows};
  if (mappedInput.wasReleased(Btn::Back)) {
    if (!expr.empty()) {
      popCodepoint(expr);
      requestUpdate();
    } else {
      finish();
    }
    return;
  }
  if (kp.navigate(mappedInput, keyIndex)) {
    requestUpdate();
  } else if (mappedInput.wasReleased(Btn::Confirm)) {
    pressKey(keyIndex);
    requestUpdate();
  }
}

void XtezCalcActivity::render(RenderLock&&) {
  Keypad kp{measure ? &kMeasureRows : &kCalcRows};
  const Rect c = xtez::beginPage(renderer, measure ? "Measure" : "Calculator");
  const int x = c.x + 12;
  const int w = c.width - 24;
  int y = c.y + 4;
  // Display panel.
  const int panelH = 190;
  renderer.drawRoundedRect(x, y, w, panelH, 2, 12, true);
  const std::string shown = expr.empty() ? (measure ? "e.g. 7' 3 5/8\" \xC3\xB7 3" : "0") : expr;
  renderer.drawText(UI_12_FONT_ID, x + 16, y + 14, xtez::fit(renderer, UI_12_FONT_ID, shown, w - 32).c_str());
  if (!result.empty()) {
    const std::string r = "= " + result;
    const int font = NOTOSANS_18_FONT_ID;
    const int tw = renderer.getTextWidth(font, r.c_str(), EpdFontFamily::BOLD);
    renderer.drawText(font, x + w - 16 - std::min(tw, w - 32), y + 64, xtez::fit(renderer, font, r, w - 32).c_str(),
                      true, EpdFontFamily::BOLD);
  }
  if (!detail.empty()) {
    int dy = y + 120;
    size_t start = 0;
    while (start < detail.size()) {
      size_t end = detail.find('\n', start);
      if (end == std::string::npos) end = detail.size();
      renderer.drawText(SMALL_FONT_ID, x + 16, dy, detail.substr(start, end - start).c_str());
      dy += renderer.getLineHeight(SMALL_FONT_ID) + 2;
      start = end + 1;
    }
  }
  y += panelH + 14;
  const int rowsN = static_cast<int>(kp.rows->size());
  const int keyH = std::min(70, (c.y + c.height - y - (rowsN - 1) * 6) / rowsN);
  kp.draw(renderer, x, y, w, keyH, keyIndex);
  xtez::drawHints(renderer, mappedInput, expr.empty() ? "Back" : "Delete", "Press", "Left", "Right");
  xtez::present(renderer);
}

// ===== Converter ==================================================================

namespace {
struct Unit {
  const char* name;
  double toBase;  // multiply to get the base unit
};
struct Category {
  const char* name;
  std::vector<Unit> units;
};
const std::vector<Category> kCategories = {
    {"Length",
     {{"mm", 0.001}, {"cm", 0.01}, {"m", 1}, {"km", 1000}, {"in", 0.0254}, {"ft", 0.3048}, {"yd", 0.9144},
      {"mi", 1609.344}}},
    {"Area",
     {{"sq in", 0.00064516}, {"sq ft", 0.09290304}, {"sq yd", 0.83612736}, {"acre", 4046.8564224}, {"sq m", 1},
      {"hectare", 10000}}},
    {"Weight", {{"g", 0.001}, {"kg", 1}, {"oz", 0.028349523125}, {"lb", 0.45359237}, {"US ton", 907.18474}}},
    {"Volume",
     {{"mL", 0.001}, {"L", 1}, {"tsp", 0.00492892159375}, {"tbsp", 0.01478676478125}, {"fl oz", 0.0295735295625},
      {"cup", 0.2365882365}, {"gal", 3.785411784}}},
    {"Temp", {{"\xC2\xB0" "C", 0}, {"\xC2\xB0" "F", 0}, {"K", 0}}},
};
const std::vector<std::vector<const char*>> kConvertRows = {
    {"7", "8", "9", "DEL"},
    {"4", "5", "6", "C"},
    {"1", "2", "3", "-"},
    {"0", ".", "UNIT", "TYPE"},
};

double convertTemp(double v, int from, int to) {
  double c = from == 0 ? v : (from == 1 ? (v - 32) * 5 / 9 : v - 273.15);
  return to == 0 ? c : (to == 1 ? c * 9 / 5 + 32 : c + 273.15);
}
}  // namespace

void XtezConvertActivity::onEnter() {
  Activity::onEnter();
  requestUpdate(true);
}

void XtezConvertActivity::pressKey(const int key) {
  Keypad kp{&kConvertRows};
  const std::string k = kp.label(key);
  if (k == "DEL") {
    if (!value.empty()) value.pop_back();
  } else if (k == "C") {
    value.clear();
  } else if (k == "-") {
    value = (!value.empty() && value[0] == '-') ? value.substr(1) : "-" + value;
  } else if (k == "UNIT") {
    fromUnit = (fromUnit + 1) % static_cast<int>(kCategories[category].units.size());
  } else if (k == "TYPE") {
    category = (category + 1) % static_cast<int>(kCategories.size());
    fromUnit = 0;
  } else if (k == ".") {
    if (value.find('.') == std::string::npos) value += value.empty() ? "0." : ".";
  } else if (value.size() < 12) {
    if (value == "0") value.clear();
    value += k;
  }
}

void XtezConvertActivity::loop() {
  Keypad kp{&kConvertRows};
  if (mappedInput.wasReleased(Btn::Back)) {
    finish();
    return;
  }
  if (kp.navigate(mappedInput, keyIndex)) {
    requestUpdate();
  } else if (mappedInput.wasReleased(Btn::Confirm)) {
    pressKey(keyIndex);
    requestUpdate();
  }
}

void XtezConvertActivity::render(RenderLock&&) {
  Keypad kp{&kConvertRows};
  const Category& cat = kCategories[category];
  const std::string title = std::string("Convert - ") + cat.name;
  const Rect c = xtez::beginPage(renderer, title.c_str());
  const int x = c.x + 12;
  const int w = c.width - 24;
  int y = c.y + 4;
  const double v = atof(value.c_str());
  const std::string head = (value.empty() ? "0" : value) + " " + cat.units[fromUnit].name;
  renderer.drawText(NOTOSANS_18_FONT_ID, x + 8, y, head.c_str(), true, EpdFontFamily::BOLD);
  y += renderer.getLineHeight(NOTOSANS_18_FONT_ID) + 10;
  const int lh = renderer.getLineHeight(UI_10_FONT_ID) + 8;
  const bool temp = category == static_cast<int>(kCategories.size()) - 1;
  for (int i = 0; i < static_cast<int>(cat.units.size()); ++i) {
    if (i == fromUnit) continue;
    const double out = temp ? convertTemp(v, fromUnit, i) : v * cat.units[fromUnit].toBase / cat.units[i].toBase;
    char b[40];
    snprintf(b, sizeof(b), "%.6g", out);
    renderer.drawText(UI_10_FONT_ID, x + 8, y, cat.units[i].name, true, EpdFontFamily::BOLD);
    const int tw = renderer.getTextWidth(UI_10_FONT_ID, b);
    renderer.drawText(UI_10_FONT_ID, x + w - 8 - tw, y, b);
    renderer.drawLine(x + 8, y + lh - 4, x + w - 8, y + lh - 4, true);
    y += lh;
  }
  const int keyH = 64;
  const int kyTop = c.y + c.height - (4 * keyH + 3 * 6);
  renderer.drawText(SMALL_FONT_ID, x + 8, kyTop - renderer.getLineHeight(SMALL_FONT_ID) - 6,
                    "UNIT changes the input unit, TYPE the category.");
  kp.draw(renderer, x, kyTop, w, keyH, keyIndex);
  xtez::drawHints(renderer, mappedInput, "Back", "Press", "Left", "Right");
  xtez::present(renderer);
}

// ===== Timers =====================================================================

XtezTimerActivity::XtezTimerActivity(GfxRenderer& r, MappedInputManager& m, const Mode mode)
    : Activity(mode == Mode::Focus ? "XtezFocus" : (mode == Mode::Countdown ? "XtezTimer" : "XtezStopwatch"), r, m),
      mode(mode) {
  minutes = mode == Mode::Focus ? 25 : 10;
}

uint32_t XtezTimerActivity::current() const { return elapsedMs + (running ? millis() - startedAt : 0); }

void XtezTimerActivity::complete() {
  running = false;
  done = true;
  if (mode == Mode::Focus && !onBreak) {
    const auto l = xtez::readLines("focus.txt");
    const int total = l.empty() ? 0 : atoi(l[0].c_str());
    xtez::writeLines("focus.txt", {std::to_string(total + 1)});
  }
}

void XtezTimerActivity::onEnter() {
  Activity::onEnter();
  durationMs = static_cast<uint32_t>(minutes) * 60000u;
  requestUpdate(true);
}

void XtezTimerActivity::loop() {
  if (mappedInput.wasReleased(Btn::Back)) {
    finish();
    return;
  }
  const bool hold = mappedInput.wasReleased(Btn::Confirm) && mappedInput.getHeldTime() >= kHoldMs;
  const bool tap = mappedInput.wasReleased(Btn::Confirm) && !hold;
  if (hold) {
    running = false;
    done = false;
    elapsedMs = 0;
    laps.clear();
    if (mode == Mode::Focus) onBreak = false;
    durationMs = static_cast<uint32_t>(onBreak ? 5 : minutes) * 60000u;
    lastDrawSecond = UINT32_MAX;
    requestUpdate();
    return;
  }
  if (tap) {
    if (done) {
      done = false;
      elapsedMs = 0;
      if (mode == Mode::Focus) {
        onBreak = !onBreak;
        durationMs = static_cast<uint32_t>(onBreak ? 5 : minutes) * 60000u;
      }
      running = true;
      startedAt = millis();
    } else if (running) {
      elapsedMs = current();
      running = false;
    } else {
      startedAt = millis();
      running = true;
    }
    requestUpdate();
    return;
  }
  const bool idle = !running && elapsedMs == 0 && !done;
  if (mode != Mode::Stopwatch && idle && (mappedInput.wasPressed(Btn::Up) || mappedInput.wasPressed(Btn::Right))) {
    minutes = std::min(180, minutes + (minutes >= 30 ? 5 : 1));
    durationMs = static_cast<uint32_t>(minutes) * 60000u;
    requestUpdate();
    return;
  }
  if (mode != Mode::Stopwatch && idle && (mappedInput.wasPressed(Btn::Down) || mappedInput.wasPressed(Btn::Left))) {
    minutes = std::max(1, minutes - (minutes > 30 ? 5 : 1));
    durationMs = static_cast<uint32_t>(minutes) * 60000u;
    requestUpdate();
    return;
  }
  if (mode == Mode::Stopwatch && running && (mappedInput.wasPressed(Btn::Down) || mappedInput.wasPressed(Btn::Right))) {
    if (laps.size() < 8) laps.push_back(current());
    requestUpdate();
    return;
  }
  if (running) {
    if (mode != Mode::Stopwatch && current() >= durationMs) {
      elapsedMs = durationMs;
      complete();
      requestUpdate();
      return;
    }
    const uint32_t sec = current() / 1000;
    if (sec != lastDrawSecond) {
      lastDrawSecond = sec;
      requestUpdate();
    }
  }
}

void XtezTimerActivity::render(RenderLock&&) {
  const char* title = mode == Mode::Focus ? (onBreak ? "Focus - Break" : "Focus") : (mode == Mode::Countdown ? "Timer" : "Stopwatch");
  const Rect c = xtez::beginPage(renderer, title);
  const uint32_t ms = mode == Mode::Stopwatch ? current() : (durationMs > current() ? durationMs - current() : 0);
  const uint32_t totalSec = (mode == Mode::Stopwatch ? ms : ms + 999) / 1000;
  char t[16];
  if (totalSec >= 3600) {
    snprintf(t, sizeof(t), "%lu:%02lu:%02lu", static_cast<unsigned long>(totalSec / 3600),
             static_cast<unsigned long>(totalSec / 60 % 60), static_cast<unsigned long>(totalSec % 60));
  } else {
    snprintf(t, sizeof(t), "%02lu:%02lu", static_cast<unsigned long>(totalSec / 60),
             static_cast<unsigned long>(totalSec % 60));
  }
  const int cx = renderer.getScreenWidth() / 2;
  int y = c.y + 70;
  drawSegText(renderer, cx, y, totalSec >= 3600 ? 52 : 72, 130, t);
  y += 170;

  // Progress bar for countdowns.
  if (mode != Mode::Stopwatch && durationMs) {
    const int bw = c.width - 80;
    const int bx = c.x + 40;
    renderer.drawRect(bx, y, bw, 18, 2, true);
    const int filled = static_cast<int>(static_cast<uint64_t>(bw - 8) * std::min(current(), durationMs) / durationMs);
    renderer.fillRect(bx + 4, y + 4, filled, 10, true);
    y += 44;
  }

  const char* state = done ? (mode == Mode::Focus ? (onBreak ? "Break over" : "Focus block complete") : "Time is up")
                           : (running ? "Running" : (current() ? "Paused" : "Ready"));
  renderer.drawCenteredText(UI_12_FONT_ID, y, state, true, EpdFontFamily::BOLD);
  y += renderer.getLineHeight(UI_12_FONT_ID) + 10;

  const int lh = renderer.getLineHeight(SMALL_FONT_ID) + 4;
  if (mode == Mode::Focus) {
    const auto l = xtez::readLines("focus.txt");
    const std::string s = "Focus blocks completed: " + (l.empty() ? std::string("0") : l[0]);
    renderer.drawCenteredText(UI_10_FONT_ID, y, s.c_str());
    y += lh + 10;
  }
  if (mode == Mode::Stopwatch) {
    for (size_t i = 0; i < laps.size(); ++i) {
      const uint32_t s = laps[i] / 1000;
      char b[40];
      snprintf(b, sizeof(b), "Lap %u    %02lu:%02lu.%lu", static_cast<unsigned>(i + 1),
               static_cast<unsigned long>(s / 60), static_cast<unsigned long>(s % 60),
               static_cast<unsigned long>(laps[i] % 1000 / 100));
      renderer.drawCenteredText(UI_10_FONT_ID, y, b);
      y += renderer.getLineHeight(UI_10_FONT_ID) + 4;
    }
  }
  const bool idle = !running && elapsedMs == 0 && !done;
  y = c.y + c.height - 3 * lh;
  if (mode != Mode::Stopwatch && idle) {
    renderer.drawCenteredText(SMALL_FONT_ID, y, "Up / Down: change minutes");
  } else if (mode == Mode::Stopwatch && running) {
    renderer.drawCenteredText(SMALL_FONT_ID, y, "Down: record a lap");
  }
  renderer.drawCenteredText(SMALL_FONT_ID, y + lh, "Confirm: start / pause    Hold Confirm: reset");
  xtez::drawHints(renderer, mappedInput, "Back", running ? "Pause" : (done ? "Next" : "Start"), "-", "+");
  xtez::present(renderer, !running);
}

// ===== Habits =====================================================================
// habits.txt: first line "day N" (N = day number, -1 without clock), then "bits|name".

void XtezHabitsActivity::load() {
  habits.clear();
  const auto l = xtez::readLines("habits.txt");
  storedDay = -1;
  for (const auto& line : l) {
    if (line.rfind("day ", 0) == 0) {
      storedDay = atoi(line.c_str() + 4);
      continue;
    }
    const size_t bar = line.find('|');
    Habit h;
    if (bar != std::string::npos && bar <= 3) {
      h.history = static_cast<uint8_t>(atoi(line.substr(0, bar).c_str()));
      h.name = line.substr(bar + 1);
    } else {
      h.name = line;  // hand-written line from the SD card
    }
    if (!h.name.empty()) habits.push_back(h);
  }
  if (habits.empty()) {
    habits = {{"Read 20 minutes", 0}, {"Move / exercise", 0}, {"No phone first hour", 0}, {"Drink water", 0}};
  }
  const int today = xtez::todayNumber();
  if (today >= 0) {
    if (storedDay >= 0 && today > storedDay) shiftDays(today - storedDay);
    storedDay = today;
  }
}

void XtezHabitsActivity::save() const {
  std::vector<std::string> out;
  out.push_back("day " + std::to_string(storedDay));
  for (const auto& h : habits) out.push_back(std::to_string(h.history) + "|" + h.name);
  xtez::writeLines("habits.txt", out);
}

void XtezHabitsActivity::shiftDays(const int days) {
  for (auto& h : habits) h.history = days >= 7 ? 0 : static_cast<uint8_t>((h.history << days) & 0x7F);
}

void XtezHabitsActivity::onEnter() {
  Activity::onEnter();
  load();
  save();
  selected = 0;
  requestUpdate(true);
}

void XtezHabitsActivity::loop() {
  const bool manualDays = xtez::todayNumber() < 0;
  const int n = static_cast<int>(habits.size()) + (manualDays ? 1 : 0);
  if (mappedInput.wasReleased(Btn::Back)) {
    finish();
    return;
  }
  if (xtez::prevPressed(mappedInput)) {
    selected = (selected + n - 1) % n;
  } else if (xtez::nextPressed(mappedInput)) {
    selected = (selected + 1) % n;
  } else if (mappedInput.wasReleased(Btn::Confirm)) {
    if (selected < static_cast<int>(habits.size())) {
      habits[selected].history ^= 1;
    } else {
      shiftDays(1);  // "Start a new day" without a clock
    }
    save();
  } else {
    return;
  }
  requestUpdate();
}

void XtezHabitsActivity::render(RenderLock&&) {
  const Rect c = xtez::beginPage(renderer, "Habits");
  const int x = c.x + 12;
  const int w = c.width - 24;
  int y = c.y + 4;
  const int dot = 22;
  const int dotsW = 7 * dot + 6 * 8;
  renderer.drawText(SMALL_FONT_ID, x + w - dotsW - 8, y, "6 days ago  ->  today");
  y += renderer.getLineHeight(SMALL_FONT_ID) + 8;
  const int rowH = 82;
  for (int i = 0; i < static_cast<int>(habits.size()); ++i) {
    const bool sel = i == selected;
    if (sel) renderer.fillRoundedRect(x, y, w, rowH - 8, 8, Color::Black);
    const auto& h = habits[i];
    renderer.drawText(UI_12_FONT_ID, x + 14, y + 8,
                      xtez::fit(renderer, UI_12_FONT_ID, h.name, w - 28, EpdFontFamily::BOLD).c_str(), !sel,
                      EpdFontFamily::BOLD);
    int streak = 0;
    while (streak < 7 && (h.history >> streak) & 1) ++streak;
    const std::string sub = (h.history & 1 ? "Done today" : "Not yet today") +
                            (streak > 1 ? "  -  " + std::to_string(streak) + " day streak" : std::string());
    renderer.drawText(SMALL_FONT_ID, x + 14, y + 12 + renderer.getLineHeight(UI_12_FONT_ID), sub.c_str(), !sel);
    // 7-day history, oldest on the left.
    for (int d = 0; d < 7; ++d) {
      const int bit = 6 - d;
      const int dx = x + w - 8 - dotsW + d * (dot + 8);
      const int dy = y + rowH - 8 - dot - 10;
      if ((h.history >> bit) & 1) {
        renderer.fillRect(dx, dy, dot, dot, !sel);
      } else {
        renderer.drawRect(dx, dy, dot, dot, 2, !sel);
      }
    }
    y += rowH;
  }
  if (xtez::todayNumber() < 0) {
    xtez::drawRow(renderer, x, y + 4, w, 60, "Start a new day", "Date not set (Tools > Sync time) - advance by hand",
                  selected == static_cast<int>(habits.size()));
    y += 70;
  }
  renderer.drawText(SMALL_FONT_ID, x + 4, std::min(y + 10, c.y + c.height - 20),
                    "Edit the list in /.xtez/habits.txt on the SD card.");
  xtez::drawHints(renderer, mappedInput, "Back", "Toggle", "Up", "Down");
  xtez::present(renderer);
}

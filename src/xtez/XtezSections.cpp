#include <HalStorage.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>

#include "XtezApps.h"
#include "XtezCommon.h"
#include "fontIds.h"

using xtez::Btn;

// ===== Today =====================================================================

namespace {
bool isDone(const std::string& p) { return p.rfind("[x]", 0) == 0 || p.rfind("[X]", 0) == 0; }
std::string bodyOf(const std::string& p) {
  if (p.size() >= 3 && p[0] == '[' && p[2] == ']') return p.size() > 4 ? p.substr(4) : std::string();
  return p;
}
}  // namespace

std::string XtezTodayActivity::summary() {
  const auto p = xtez::readLines("priorities.txt");
  const int done = static_cast<int>(std::count_if(p.begin(), p.end(), isDone));
  std::string s = xtez::todayLabel();
  const std::string counts =
      p.empty() ? "No priorities set" : std::to_string(done) + " of " + std::to_string(p.size()) + " priorities";
  return s.empty() ? counts : s + "  -  " + counts;
}

void XtezTodayActivity::save() const { xtez::writeLines("priorities.txt", priorities); }

void XtezTodayActivity::onEnter() {
  Activity::onEnter();
  priorities = xtez::readLines("priorities.txt");
  for (auto& p : priorities) {
    if (!(p.size() >= 3 && p[0] == '[' && p[2] == ']')) p = "[ ] " + p;
  }
  agenda = xtez::readLines("agenda.txt");
  if (priorities.empty() && agenda.empty() && !Storage.exists("/.xtez/priorities.txt")) {
    // First run: seed an example the user can edit on the SD card.
    priorities = {"[ ] Read 20 pages", "[ ] Plan tomorrow", "[ ] Walk outside"};
    agenda = {"09:00  Example meeting", "12:30  Lunch"};
    save();
    xtez::writeLines("agenda.txt", agenda);
  }
  selected = 0;
  requestUpdate(true);
}

void XtezTodayActivity::loop() {
  const int n = static_cast<int>(priorities.size());
  if (mappedInput.wasReleased(Btn::Back)) {
    finish();
    return;
  }
  if (n == 0) return;
  if (xtez::prevPressed(mappedInput)) {
    selected = (selected + n - 1) % n;
    requestUpdate();
  } else if (xtez::nextPressed(mappedInput)) {
    selected = (selected + 1) % n;
    requestUpdate();
  } else if (mappedInput.wasReleased(Btn::Confirm)) {
    auto& p = priorities[selected];
    p = (isDone(p) ? "[ ] " : "[x] ") + bodyOf(p);
    save();
    requestUpdate();
  }
}

void XtezTodayActivity::render(RenderLock&&) {
  const Rect c = xtez::beginPage(renderer, "Today");
  const int x = c.x + 16;
  const int w = c.width - 32;
  int y = c.y + 4;

  const std::string date = xtez::todayLabel();
  const std::string clock = xtez::clockLabel();
  renderer.drawText(NOTOSANS_18_FONT_ID, x, y, date.empty() ? "Today" : date.c_str(), true, EpdFontFamily::BOLD);
  y += renderer.getLineHeight(NOTOSANS_18_FONT_ID) + 2;
  renderer.drawText(SMALL_FONT_ID, x, y,
                    clock.empty() ? "Date not set - use Tools > Sync time" : ("Now " + clock).c_str());
  y += renderer.getLineHeight(SMALL_FONT_ID) + 18;

  renderer.drawText(SMALL_FONT_ID, x, y, "PRIORITIES", true, EpdFontFamily::BOLD);
  y += renderer.getLineHeight(SMALL_FONT_ID) + 6;
  const int rowH = renderer.getLineHeight(UI_12_FONT_ID) + 18;
  if (priorities.empty()) {
    renderer.drawText(UI_10_FONT_ID, x, y, "Add lines to /.xtez/priorities.txt");
    y += rowH;
  }
  for (int i = 0; i < static_cast<int>(priorities.size()) && i < 6; ++i) {
    const bool sel = i == selected;
    if (sel) renderer.fillRoundedRect(x - 8, y - 4, w + 16, rowH - 4, 8, Color::Black);
    const int box = 22;
    const int by = y + (rowH - 8 - box) / 2;
    renderer.drawRect(x + 4, by, box, box, 2, !sel);
    if (isDone(priorities[i])) renderer.fillRect(x + 9, by + 5, box - 10, box - 10, !sel);
    renderer.drawText(UI_12_FONT_ID, x + box + 20, y + 4,
                      xtez::fit(renderer, UI_12_FONT_ID, bodyOf(priorities[i]), w - box - 24).c_str(), !sel);
    if (isDone(priorities[i]) && !sel) {
      const int tw = std::min(w - box - 24, renderer.getTextWidth(UI_12_FONT_ID, bodyOf(priorities[i]).c_str()));
      const int mid = y + 4 + renderer.getLineHeight(UI_12_FONT_ID) / 2;
      renderer.drawLine(x + box + 20, mid, x + box + 20 + tw, mid, true);
    }
    y += rowH;
  }

  y += 14;
  renderer.drawText(SMALL_FONT_ID, x, y, "AGENDA", true, EpdFontFamily::BOLD);
  y += renderer.getLineHeight(SMALL_FONT_ID) + 6;
  if (agenda.empty()) {
    renderer.drawText(UI_10_FONT_ID, x, y, "Nothing scheduled");
  }
  const int aH = renderer.getLineHeight(UI_10_FONT_ID) + 10;
  for (const auto& a : agenda) {
    if (y + aH > c.y + c.height) break;
    renderer.drawText(UI_10_FONT_ID, x, y, xtez::fit(renderer, UI_10_FONT_ID, a, w).c_str());
    y += aH;
  }
  xtez::drawHints(renderer, mappedInput, "Back", "Check", "Up", "Down");
  xtez::present(renderer);
}

// ===== About =====================================================================

void XtezAboutActivity::onEnter() {
  Activity::onEnter();
  requestUpdate(true);
}

void XtezAboutActivity::loop() {
  if (mappedInput.wasReleased(Btn::Back) || mappedInput.wasReleased(Btn::Confirm)) finish();
}

void XtezAboutActivity::render(RenderLock&&) {
  const Rect c = xtez::beginPage(renderer, "About");
  const int x = c.x + 16;
  int y = c.y + 8;
  renderer.drawText(NOTOSANS_18_FONT_ID, x, y, xtez::kVersion, true, EpdFontFamily::BOLD);
  y += renderer.getLineHeight(NOTOSANS_18_FONT_ID) + 4;
  renderer.drawText(UI_10_FONT_ID, x, y, "Read better. Fewer distractions.");
  y += renderer.getLineHeight(UI_10_FONT_ID) + 24;
  const char* lines[] = {
      "Your data lives on the SD card in /.xtez:",
      "  priorities.txt   one task per line",
      "  agenda.txt       today's schedule",
      "  habits.txt       one habit per line",
      "  words.txt        extra 5-letter words",
      "",
      "Notes: put .txt or .md files in /notes.",
      "",
      "Built on CrossPoint Reader (MIT).",
      "Puzzle ideas from Biscuit (MIT);",
      "companion design after Flowe OS (MIT).",
  };
  const int lh = renderer.getLineHeight(SMALL_FONT_ID) + 4;
  for (const char* l : lines) {
    renderer.drawText(SMALL_FONT_ID, x, y, l);
    y += lh;
  }
  xtez::drawHints(renderer, mappedInput, "Back", "", "", "");
  xtez::present(renderer);
}

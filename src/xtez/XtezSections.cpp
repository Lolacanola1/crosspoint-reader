#include <HalStorage.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>

#include "XtezApps.h"
#include "XtezCommon.h"
#include "fontIds.h"

using xtez::Btn;

// ===== Inbox =====================================================================
// inbox.txt: one notification per line, "App|Title|Message" (newest last).
// mode.txt: 0 Connected, 1 Essential, 2 Reading, 3 Offline.

namespace {
constexpr const char* kModeNames[] = {"Connected", "Essential", "Reading", "Offline"};
constexpr const char* kModeHelp[] = {
    "All approved apps alert you.",
    "Calls, messages and reminders only.",
    "Alerts collect silently while you read.",
    "Radio off. Nothing interrupts.",
};

void splitNotification(const std::string& line, std::string& app, std::string& title, std::string& body) {
  const size_t a = line.find('|');
  const size_t b = a == std::string::npos ? std::string::npos : line.find('|', a + 1);
  if (a == std::string::npos) {
    app.clear();
    title = line;
    body.clear();
    return;
  }
  app = line.substr(0, a);
  if (b == std::string::npos) {
    title = line.substr(a + 1);
    body.clear();
  } else {
    title = line.substr(a + 1, b - a - 1);
    body = line.substr(b + 1);
  }
}
}  // namespace

const char* XtezInboxActivity::modeName(const int mode) { return kModeNames[std::clamp(mode, 0, 3)]; }

int XtezInboxActivity::loadMode() {
  const std::string s = xtez::readText("mode.txt");
  if (s.empty() || s[0] < '0' || s[0] > '3') return 1;
  return s[0] - '0';
}

int XtezInboxActivity::unreadCount() { return static_cast<int>(xtez::readLines("inbox.txt").size()); }

void XtezInboxActivity::onEnter() {
  Activity::onEnter();
  items = xtez::readLines("inbox.txt");
  std::reverse(items.begin(), items.end());  // newest first
  if (items.size() > 40) items.resize(40);
  mode = loadMode();
  selected = 0;
  requestUpdate(true);
}

void XtezInboxActivity::loop() {
  const int n = 1 + static_cast<int>(items.size()) + (items.empty() ? 0 : 1);
  if (mappedInput.wasReleased(Btn::Back)) {
    finish();
    return;
  }
  if (xtez::prevPressed(mappedInput)) {
    selected = (selected + n - 1) % n;
    requestUpdate();
  } else if (xtez::nextPressed(mappedInput)) {
    selected = (selected + 1) % n;
    requestUpdate();
  } else if (mappedInput.wasReleased(Btn::Confirm)) {
    if (selected == 0) {
      mode = (mode + 1) % 4;
      xtez::writeText("mode.txt", std::to_string(mode));
    } else if (selected == n - 1 && !items.empty()) {
      items.clear();
      xtez::writeText("inbox.txt", "");
      selected = 0;
    }
    requestUpdate();
  }
}

void XtezInboxActivity::render(RenderLock&&) {
  const Rect c = xtez::beginPage(renderer, "Inbox");
  const int x = c.x + 8;
  const int w = c.width - 16;
  int y = c.y;

  xtez::drawRow(renderer, x, y, w, 70, std::string("Mode: ") + kModeNames[mode], kModeHelp[mode], selected == 0);
  y += 78;

  const int lineH = renderer.getLineHeight(SMALL_FONT_ID);
  if (items.empty()) {
    y += 30;
    renderer.drawCenteredText(UI_12_FONT_ID, y, "No notifications", true, EpdFontFamily::BOLD);
    y += renderer.getLineHeight(UI_12_FONT_ID) + 12;
    renderer.drawCenteredText(SMALL_FONT_ID, y, "iPhone alerts appear here once XT-EZ Link");
    renderer.drawCenteredText(SMALL_FONT_ID, y + lineH, "is paired (Connected release, 0.3).");
    renderer.drawCenteredText(SMALL_FONT_ID, y + 3 * lineH, "Offline test: put App|Title|Message lines");
    renderer.drawCenteredText(SMALL_FONT_ID, y + 4 * lineH, "in /.xtez/inbox.txt on the SD card.");
  } else {
    const int rowH = 84;
    const int n = static_cast<int>(items.size()) + 1;  // + clear row
    const int perPage = std::max(1, (c.y + c.height - y) / rowH);
    const int sel = std::max(0, selected - 1);
    const int first = (sel / perPage) * perPage;
    for (int i = first; i < n && i < first + perPage; ++i) {
      const bool isSel = selected == i + 1;
      const int ry = y + (i - first) * rowH;
      if (i == n - 1) {
        xtez::drawRow(renderer, x, ry, w, 56, "Clear all", "", isSel);
        continue;
      }
      std::string app, title, body;
      splitNotification(items[i], app, title, body);
      if (isSel) renderer.fillRoundedRect(x, ry, w, rowH - 6, 8, Color::Black);
      const bool ink = !isSel;
      renderer.drawText(SMALL_FONT_ID, x + 16, ry + 6, xtez::fit(renderer, SMALL_FONT_ID, app, w - 32).c_str(), ink,
                        EpdFontFamily::BOLD);
      renderer.drawText(UI_10_FONT_ID, x + 16, ry + 6 + lineH,
                        xtez::fit(renderer, UI_10_FONT_ID, title, w - 32, EpdFontFamily::BOLD).c_str(), ink,
                        EpdFontFamily::BOLD);
      renderer.drawText(SMALL_FONT_ID, x + 16, ry + 8 + lineH + renderer.getLineHeight(UI_10_FONT_ID),
                        xtez::fit(renderer, SMALL_FONT_ID, body, w - 32).c_str(), ink);
      if (!isSel) renderer.drawLine(x + 16, ry + rowH - 4, x + w - 16, ry + rowH - 4, true);
    }
  }
  xtez::drawHints(renderer, mappedInput, "Back", selected == 0 ? "Mode" : "Select", "Up", "Down");
  xtez::present(renderer);
}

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
                    clock.empty() ? "Clock not set - sync time in Settings > Clock" : ("Now " + clock).c_str());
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
  renderer.drawText(UI_10_FONT_ID, x, y, "Read better. Stay connected. Fewer distractions.");
  y += renderer.getLineHeight(UI_10_FONT_ID) + 24;
  const char* lines[] = {
      "Your data lives on the SD card in /.xtez:",
      "  priorities.txt   one task per line",
      "  agenda.txt       today's schedule",
      "  habits.txt       one habit per line",
      "  inbox.txt        App|Title|Message",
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

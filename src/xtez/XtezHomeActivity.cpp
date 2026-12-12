#include "XtezHomeActivity.h"

#include <algorithm>

#include "RecentBooksStore.h"
#include "XtezApps.h"
#include "XtezCommon.h"
#include "XtezIcons.h"
#include "fontIds.h"

using xtez::Btn;

namespace {
template <typename T, typename... Args>
std::function<void()> pushOf(GfxRenderer& r, MappedInputManager& m, Args... args) {
  return [&r, &m, args...] { activityManager.pushActivity(std::make_unique<T>(r, m, args...)); };
}
}  // namespace

// ---- Generic menu -------------------------------------------------------------

void XtezMenuActivity::onEnter() {
  Activity::onEnter();
  refreshEntries();
  selected = std::clamp(selected, 0, std::max(0, static_cast<int>(entries.size()) - 1));
  requestUpdate(true);
}

void XtezMenuActivity::tickCommon() {
  if (isRoot) {
    // Keep the header clock current: a quiet fast update once a minute.
    static int lastMinute = -1;
    struct tm now {};
    if (xtez::localNow(now) && now.tm_min != lastMinute) {
      const bool first = lastMinute < 0;
      lastMinute = now.tm_min;
      if (!first) {
        xtez::presentQuietly();
        requestUpdate();
      }
    }
  }
  if (refreshOnReturn) {
    // Back from a sub-screen: subtitles may have changed there.
    refreshOnReturn = false;
    {
      RenderLock lock(*this);
      refreshEntries();
    }
    requestUpdate();
  }
}

void XtezMenuActivity::loop() {
  tickCommon();
  const int n = static_cast<int>(entries.size());
  if (n == 0) return;
  if (xtez::prevPressed(mappedInput)) {
    selected = (selected + n - 1) % n;
    requestUpdate();
  } else if (xtez::nextPressed(mappedInput)) {
    selected = (selected + 1) % n;
    requestUpdate();
  } else if (mappedInput.wasReleased(Btn::Confirm)) {
    if (entries[selected].open) {
      refreshOnReturn = true;
      entries[selected].open();
    }
  } else if (!isRoot && mappedInput.wasReleased(Btn::Back)) {
    finish();
  }
}

void XtezMenuActivity::render(RenderLock&&) {
  const Rect c = xtez::beginPage(renderer, titleText.c_str());
  const int n = static_cast<int>(entries.size());
  const int rowH = std::min(100, std::max(64, c.height / std::max(1, n)));
  const int perPage = std::max(1, c.height / rowH);
  const int first = (selected / perPage) * perPage;
  for (int i = first; i < n && i < first + perPage; ++i) {
    xtez::drawRow(renderer, c.x + 8, c.y + (i - first) * rowH, c.width - 16, rowH - 6, entries[i].title,
                  entries[i].subtitle, i == selected);
  }
  xtez::drawHints(renderer, mappedInput, isRoot ? "" : "Back", "Open", "Up", "Down");
  xtez::present(renderer);
}

// ---- Home -------------------------------------------------------------------------

namespace {
// 1-bit icon (row-major, MSB first, 1 = ink) drawn in black or white.
void drawMono(const GfxRenderer& r, const uint8_t* bits, const int x, const int y, const int size, const bool black) {
  const int rowBytes = (size + 7) / 8;
  for (int row = 0; row < size; ++row) {
    for (int col = 0; col < size; ++col) {
      if (bits[row * rowBytes + (col >> 3)] & (0x80 >> (col & 7))) r.drawPixel(x + col, y + row, black);
    }
  }
}

void drawCenteredIn(const GfxRenderer& r, const int fontId, const int x, const int w, const int y,
                    const std::string& text, const bool black, const EpdFontFamily::Style style) {
  const std::string t = xtez::fit(r, fontId, text, w - 16, style);
  const int tw = r.getTextWidth(fontId, t.c_str(), style);
  r.drawText(fontId, x + (w - tw) / 2, y, t.c_str(), black, style);
}

std::string prioritiesLine() {
  const auto p = xtez::readLines("priorities.txt");
  if (p.empty()) return "Plan your day";
  int done = 0;
  for (const auto& s : p)
    if (s.rfind("[x]", 0) == 0 || s.rfind("[X]", 0) == 0) ++done;
  return std::to_string(done) + " of " + std::to_string(p.size()) + " priorities";
}
}  // namespace

XtezHomeActivity::XtezHomeActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : XtezMenuActivity("XtezHome", renderer, mappedInput, "XT-EZ") {
  isRoot = true;
}

void XtezHomeActivity::refreshEntries() {
  auto& r = renderer;
  auto& m = mappedInput;
  heroDate = xtez::todayLabel();
  if (heroDate.empty()) heroDate = "Welcome";
  const auto& books = RECENT_BOOKS.getBooks();
  heroLine = books.empty() ? std::string("Open Read to pick a book")
                           : "Continue: " + (books[0].title.empty() ? books[0].path : books[0].title);
  if (xtez::todayLabel().empty()) heroLine = "Set the date: Settings > Sync time";

  entries = {
      {"Read", "Library and books",
       [] { activityManager.goHome(HomeMenuItem::LIBRARY); }, xtez::kIconRead},
      {"Today", prioritiesLine(), pushOf<XtezTodayActivity>(r, m), xtez::kIconToday},
      {"Tools", "Measure, focus, more", pushOf<XtezToolsActivity>(r, m), xtez::kIconTools},
      {"Play", "Daily Word, Sudoku", pushOf<XtezPlayActivity>(r, m), xtez::kIconPlay},
      {"Photo", "From your iPhone", pushOf<XtezPhotoDropActivity>(r, m), xtez::kIconPhoto},
      {"Settings", "Sleep, fonts, clock", pushOf<XtezSettingsActivity>(r, m), xtez::kIconSettings},
  };
}

void XtezHomeActivity::loop() {
  tickCommon();
  const int n = static_cast<int>(entries.size());
  if (n == 0) return;
  int next = selected;
  // Front Left/Right step through the tiles; the side buttons move a row.
  if (mappedInput.wasPressed(Btn::Up)) {
    next = (selected + n - 2) % n;
  } else if (mappedInput.wasPressed(Btn::Down)) {
    next = (selected + 2) % n;
  } else if (mappedInput.wasPressed(Btn::Left)) {
    next = (selected + n - 1) % n;
  } else if (mappedInput.wasPressed(Btn::Right)) {
    next = (selected + 1) % n;
  } else if (mappedInput.wasReleased(Btn::Confirm)) {
    if (entries[selected].open) {
      refreshOnReturn = true;
      entries[selected].open();
    }
    return;
  }
  if (next != selected) {
    selected = next;
    requestUpdate();
  }
}

void XtezHomeActivity::render(RenderLock&&) {
  const Rect c = xtez::beginPage(renderer, titleText.c_str());
  constexpr int kGap = 12;
  constexpr int kHeroH = 96;
  const int side = c.x + 8;
  const int width = c.width - 16;

  // Date card.
  renderer.drawRoundedRect(side, c.y, width, kHeroH, 2, 12, true);
  renderer.drawText(NOTOSANS_18_FONT_ID, side + 18, c.y + 14,
                    xtez::fit(renderer, NOTOSANS_18_FONT_ID, heroDate, width - 36, EpdFontFamily::BOLD).c_str(), true,
                    EpdFontFamily::BOLD);
  renderer.drawText(SMALL_FONT_ID, side + 18, c.y + 58,
                    xtez::fit(renderer, SMALL_FONT_ID, heroLine, width - 36).c_str());

  // Tile grid.
  const int top = c.y + kHeroH + kGap;
  const int tileW = (width - kGap) / 2;
  const int tileH = (c.y + c.height - top - 2 * kGap) / 3;
  const int labelH = renderer.getLineHeight(UI_12_FONT_ID);
  const int iconY = std::max(10, (tileH - xtez::kIconSize - labelH - renderer.getLineHeight(SMALL_FONT_ID) - 8) / 2);
  for (int i = 0; i < static_cast<int>(entries.size()) && i < 6; ++i) {
    const int x = side + (i % 2) * (tileW + kGap);
    const int y = top + (i / 2) * (tileH + kGap);
    const bool sel = i == selected;
    if (sel) {
      renderer.fillRoundedRect(x, y, tileW, tileH, 14, Color::Black);
    } else {
      renderer.drawRoundedRect(x, y, tileW, tileH, 2, 14, true);
    }
    const Entry& e = entries[i];
    const int iy = y + iconY;
    if (e.icon) drawMono(renderer, e.icon, x + (tileW - xtez::kIconSize) / 2, iy, xtez::kIconSize, !sel);
    const int ly = iy + xtez::kIconSize + 6;
    drawCenteredIn(renderer, UI_12_FONT_ID, x, tileW, ly, e.title, !sel, EpdFontFamily::BOLD);
    drawCenteredIn(renderer, SMALL_FONT_ID, x, tileW, ly + labelH + 2, e.subtitle, !sel, EpdFontFamily::REGULAR);
  }
  xtez::drawHints(renderer, mappedInput, "", "Open", "Left", "Right");
  xtez::present(renderer);
}

// ---- Tools ------------------------------------------------------------------------

XtezToolsActivity::XtezToolsActivity(GfxRenderer& r, MappedInputManager& m)
    : XtezMenuActivity("XtezTools", r, m, "Tools") {
  using TM = XtezTimerActivity::Mode;
  entries = {
      {"Measure", "Feet, inches and fractions to 1/16\"", pushOf<XtezCalcActivity>(r, m, true)},
      {"Focus", "25-minute focus blocks with breaks", pushOf<XtezTimerActivity>(r, m, TM::Focus)},
      {"Habits", "Daily checklist with 7-day history", pushOf<XtezHabitsActivity>(r, m)},
      {"Calculator", "Arithmetic and percentages", pushOf<XtezCalcActivity>(r, m, false)},
      {"Convert", "Length, area, weight, temperature", pushOf<XtezConvertActivity>(r, m)},
      {"Timer", "Countdown for a task", pushOf<XtezTimerActivity>(r, m, TM::Countdown)},
      {"Stopwatch", "Elapsed time and laps", pushOf<XtezTimerActivity>(r, m, TM::Stopwatch)},
      {"Notes", "Text and Markdown files in /notes", [] { activityManager.goToFileBrowser("/notes"); }},
      {"Sync time", "Set the date and clock over Wi-Fi", pushOf<XtezTimeSyncActivity>(r, m)},
      {"About XT-EZ", "Version, storage paths, credits", pushOf<XtezAboutActivity>(r, m)},
  };
}

// ---- Play -------------------------------------------------------------------------

XtezPlayActivity::XtezPlayActivity(GfxRenderer& r, MappedInputManager& m)
    : XtezMenuActivity("XtezPlay", r, m, "Play") {}

void XtezPlayActivity::refreshEntries() {
  auto& r = renderer;
  auto& m = mappedInput;
  entries = {
      {"Daily Word", XtezWordActivity::summary(), pushOf<XtezWordActivity>(r, m)},
      {"Sudoku", "Easy, medium and hard; progress saved", pushOf<XtezSudokuActivity>(r, m)},
      {"Minesweeper", "10 x 14 field, 22 mines", pushOf<XtezMinesActivity>(r, m)},
      {"2048", "Slide and merge tiles", pushOf<Xtez2048Activity>(r, m)},
  };
}

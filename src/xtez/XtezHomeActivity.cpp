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
  const auto& books = RECENT_BOOKS.getBooks();
  heroLine = books.empty() ? std::string() : (books[0].title.empty() ? books[0].path : books[0].title);

  // Subtitles use '\n' for the second line on the book cover.
  std::string today = prioritiesLine();
  const size_t sp = today.find(' ', today.find(' ', today.find(' ') + 1) + 1);  // after "2 of 4"
  if (sp != std::string::npos) today[sp] = '\n';
  entries = {
      {"Read", "Library\nand books", [] { activityManager.goHome(HomeMenuItem::LIBRARY); }, xtez::kIconRead},
      {"Today", today, pushOf<XtezTodayActivity>(r, m), xtez::kIconToday},
      {"Tools", "Measure,\nfocus, more", pushOf<XtezToolsActivity>(r, m), xtez::kIconTools},
      {"Play", "Word, Sudoku\nand more", pushOf<XtezPlayActivity>(r, m), xtez::kIconPlay},
      {"Photo", "From your\niPhone", pushOf<XtezPhotoDropActivity>(r, m), xtez::kIconPhoto},
      {"Settings", "Sleep, fonts,\nclock", pushOf<XtezSettingsActivity>(r, m), xtez::kIconSettings},
  };
}

void XtezHomeActivity::loop() {
  tickCommon();
  const int n = static_cast<int>(entries.size());
  if (n == 0) return;
  int next = selected;
  // Front Left/Right step along the shelves; the side buttons change shelf.
  if (mappedInput.wasPressed(Btn::Up)) {
    next = (selected + n - kPerShelf) % n;
  } else if (mappedInput.wasPressed(Btn::Down)) {
    next = (selected + kPerShelf) % n;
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

namespace {
// A book standing face-out: hinge line and head/tail bands at the spine,
// a label plate with the title, the icon, and a two-line blurb.
void drawBook(const GfxRenderer& r, const int x, const int y, const int w, const int h, const XtezMenuActivity::Entry& e,
              const bool sel) {
  const bool ink = !sel;
  if (sel) {
    r.fillRoundedRect(x, y, w, h, 6, Color::Black);
  } else {
    r.fillRoundedRect(x, y, w, h, 6, Color::White);
    r.drawRoundedRect(x, y, w, h, 3, 6, true);
  }
  r.drawLine(x + 12, y + 3, x + 12, y + h - 4, 2, ink);
  r.drawLine(x + 3, y + 16, x + 11, y + 16, 2, ink);
  r.drawLine(x + 3, y + h - 17, x + 11, y + h - 17, 2, ink);

  const int coverX = x + 14;
  const int coverW = w - 14;
  const int lh = r.getLineHeight(UI_12_FONT_ID);
  const int plateY = y + 20;
  const int plateH = lh + 14;
  r.drawRoundedRect(coverX + 6, plateY, coverW - 14, plateH, 2, 4, ink);
  drawCenteredIn(r, UI_12_FONT_ID, coverX, coverW - 2, plateY + (plateH - lh) / 2, e.title, ink, EpdFontFamily::BOLD);

  const int iconY = plateY + plateH + std::max(8, (h - plateH - 20 - xtez::kIconSize - 52) / 3);
  if (e.icon) drawMono(r, e.icon, coverX + (coverW - xtez::kIconSize) / 2, iconY, xtez::kIconSize, ink);

  const int sh = r.getLineHeight(SMALL_FONT_ID);
  int ty = iconY + xtez::kIconSize + 10;
  size_t start = 0;
  for (int line = 0; line < 2 && start <= e.subtitle.size() && ty + sh < y + h - 6; ++line) {
    const size_t nl = e.subtitle.find('\n', start);
    const std::string part = e.subtitle.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
    drawCenteredIn(r, SMALL_FONT_ID, coverX, coverW - 2, ty, part, ink, EpdFontFamily::REGULAR);
    ty += sh;
    if (nl == std::string::npos) break;
    start = nl + 1;
  }
}
}  // namespace

void XtezHomeActivity::render(RenderLock&&) {
  // The full date is the page title; the clock and battery sit above it.
  const Rect c = xtez::beginPage(renderer, heroDate.empty() ? "XT-EZ" : heroDate.c_str());
  const int side = c.x + 4;
  const int width = c.width - 8;

  // Continue reading.
  int y = c.y - 4;
  if (heroDate.empty()) {
    renderer.drawText(SMALL_FONT_ID, side + 8, y, "Date not set - Settings > Sync time");
  } else {
    renderer.drawText(SMALL_FONT_ID, side + 8, y, heroLine.empty() ? "Your library" : "Continue reading");
  }
  y += renderer.getLineHeight(SMALL_FONT_ID);
  const std::string book = heroLine.empty() ? std::string("Open Read to pick a book") : heroLine;
  renderer.drawText(UI_12_FONT_ID, side + 8, y,
                    xtez::fit(renderer, UI_12_FONT_ID, book, width - 16, EpdFontFamily::BOLD).c_str(), true,
                    EpdFontFamily::BOLD);
  y += renderer.getLineHeight(UI_12_FONT_ID) + 8;

  // The bookcase: an outer frame and one plank per shelf.
  const int caseTop = y;
  const int caseBottom = c.y + c.height;
  const int shelves = (static_cast<int>(entries.size()) + kPerShelf - 1) / kPerShelf;
  renderer.drawRect(side, caseTop, width, caseBottom - caseTop, 3, true);
  const int shelfH = (caseBottom - caseTop) / std::max(1, shelves);
  constexpr int kPlank = 10;
  constexpr int kGap = 12;
  const int bookW = (width - 28 - (kPerShelf - 1) * kGap) / kPerShelf;
  static constexpr int kHeightTrim[] = {0, 10, 4, 8, 0, 12};  // books of slightly different heights
  for (int s = 0; s < shelves; ++s) {
    const int plankBottom = caseTop + (s + 1) * shelfH - 2;
    const int plankTop = plankBottom - kPlank;
    renderer.fillRect(side, plankTop, width, kPlank, true);
    for (int k = 0; k < kPerShelf; ++k) {
      const int i = s * kPerShelf + k;
      if (i >= static_cast<int>(entries.size())) break;
      const bool sel = i == selected;
      int h = shelfH - 34 - kHeightTrim[i % 6];
      int top = plankTop - h;
      if (sel) top = std::max(caseTop + (s * shelfH) + 6, top - 12);  // pulled up off the shelf
      const int x = side + 14 + k * (bookW + kGap);
      drawBook(renderer, x, top, bookW, plankTop - top, entries[i], sel);
    }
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

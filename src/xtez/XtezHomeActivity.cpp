#include "XtezHomeActivity.h"

#include <algorithm>

#include "RecentBooksStore.h"
#include "XtezApps.h"
#include "XtezCommon.h"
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

void XtezMenuActivity::loop() {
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

XtezHomeActivity::XtezHomeActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : XtezMenuActivity("XtezHome", renderer, mappedInput, "XT-EZ") {
  isRoot = true;
}

void XtezHomeActivity::refreshEntries() {
  auto& r = renderer;
  auto& m = mappedInput;
  entries.clear();

  std::string readSub = "Library, books and transfers";
  const auto& books = RECENT_BOOKS.getBooks();
  if (!books.empty()) readSub = "Continue: " + (books[0].title.empty() ? books[0].path : books[0].title);
  entries.push_back({"Read", readSub, [] { activityManager.goHome(HomeMenuItem::LIBRARY); }});

  const int unread = XtezInboxActivity::unreadCount();
  std::string inboxSub = unread == 0 ? "Nothing new" : std::to_string(unread) + " notifications";
  inboxSub += std::string("  -  ") + XtezInboxActivity::modeName(XtezInboxActivity::loadMode());
  entries.push_back({"Inbox", inboxSub, pushOf<XtezInboxActivity>(r, m)});

  entries.push_back({"Today", XtezTodayActivity::summary(), pushOf<XtezTodayActivity>(r, m)});
  entries.push_back({"Tools", "Measure, convert, focus, habits", pushOf<XtezToolsActivity>(r, m)});
  entries.push_back({"Play", XtezWordActivity::summary(), pushOf<XtezPlayActivity>(r, m)});
  entries.push_back({"Settings", "Sleep background, fonts, time, all settings", pushOf<XtezSettingsActivity>(r, m)});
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
      {"iPhone alerts (test)", "Pair over Bluetooth and test notifications", pushOf<XtezLinkActivity>(r, m)},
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

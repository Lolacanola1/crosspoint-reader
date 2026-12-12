#pragma once
// XT-EZ shared helpers: page chrome, refresh pacing, small SD-backed files.
// Every XT-EZ screen is a plain Activity that draws with GfxRenderer, so the
// reader's FreeInkUI stack is untouched.

#include <GfxRenderer.h>
#include <HalDisplay.h>

#include <ctime>
#include <string>
#include <vector>

#include "MappedInputManager.h"
#include "components/themes/BaseTheme.h"

namespace xtez {

constexpr const char* kDir = "/.xtez";
constexpr const char* kVersion = "XT-EZ 0.9.1-test";

using Btn = MappedInputManager::Button;

// Draws the status header (title, clock, battery) and returns the content rect
// below it, clear of the front button-hint strip.
Rect beginPage(const GfxRenderer& renderer, const char* title);

// Front button hints in physical order: Back, Confirm, Left, Right.
void drawHints(GfxRenderer& renderer, const MappedInputManager& input, const char* back, const char* confirm,
               const char* prev, const char* next);

// Fast refresh with clean refreshes on screen changes and at intervals set by
// the Screen cleaning level, to clear e-ink ghosting.
void present(const GfxRenderer& renderer, bool forceClean = false);
// The next present() is a clock tick: fast, and not counted toward a clean.
void presentQuietly();

// Screen cleaning level (Settings > Screen cleaning), stored in /.xtez/clean.txt.
constexpr int kCleanStandard = 0;
constexpr int kCleanStrong = 1;
constexpr int kCleanMaximum = 2;
int cleanLevel();
void setCleanLevel(int level);
const char* cleanLevelName(int level);

// Previous / next for vertical lists (side rocker and front arrows both work).
bool prevPressed(const MappedInputManager& input);
bool nextPressed(const MappedInputManager& input);

// SD-card text files under /.xtez. Missing files read as "".
std::string readText(const char* name);
bool writeText(const char* name, const std::string& text);
std::vector<std::string> readLines(const char* name);
bool writeLines(const char* name, const std::vector<std::string>& lines);

// Force the next present() to do a clean refresh (call when arriving from a
// non-XT-EZ screen such as the reader).
void markNewScreen();

// Local wall time from the RTC, or on the X4 from the Wi-Fi-synced system
// clock. False until the time has been set once.
bool localNow(struct tm& out);

// Days since 1970-01-01 in local time, or -1 when the device has no clock.
int todayNumber();
// "Thursday, December 11" or "" without a clock.
std::string todayLabel();
// "9:41" style clock, or "" without a clock.
std::string clockLabel();

// Truncate to fit width with an ellipsis.
std::string fit(const GfxRenderer& renderer, int fontId, const std::string& text, int maxWidth,
                EpdFontFamily::Style style = EpdFontFamily::REGULAR);

// Selected rows are drawn inverted: black fill, white text.
void drawRow(const GfxRenderer& renderer, int x, int y, int w, int h, const std::string& title,
             const std::string& subtitle, bool selected);

}  // namespace xtez

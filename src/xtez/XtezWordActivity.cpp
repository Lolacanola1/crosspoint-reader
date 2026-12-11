#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "XtezApps.h"
#include "XtezCommon.h"
#include "XtezWordList.h"
#include "fontIds.h"

using xtez::Btn;

namespace {
constexpr int kWordCount = (sizeof(kXtezWords) - 1) / 6;
static_assert((sizeof(kXtezWords) - 1) % 6 == 0, "word list entries must be 5 letters + space");
// Day 0 of the daily puzzle: 2026-01-01.
constexpr int kEpochDay = 20454;

// Keyboard: 10 + 9 + 9 keys. Row 2 starts with DEL (key '<') and ends with ENTER ('>').
constexpr const char* kKeyRows[3] = {"QWERTYUIOP", "ASDFGHJKL", "<ZXCVBNM>"};
constexpr int kRowStart[3] = {0, 10, 19};
constexpr int kRowLen[3] = {10, 9, 9};
constexpr int kKeyCount = 28;

char keyAt(const int idx) {
  for (int r = 2; r >= 0; --r)
    if (idx >= kRowStart[r]) return kKeyRows[r][idx - kRowStart[r]];
  return 'Q';
}
int rowOf(const int idx) { return idx >= 19 ? 2 : (idx >= 10 ? 1 : 0); }

// Stats line: played wins streak best lastWonPuzzle
struct Stats {
  int played = 0, wins = 0, streak = 0, best = 0, lastWon = -10;
};
Stats parseStats(const std::string& s) {
  Stats st;
  sscanf(s.c_str(), "%d %d %d %d %d", &st.played, &st.wins, &st.streak, &st.best, &st.lastWon);
  return st;
}
std::string formatStats(const Stats& st) {
  char b[64];
  snprintf(b, sizeof(b), "%d %d %d %d %d", st.played, st.wins, st.streak, st.best, st.lastWon);
  return b;
}

int currentPuzzle(const std::vector<std::string>& saved) {
  const int day = xtez::todayNumber();
  if (day >= 0) return std::max(0, day - kEpochDay);
  // No clock: the saved puzzle stays current until it is finished and advanced.
  return saved.empty() ? 0 : atoi(saved[0].c_str());
}

void answerFor(const int puzzle, char out[6]) {
  // 389 is coprime with the list length, so consecutive days spread across the list.
  const int idx = static_cast<int>((static_cast<long long>(puzzle) * 389 + 17) % kWordCount);
  for (int i = 0; i < 5; ++i) out[i] = static_cast<char>(kXtezWords[idx * 6 + i] - 'a' + 'A');
  out[5] = 0;
}

bool inBuiltInList(const std::string& w) {
  for (int i = 0; i < kWordCount; ++i) {
    bool same = true;
    for (int j = 0; j < 5 && same; ++j) same = (kXtezWords[i * 6 + j] - 'a' + 'A') == w[j];
    if (same) return true;
  }
  return false;
}
}  // namespace

std::string XtezWordActivity::summary() {
  const auto saved = xtez::readLines("word.txt");
  const int puzzle = currentPuzzle(saved);
  std::string s = "Daily Word #" + std::to_string(puzzle + 1);
  if (!saved.empty() && atoi(saved[0].c_str()) == puzzle && saved.size() >= 3) {
    const Stats st = parseStats(saved[1]);
    if (st.lastWon == puzzle) return s + " - solved";
    if (saved.size() - 2 >= 6) return s + " - try again tomorrow";
    return s + " - " + std::to_string(saved.size() - 2) + " of 6 guesses";
  }
  return s + " - ready";
}

void XtezWordActivity::load() {
  const auto saved = xtez::readLines("word.txt");
  puzzleNumber = currentPuzzle(saved);
  answerFor(puzzleNumber, answer);
  for (auto& g : guesses) g.clear();
  row = 0;
  current.clear();
  finished = won = false;
  letterState.fill(0);
  if (!saved.empty() && atoi(saved[0].c_str()) == puzzleNumber) {
    for (size_t i = 2; i < saved.size() && row < kRows; ++i) {
      if (saved[i].size() != kLen) continue;
      guesses[row++] = saved[i];
    }
  }
  for (int r = 0; r < row; ++r) {
    uint8_t res[kLen];
    score(guesses[r], res);
    for (int i = 0; i < kLen; ++i) {
      auto& st = letterState[guesses[r][i] - 'A'];
      st = std::max(st, res[i]);
    }
    if (guesses[r] == answer) finished = won = true;
  }
  if (row >= kRows) finished = true;
}

void XtezWordActivity::save() const {
  auto saved = xtez::readLines("word.txt");
  std::vector<std::string> out;
  out.push_back(std::to_string(puzzleNumber));
  out.push_back(saved.size() >= 2 ? saved[1] : formatStats(Stats{}));
  for (int r = 0; r < row; ++r) out.push_back(guesses[r]);
  xtez::writeLines("word.txt", out);
}

void XtezWordActivity::recordResult() {
  auto saved = xtez::readLines("word.txt");
  Stats st = saved.size() >= 2 ? parseStats(saved[1]) : Stats{};
  st.played++;
  if (won) {
    st.wins++;
    st.streak = (st.lastWon == puzzleNumber - 1) ? st.streak + 1 : 1;
    st.best = std::max(st.best, st.streak);
    st.lastWon = puzzleNumber;
  } else {
    st.streak = 0;
  }
  if (saved.size() < 2) saved.resize(2);
  saved[0] = std::to_string(puzzleNumber);
  saved[1] = formatStats(st);
  xtez::writeLines("word.txt", saved);
  save();
}

void XtezWordActivity::score(const std::string& guess, uint8_t out[kLen]) const {
  int counts[26] = {};
  for (int i = 0; i < kLen; ++i) {
    out[i] = 1;
    if (guess[i] == answer[i]) {
      out[i] = 3;
    } else {
      counts[answer[i] - 'A']++;
    }
  }
  for (int i = 0; i < kLen; ++i) {
    if (out[i] == 3) continue;
    int& c = counts[guess[i] - 'A'];
    if (c > 0) {
      out[i] = 2;
      --c;
    }
  }
}

void XtezWordActivity::submit() {
  if (static_cast<int>(current.size()) != kLen) {
    message = "Five letters needed";
    return;
  }
  // Strict checking only when the user supplied a dictionary on the SD card.
  const auto extra = xtez::readLines("words.txt");
  if (!extra.empty() && !inBuiltInList(current)) {
    std::string lower = current;
    for (auto& ch : lower) ch = static_cast<char>(ch - 'A' + 'a');
    const bool found = std::any_of(extra.begin(), extra.end(), [&](std::string w) {
      for (auto& ch : w) ch = static_cast<char>(tolower(static_cast<unsigned char>(ch)));
      return w == lower;
    });
    if (!found) {
      message = "Not in word list";
      return;
    }
  }
  guesses[row] = current;
  uint8_t res[kLen];
  score(current, res);
  for (int i = 0; i < kLen; ++i) {
    auto& st = letterState[current[i] - 'A'];
    st = std::max(st, res[i]);
  }
  ++row;
  current.clear();
  message.clear();
  if (guesses[row - 1] == answer) {
    finished = won = true;
    static const char* praise[] = {"Genius", "Magnificent", "Impressive", "Splendid", "Great", "Phew"};
    message = praise[row - 1];
    recordResult();
  } else if (row >= kRows) {
    finished = true;
    message = std::string("The word was ") + answer;
    recordResult();
  } else {
    save();
  }
}

void XtezWordActivity::pressKey(const int key) {
  const char k = keyAt(key);
  if (k == '<') {
    if (!current.empty()) current.pop_back();
  } else if (k == '>') {
    submit();
  } else if (static_cast<int>(current.size()) < kLen) {
    current.push_back(k);
    message.clear();
  }
}

void XtezWordActivity::onEnter() {
  Activity::onEnter();
  load();
  keyIndex = 0;
  message = finished ? (won ? "Solved - come back tomorrow" : std::string("The word was ") + answer) : "";
  requestUpdate(true);
}

void XtezWordActivity::loop() {
  if (mappedInput.wasReleased(Btn::Back)) {
    if (!finished && !current.empty()) {
      current.pop_back();
      requestUpdate();
    } else {
      finish();
    }
    return;
  }
  if (finished) {
    // Without a clock, Confirm moves on to the next puzzle.
    if (mappedInput.wasReleased(Btn::Confirm) && xtez::todayNumber() < 0) {
      puzzleNumber++;
      auto saved = xtez::readLines("word.txt");
      if (saved.empty()) saved.push_back("0");
      saved.resize(2, formatStats(Stats{}));
      saved[0] = std::to_string(puzzleNumber);
      xtez::writeLines("word.txt", saved);
      onEnter();
    }
    return;
  }
  const int r = rowOf(keyIndex);
  const int col = keyIndex - kRowStart[r];
  if (mappedInput.wasPressed(Btn::Left)) {
    keyIndex = kRowStart[r] + (col + kRowLen[r] - 1) % kRowLen[r];
    requestUpdate();
  } else if (mappedInput.wasPressed(Btn::Right)) {
    keyIndex = kRowStart[r] + (col + 1) % kRowLen[r];
    requestUpdate();
  } else if (mappedInput.wasPressed(Btn::Up) || mappedInput.wasPressed(Btn::Down)) {
    const int nr = mappedInput.wasPressed(Btn::Up) ? (r + 2) % 3 : (r + 1) % 3;
    keyIndex = kRowStart[nr] + std::min(col, kRowLen[nr] - 1);
    requestUpdate();
  } else if (mappedInput.wasReleased(Btn::Confirm)) {
    pressKey(keyIndex);
    requestUpdate();
  }
}

void XtezWordActivity::render(RenderLock&&) {
  const std::string title = "Daily Word #" + std::to_string(puzzleNumber + 1);
  const Rect c = xtez::beginPage(renderer, title.c_str());
  const int screenW = renderer.getScreenWidth();

  // Guess grid.
  const int cell = 58;
  const int gap = 8;
  const int gridW = kLen * cell + (kLen - 1) * gap;
  const int gx = (screenW - gridW) / 2;
  int y = c.y + 2;
  const int letterFont = NOTOSANS_18_FONT_ID;
  const int lh = renderer.getLineHeight(letterFont);
  for (int r = 0; r < kRows; ++r) {
    uint8_t res[kLen] = {0, 0, 0, 0, 0};
    const bool scored = r < row;
    if (scored) score(guesses[r], res);
    const std::string& text = scored ? guesses[r] : (r == row ? current : std::string());
    for (int i = 0; i < kLen; ++i) {
      const int x = gx + i * (cell + gap);
      bool white = false;
      if (res[i] == 3) {
        renderer.fillRect(x, y, cell, cell, true);
        white = true;
      } else if (res[i] == 2) {
        renderer.fillRectDither(x, y, cell, cell, Color::LightGray);
        renderer.drawRect(x, y, cell, cell, 3, true);
      } else {
        const bool active = r == row && i == static_cast<int>(current.size()) && !finished;
        renderer.drawRect(x, y, cell, cell, active ? 3 : (i < static_cast<int>(text.size()) ? 2 : 1), true);
      }
      if (i < static_cast<int>(text.size())) {
        const char s[2] = {text[i], 0};
        const int tw = renderer.getTextWidth(letterFont, s, EpdFontFamily::BOLD);
        renderer.drawText(letterFont, x + (cell - tw) / 2, y + (cell - lh) / 2, s, !white, EpdFontFamily::BOLD);
      }
      if (res[i] == 1) {
        // Absent letters get a small corner mark so the row reads without color.
        renderer.drawLine(x + cell - 14, y + cell - 6, x + cell - 6, y + cell - 14, 2, true);
      }
    }
    y += cell + gap;
  }

  // Message line.
  y += 2;
  if (!message.empty()) renderer.drawCenteredText(UI_10_FONT_ID, y, message.c_str(), true, EpdFontFamily::BOLD);
  y += renderer.getLineHeight(UI_10_FONT_ID) + 8;

  // Keyboard.
  const int keyGap = 4;
  const int keyH = 52;
  const int keyW = (c.width - 16 - 9 * keyGap) / 10;
  for (int r = 0; r < 3; ++r) {
    int rowW = 0;
    for (int i = 0; i < kRowLen[r]; ++i) {
      const char k = kKeyRows[r][i];
      rowW += (k == '<' || k == '>') ? keyW * 3 / 2 : keyW;
      if (i) rowW += keyGap;
    }
    int x = (screenW - rowW) / 2;
    for (int i = 0; i < kRowLen[r]; ++i) {
      const char k = kKeyRows[r][i];
      const int w = (k == '<' || k == '>') ? keyW * 3 / 2 : keyW;
      const bool sel = (kRowStart[r] + i) == keyIndex && !finished;
      const uint8_t st = (k >= 'A' && k <= 'Z') ? letterState[k - 'A'] : 0;
      bool ink = true;
      if (st == 3) {
        renderer.fillRoundedRect(x, y, w, keyH, 6, Color::Black);
        ink = false;
      } else if (st == 2) {
        renderer.fillRoundedRect(x, y, w, keyH, 6, Color::LightGray);
      }
      if (sel) {
        renderer.drawRoundedRect(x - 3, y - 3, w + 6, keyH + 6, 3, 8, true);
      } else if (st == 0 || st == 2) {
        renderer.drawRoundedRect(x, y, w, keyH, 1, 6, true);
      }
      const char* label = k == '<' ? "DEL" : (k == '>' ? "ENTER" : nullptr);
      char s[2] = {k, 0};
      const char* text = label ? label : s;
      const int font = label ? SMALL_FONT_ID : UI_12_FONT_ID;
      const int tw = renderer.getTextWidth(font, text, EpdFontFamily::BOLD);
      const int th = renderer.getLineHeight(font);
      if (st == 1) {
        // Ruled-out letter: light text substitute, drawn small and crossed.
        renderer.drawText(SMALL_FONT_ID, x + (w - renderer.getTextWidth(SMALL_FONT_ID, text)) / 2,
                          y + (keyH - renderer.getLineHeight(SMALL_FONT_ID)) / 2, text);
        renderer.drawLine(x + 6, y + keyH - 8, x + w - 6, y + 8, 1, true);
      } else {
        renderer.drawText(font, x + (w - tw) / 2, y + (keyH - th) / 2, text, ink, EpdFontFamily::BOLD);
      }
      x += w + keyGap;
    }
    y += keyH + 8;
  }

  if (finished) {
    const auto saved = xtez::readLines("word.txt");
    const Stats st = saved.size() >= 2 ? parseStats(saved[1]) : Stats{};
    char b[96];
    snprintf(b, sizeof(b), "Played %d   Won %d%%   Streak %d   Best %d", st.played,
             st.played ? st.wins * 100 / st.played : 0, st.streak, st.best);
    renderer.drawCenteredText(SMALL_FONT_ID, y, b);
  }
  const bool canAdvance = finished && xtez::todayNumber() < 0;
  xtez::drawHints(renderer, mappedInput, finished || current.empty() ? "Back" : "Delete",
                  finished ? (canAdvance ? "Next" : "") : "Type", "Left", "Right");
  xtez::present(renderer, row == 0 && current.empty());
}

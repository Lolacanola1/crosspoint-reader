#include <Arduino.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "XtezApps.h"
#include "XtezCommon.h"
#include "fontIds.h"

using xtez::Btn;

namespace {
constexpr unsigned long kHoldMs = 600;

bool longConfirm(const MappedInputManager& in) {
  return in.wasReleased(Btn::Confirm) && in.getHeldTime() >= kHoldMs;
}
bool shortConfirm(const MappedInputManager& in) {
  return in.wasReleased(Btn::Confirm) && in.getHeldTime() < kHoldMs;
}

void drawCenteredIn(const GfxRenderer& r, int font, int x, int y, int w, int h, const char* s, bool black,
                    EpdFontFamily::Style style = EpdFontFamily::REGULAR) {
  const int tw = r.getTextWidth(font, s, style);
  r.drawText(font, x + (w - tw) / 2, y + (h - r.getLineHeight(font)) / 2, s, black, style);
}

// ---- Sudoku helpers ----
bool sudokuOk(const uint8_t* g, int idx, int v) {
  const int r = idx / 9, c = idx % 9;
  for (int i = 0; i < 9; ++i) {
    if (g[r * 9 + i] == v || g[i * 9 + c] == v) return false;
  }
  const int br = (r / 3) * 3, bc = (c / 3) * 3;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      if (g[(br + i) * 9 + bc + j] == v) return false;
  return true;
}

bool sudokuFill(uint8_t* g) {
  for (int idx = 0; idx < 81; ++idx) {
    if (g[idx]) continue;
    uint8_t order[9] = {1, 2, 3, 4, 5, 6, 7, 8, 9};
    for (int i = 8; i > 0; --i) std::swap(order[i], order[random(i + 1)]);
    for (uint8_t v : order) {
      if (!sudokuOk(g, idx, v)) continue;
      g[idx] = v;
      if (sudokuFill(g)) return true;
      g[idx] = 0;
    }
    return false;
  }
  return true;
}

// Count solutions up to `limit`.
int sudokuCount(uint8_t* g, int limit) {
  int idx = -1;
  for (int i = 0; i < 81; ++i)
    if (!g[i]) {
      idx = i;
      break;
    }
  if (idx < 0) return 1;
  int total = 0;
  for (int v = 1; v <= 9 && total < limit; ++v) {
    if (!sudokuOk(g, idx, v)) continue;
    g[idx] = static_cast<uint8_t>(v);
    total += sudokuCount(g, limit - total);
    g[idx] = 0;
  }
  return total;
}

constexpr const char* kDiffNames[] = {"Easy", "Medium", "Hard"};
constexpr int kClues[] = {40, 32, 27};
}  // namespace

// ===== Sudoku =====================================================================

void XtezSudokuActivity::newGame() {
  uint8_t g[81] = {};
  sudokuFill(g);
  std::copy(g, g + 81, solution.begin());
  int order[81];
  for (int i = 0; i < 81; ++i) order[i] = i;
  for (int i = 80; i > 0; --i) std::swap(order[i], order[random(i + 1)]);
  int clues = 81;
  for (int k = 0; k < 81 && clues > kClues[difficulty]; ++k) {
    const int idx = order[k];
    const uint8_t keep = g[idx];
    g[idx] = 0;
    uint8_t tmp[81];
    std::copy(g, g + 81, tmp);
    if (sudokuCount(tmp, 2) != 1) {
      g[idx] = keep;
    } else {
      --clues;
    }
  }
  for (int i = 0; i < 81; ++i) {
    cells[i] = g[i];
    given[i] = g[i] != 0;
  }
  cursor = 0;
  while (cursor < 80 && given[cursor]) ++cursor;
  solved = false;
  save();
}

void XtezSudokuActivity::save() const {
  std::string a, b, m;
  for (int i = 0; i < 81; ++i) {
    a += static_cast<char>('0' + cells[i]);
    b += static_cast<char>('0' + solution[i]);
    m += given[i] ? '1' : '0';
  }
  xtez::writeLines("sudoku.txt", {std::to_string(difficulty), a, b, m});
}

void XtezSudokuActivity::load() {
  const auto l = xtez::readLines("sudoku.txt");
  if (l.size() < 4 || l[1].size() != 81 || l[2].size() != 81 || l[3].size() != 81) {
    difficulty = 0;
    newGame();
    return;
  }
  difficulty = std::clamp(atoi(l[0].c_str()), 0, 2);
  for (int i = 0; i < 81; ++i) {
    cells[i] = static_cast<uint8_t>(l[1][i] - '0');
    solution[i] = static_cast<uint8_t>(l[2][i] - '0');
    given[i] = l[3][i] == '1';
  }
  solved = std::equal(cells.begin(), cells.end(), solution.begin());
}

bool XtezSudokuActivity::conflicts(const int idx) const {
  const uint8_t v = cells[idx];
  if (!v) return false;
  const int r = idx / 9, c = idx % 9;
  for (int i = 0; i < 81; ++i) {
    if (i == idx || cells[i] != v) continue;
    const int ri = i / 9, ci = i % 9;
    if (ri == r || ci == c || (ri / 3 == r / 3 && ci / 3 == c / 3)) return true;
  }
  return false;
}

void XtezSudokuActivity::onEnter() {
  Activity::onEnter();
  load();
  requestUpdate(true);
}

void XtezSudokuActivity::loop() {
  if (mappedInput.wasReleased(Btn::Back)) {
    save();
    finish();
    return;
  }
  if (longConfirm(mappedInput) || (solved && shortConfirm(mappedInput))) {
    if (solved) difficulty = (difficulty + 1) % 3;
    else difficulty = (difficulty + 1) % 3;
    newGame();
    requestUpdate();
    return;
  }
  const int r = cursor / 9, c = cursor % 9;
  if (mappedInput.wasPressed(Btn::Left)) {
    cursor = r * 9 + (c + 8) % 9;
  } else if (mappedInput.wasPressed(Btn::Right)) {
    cursor = r * 9 + (c + 1) % 9;
  } else if (mappedInput.wasPressed(Btn::Up)) {
    cursor = ((r + 8) % 9) * 9 + c;
  } else if (mappedInput.wasPressed(Btn::Down)) {
    cursor = ((r + 1) % 9) * 9 + c;
  } else if (shortConfirm(mappedInput) && !given[cursor] && !solved) {
    cells[cursor] = static_cast<uint8_t>((cells[cursor] + 1) % 10);
    solved = std::equal(cells.begin(), cells.end(), solution.begin());
    save();
  } else {
    return;
  }
  requestUpdate();
}

void XtezSudokuActivity::render(RenderLock&&) {
  const std::string title = std::string("Sudoku - ") + kDiffNames[difficulty];
  const Rect c = xtez::beginPage(renderer, title.c_str());
  const int cell = 48;
  const int size = cell * 9;
  const int x0 = (renderer.getScreenWidth() - size) / 2;
  const int y0 = c.y + 10;
  for (int i = 0; i < 81; ++i) {
    const int x = x0 + (i % 9) * cell;
    const int y = y0 + (i / 9) * cell;
    const bool sel = i == cursor;
    if (sel) renderer.fillRect(x + 2, y + 2, cell - 3, cell - 3, true);
    if (cells[i]) {
      const char s[2] = {static_cast<char>('0' + cells[i]), 0};
      drawCenteredIn(renderer, given[i] ? UI_12_FONT_ID : NOTOSANS_16_FONT_ID, x, y, cell, cell, s, !sel,
                     given[i] ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR);
      if (!given[i] && conflicts(i)) renderer.drawLine(x + 10, y + cell - 7, x + cell - 10, y + cell - 7, 2, !sel);
    }
  }
  for (int k = 0; k <= 9; ++k) {
    const int w = (k % 3 == 0) ? 3 : 1;
    renderer.drawLine(x0 + k * cell, y0, x0 + k * cell, y0 + size, w, true);
    renderer.drawLine(x0, y0 + k * cell, x0 + size, y0 + k * cell, w, true);
  }
  int y = y0 + size + 18;
  int filled = 0;
  for (auto v : cells) filled += v != 0;
  if (solved) {
    renderer.drawCenteredText(UI_12_FONT_ID, y, "Solved!", true, EpdFontFamily::BOLD);
    y += renderer.getLineHeight(UI_12_FONT_ID) + 4;
    renderer.drawCenteredText(SMALL_FONT_ID, y, "Press Confirm for a new puzzle.");
  } else {
    char b[64];
    snprintf(b, sizeof(b), "%d of 81 filled", filled);
    renderer.drawCenteredText(UI_10_FONT_ID, y, b);
    y += renderer.getLineHeight(UI_10_FONT_ID) + 4;
    renderer.drawCenteredText(SMALL_FONT_ID, y, "Confirm: cycle 1-9   Hold Confirm: new puzzle");
    y += renderer.getLineHeight(SMALL_FONT_ID) + 2;
    renderer.drawCenteredText(SMALL_FONT_ID, y, "Underlined numbers clash with another cell.");
  }
  xtez::drawHints(renderer, mappedInput, "Back", solved ? "New" : "Number", "Left", "Right");
  xtez::present(renderer);
}

// ===== Minesweeper ================================================================

namespace {
constexpr uint8_t MINE = 1, OPEN = 2, FLAG = 4;
}

void XtezMinesActivity::reset() {
  board.fill(0);
  started = lost = won = false;
  cursor = (kRowsN / 2) * kCols + kCols / 2;
}

void XtezMinesActivity::placeMines(const int safe) {
  const int sr = safe / kCols, sc = safe % kCols;
  int placed = 0;
  while (placed < kMines) {
    const int idx = random(kCols * kRowsN);
    const int r = idx / kCols, c = idx % kCols;
    if (abs(r - sr) <= 1 && abs(c - sc) <= 1) continue;
    if (board[idx] & MINE) continue;
    board[idx] |= MINE;
    ++placed;
  }
  for (int i = 0; i < kCols * kRowsN; ++i) {
    int n = 0;
    const int r = i / kCols, c = i % kCols;
    for (int dr = -1; dr <= 1; ++dr)
      for (int dc = -1; dc <= 1; ++dc) {
        const int rr = r + dr, cc = c + dc;
        if ((dr || dc) && rr >= 0 && rr < kRowsN && cc >= 0 && cc < kCols && (board[rr * kCols + cc] & MINE)) ++n;
      }
    board[i] = static_cast<uint8_t>((board[i] & 0x0F) | (n << 4));
  }
  started = true;
}

void XtezMinesActivity::open(const int start) {
  if (board[start] & (OPEN | FLAG)) return;
  if (board[start] & MINE) {
    lost = true;
    for (auto& b : board)
      if (b & MINE) b |= OPEN;
    return;
  }
  std::vector<int> stack{start};
  while (!stack.empty()) {
    const int i = stack.back();
    stack.pop_back();
    if (board[i] & (OPEN | FLAG)) continue;
    board[i] |= OPEN;
    if ((board[i] >> 4) != 0) continue;
    const int r = i / kCols, c = i % kCols;
    for (int dr = -1; dr <= 1; ++dr)
      for (int dc = -1; dc <= 1; ++dc) {
        const int rr = r + dr, cc = c + dc;
        if (rr >= 0 && rr < kRowsN && cc >= 0 && cc < kCols && !(board[rr * kCols + cc] & OPEN))
          stack.push_back(rr * kCols + cc);
      }
  }
}

void XtezMinesActivity::checkWin() {
  for (auto b : board)
    if (!(b & MINE) && !(b & OPEN)) return;
  won = true;
}

void XtezMinesActivity::onEnter() {
  Activity::onEnter();
  reset();
  requestUpdate(true);
}

void XtezMinesActivity::loop() {
  if (mappedInput.wasReleased(Btn::Back)) {
    finish();
    return;
  }
  if (lost || won) {
    if (mappedInput.wasReleased(Btn::Confirm)) {
      reset();
      requestUpdate();
    }
    return;
  }
  const int r = cursor / kCols, c = cursor % kCols;
  if (mappedInput.wasPressed(Btn::Left)) {
    cursor = r * kCols + (c + kCols - 1) % kCols;
  } else if (mappedInput.wasPressed(Btn::Right)) {
    cursor = r * kCols + (c + 1) % kCols;
  } else if (mappedInput.wasPressed(Btn::Up)) {
    cursor = ((r + kRowsN - 1) % kRowsN) * kCols + c;
  } else if (mappedInput.wasPressed(Btn::Down)) {
    cursor = ((r + 1) % kRowsN) * kCols + c;
  } else if (longConfirm(mappedInput)) {
    if (!(board[cursor] & OPEN)) board[cursor] ^= FLAG;
  } else if (shortConfirm(mappedInput)) {
    if (!started) placeMines(cursor);
    open(cursor);
    if (!lost) checkWin();
  } else {
    return;
  }
  requestUpdate();
}

void XtezMinesActivity::render(RenderLock&&) {
  int flags = 0;
  for (auto b : board) flags += (b & FLAG) ? 1 : 0;
  char title[40];
  snprintf(title, sizeof(title), "Minesweeper  %d left", kMines - flags);
  const Rect c = xtez::beginPage(renderer, title);
  const int cell = 44;
  const int x0 = (renderer.getScreenWidth() - cell * kCols) / 2;
  const int y0 = c.y + 4;
  for (int i = 0; i < kCols * kRowsN; ++i) {
    const int x = x0 + (i % kCols) * cell;
    const int y = y0 + (i / kCols) * cell;
    const uint8_t b = board[i];
    if (!(b & OPEN)) {
      renderer.fillRectDither(x + 2, y + 2, cell - 4, cell - 4, Color::LightGray);
      if (b & FLAG) {
        const int px = x + cell / 2 - 4;
        renderer.drawLine(px, y + 10, px, y + cell - 10, 2, true);
        const int xs[3] = {px, px + 14, px};
        const int ys[3] = {y + 10, y + 16, y + 22};
        renderer.fillPolygon(xs, ys, 3, true);
      }
    } else if (b & MINE) {
      renderer.fillRect(x + 2, y + 2, cell - 4, cell - 4, true);
      renderer.fillRoundedRect(x + 13, y + 13, cell - 26, cell - 26, 9, Color::White);
    } else {
      const int n = b >> 4;
      if (n) {
        const char s[2] = {static_cast<char>('0' + n), 0};
        drawCenteredIn(renderer, UI_12_FONT_ID, x, y, cell, cell, s, true, EpdFontFamily::BOLD);
      }
    }
    renderer.drawRect(x, y, cell, cell, 1, true);
    if (i == cursor) renderer.drawRect(x + 1, y + 1, cell - 2, cell - 2, 4, true);
  }
  const int y = y0 + kRowsN * cell + 12;
  if (lost) {
    renderer.drawCenteredText(UI_12_FONT_ID, y, "Boom. Confirm to try again.", true, EpdFontFamily::BOLD);
  } else if (won) {
    renderer.drawCenteredText(UI_12_FONT_ID, y, "Cleared! Confirm for a new field.", true, EpdFontFamily::BOLD);
  } else {
    renderer.drawCenteredText(SMALL_FONT_ID, y, "Confirm: open    Hold Confirm: flag");
  }
  xtez::drawHints(renderer, mappedInput, "Back", lost || won ? "New" : "Open", "Left", "Right");
  xtez::present(renderer);
}

// ===== 2048 =======================================================================

void Xtez2048Activity::reset() {
  tiles.fill(0);
  scoreValue = 0;
  over = false;
  spawn();
  spawn();
}

void Xtez2048Activity::spawn() {
  int empty[16];
  int n = 0;
  for (int i = 0; i < 16; ++i)
    if (!tiles[i]) empty[n++] = i;
  if (!n) return;
  tiles[empty[random(n)]] = random(10) == 0 ? 4 : 2;
}

bool Xtez2048Activity::move(const int dir) {
  bool moved = false;
  for (int line = 0; line < 4; ++line) {
    int idx[4];
    for (int k = 0; k < 4; ++k) {
      switch (dir) {
        case 0: idx[k] = k * 4 + line; break;         // up
        case 1: idx[k] = line * 4 + (3 - k); break;   // right
        case 2: idx[k] = (3 - k) * 4 + line; break;   // down
        default: idx[k] = line * 4 + k; break;        // left
      }
    }
    uint16_t vals[4] = {};
    int n = 0;
    for (int k = 0; k < 4; ++k)
      if (tiles[idx[k]]) vals[n++] = tiles[idx[k]];
    uint16_t out[4] = {};
    int o = 0;
    for (int k = 0; k < n; ++k) {
      if (k + 1 < n && vals[k] == vals[k + 1]) {
        out[o++] = static_cast<uint16_t>(vals[k] * 2);
        scoreValue += vals[k] * 2;
        ++k;
      } else {
        out[o++] = vals[k];
      }
    }
    for (int k = 0; k < 4; ++k) {
      if (tiles[idx[k]] != out[k]) moved = true;
      tiles[idx[k]] = out[k];
    }
  }
  return moved;
}

bool Xtez2048Activity::canMove() const {
  for (int i = 0; i < 16; ++i) {
    if (!tiles[i]) return true;
    if (i % 4 < 3 && tiles[i] == tiles[i + 1]) return true;
    if (i < 12 && tiles[i] == tiles[i + 4]) return true;
  }
  return false;
}

void Xtez2048Activity::save() const {
  std::string t;
  for (auto v : tiles) t += std::to_string(v) + " ";
  xtez::writeLines("2048.txt", {t, std::to_string(scoreValue), std::to_string(best)});
}

void Xtez2048Activity::load() {
  const auto l = xtez::readLines("2048.txt");
  if (l.size() < 3) {
    reset();
    return;
  }
  const char* p = l[0].c_str();
  for (int i = 0; i < 16; ++i) {
    char* end = nullptr;
    tiles[i] = static_cast<uint16_t>(strtoul(p, &end, 10));
    p = end;
  }
  scoreValue = strtoul(l[1].c_str(), nullptr, 10);
  best = strtoul(l[2].c_str(), nullptr, 10);
  over = !canMove();
  if (std::all_of(tiles.begin(), tiles.end(), [](uint16_t v) { return v == 0; })) reset();
}

void Xtez2048Activity::onEnter() {
  Activity::onEnter();
  load();
  requestUpdate(true);
}

void Xtez2048Activity::loop() {
  if (mappedInput.wasReleased(Btn::Back)) {
    save();
    finish();
    return;
  }
  if (over || longConfirm(mappedInput)) {
    if (mappedInput.wasReleased(Btn::Confirm)) {
      reset();
      save();
      requestUpdate();
    }
    return;
  }
  int dir = -1;
  if (mappedInput.wasPressed(Btn::Up)) dir = 0;
  else if (mappedInput.wasPressed(Btn::Right)) dir = 1;
  else if (mappedInput.wasPressed(Btn::Down)) dir = 2;
  else if (mappedInput.wasPressed(Btn::Left)) dir = 3;
  if (dir < 0) return;
  if (move(dir)) {
    spawn();
    best = std::max(best, scoreValue);
    over = !canMove();
    save();
    requestUpdate();
  }
}

void Xtez2048Activity::render(RenderLock&&) {
  const Rect c = xtez::beginPage(renderer, "2048");
  char b[64];
  snprintf(b, sizeof(b), "Score %lu      Best %lu", static_cast<unsigned long>(scoreValue),
           static_cast<unsigned long>(best));
  renderer.drawCenteredText(UI_12_FONT_ID, c.y + 6, b, true, EpdFontFamily::BOLD);
  const int tile = 100;
  const int gap = 10;
  const int size = tile * 4 + gap * 5;
  const int x0 = (renderer.getScreenWidth() - size) / 2;
  const int y0 = c.y + 56;
  renderer.drawRoundedRect(x0, y0, size, size, 3, 12, true);
  for (int i = 0; i < 16; ++i) {
    const int x = x0 + gap + (i % 4) * (tile + gap);
    const int y = y0 + gap + (i / 4) * (tile + gap);
    const uint16_t v = tiles[i];
    if (!v) {
      renderer.drawRoundedRect(x, y, tile, tile, 1, 10, true);
      continue;
    }
    bool ink = true;
    if (v >= 128) {
      renderer.fillRoundedRect(x, y, tile, tile, 10, Color::Black);
      ink = false;
    } else if (v >= 8) {
      renderer.fillRoundedRect(x, y, tile, tile, 10, Color::LightGray);
      renderer.drawRoundedRect(x, y, tile, tile, 2, 10, true);
    } else {
      renderer.drawRoundedRect(x, y, tile, tile, 2, 10, true);
    }
    const std::string s = std::to_string(v);
    const int font = v >= 1024 ? UI_12_FONT_ID : NOTOSANS_18_FONT_ID;
    drawCenteredIn(renderer, font, x, y, tile, tile, s.c_str(), ink, EpdFontFamily::BOLD);
  }
  const int y = y0 + size + 16;
  if (over) {
    renderer.drawCenteredText(UI_12_FONT_ID, y, "No moves left. Confirm to restart.", true, EpdFontFamily::BOLD);
  } else {
    renderer.drawCenteredText(SMALL_FONT_ID, y, "Arrows slide tiles. Hold Confirm to restart.");
  }
  xtez::drawHints(renderer, mappedInput, "Back", over ? "Restart" : "", "Left", "Right");
  xtez::present(renderer);
}

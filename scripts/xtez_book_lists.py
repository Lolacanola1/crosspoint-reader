"""PlatformIO pre: script: XT-EZ's book-style lists.

FreeInkUI (the freeink-sdk submodule) draws every list on the device: the
library, the file browser, settings and menus. XT-EZ draws each row as a
book lying on a shelf -- a rounded cover with a solid spine on the left and
page edges on the right, the selected book solid black with white type --
and each section heading as a shelf.

The submodule is upstream code, so instead of forking it this script makes
small, marked edits to two headers in the checked-out tree. Every edit is
guarded by `#ifdef XTEZ_BOOK_LISTS` (set in platformio.ini), so builds
without the flag compile the original code. An anchor that is missing fails
the build rather than producing an unreviewed mix; a file that already
carries the marker is left alone, so incremental builds are unaffected.
"""

from pathlib import Path

try:
    Import("env")  # noqa: F821  (PlatformIO)
    ROOT = Path(env["PROJECT_DIR"])  # noqa: F821
except NameError:  # run by hand
    ROOT = Path(__file__).resolve().parent.parent

MARK = "XT-EZ book lists"
UI = ROOT / "freeink-sdk/libs/ui/FreeInkUI/include"

LIST_EDITS = [
    (
        "#pragma once\n",
        "#pragma once\n// " + MARK + " (scripts/xtez_book_lists.py)\n"
        "#ifdef XTEZ_BOOK_LISTS\n#define XTEZ_LIST_MARKERS 0\n#else\n#define XTEZ_LIST_MARKERS 1\n#endif\n",
    ),
    (
        """    const BoxStyle &style = styles.resolve(state);
    frame.target().fill(row, style.background, style.radius, style.corners);
    if (style.border.kind != PaintKind::None && style.borderWidth > 0) {
      frame.target().stroke(row, style.border, style.borderWidth, style.radius,
                            style.corners);
    }

    Rect content = row.inset(Insets{0, sidePad, 0, sidePad});
""",
        """    BoxStyle style = styles.resolve(state);
#ifdef XTEZ_BOOK_LISTS
    const bool xtezSel = hasState(state, StateSelected);
    style.background = Paint::solid(xtezSel ? Color::Black : Color::White);
    style.foreground = Paint::solid(xtezSel ? Color::White : Color::Black);
    style.border = Paint::solid(Color::Black);
    style.borderWidth = xtezSel ? 0 : 2;
    style.radius = 7;
    style.corners = CornersAll;
#endif
    frame.target().fill(row, style.background, style.radius, style.corners);
    if (style.border.kind != PaintKind::None && style.borderWidth > 0) {
      frame.target().stroke(row, style.border, style.borderWidth, style.radius,
                            style.corners);
    }

    Rect content = row.inset(Insets{0, sidePad, 0, sidePad});
#ifdef XTEZ_BOOK_LISTS
    {
      // Spine on the left, page edges on the right; text clear of both.
      if (xtezSel) {
        frame.target().fill(Rect{static_cast<int16_t>(row.x + 10), static_cast<int16_t>(row.y + 5), 2,
                                 static_cast<int16_t>(row.height - 10)},
                            Paint::solid(Color::White));
      } else {
        frame.target().fill(Rect{row.x, row.y, 11, row.height}, Paint::solid(Color::Black), 7,
                            CornerTopLeft | CornerBottomLeft);
      }
      for (int16_t edge : {static_cast<int16_t>(row.right() - 9), static_cast<int16_t>(row.right() - 13)}) {
        frame.target().fill(Rect{edge, static_cast<int16_t>(row.y + 6), 1, static_cast<int16_t>(row.height - 12)},
                            style.foreground);
      }
      const int16_t leftNeed = static_cast<int16_t>(row.x + 20 - content.x);
      if (leftNeed > 0) {
        content.x = static_cast<int16_t>(content.x + leftNeed);
        content.width = static_cast<int16_t>(content.width - leftNeed);
      }
      const int16_t rightEdge = static_cast<int16_t>(row.right() - 18);
      if (content.right() > rightEdge) content.width = static_cast<int16_t>(rightEdge - content.x);
    }
#endif
""",
    ),
    (
        "struct ListNav;\n",
        """#ifdef XTEZ_BOOK_LISTS
// XT-EZ: a screen can paint over a row's icon slot (the library draws each
// book's cover there). Called right after the icon, with the slot rectangle.
struct XtezIconPainter {
  void (*fn)(void *ctx, const ListItem &item, Rect slot, bool selected) = nullptr;
  void *ctx = nullptr;
};
inline XtezIconPainter &xtezIconPainter() {
  static XtezIconPainter painter;
  return painter;
}
#endif

struct ListNav;
""",
    ),
    (
        """      frame.target().bitmap(iconRect, icon, BitmapMode::Contain,
                            style.foreground);
""",
        """      frame.target().bitmap(iconRect, icon, BitmapMode::Contain,
                            style.foreground);
#ifdef XTEZ_BOOK_LISTS
      if (!partial && xtezIconPainter().fn) xtezIconPainter().fn(xtezIconPainter().ctx, item, iconRect, xtezSel);
#endif
""",
    ),
    (
        """    if (!partial && props.selectedIndex == static_cast<int16_t>(i) &&
        props.selectionMarker != SelectionMarker::None) {""",
        """    if (XTEZ_LIST_MARKERS && !partial && props.selectedIndex == static_cast<int16_t>(i) &&
        props.selectionMarker != SelectionMarker::None) {""",
    ),
    (
        """      frame.target().text(headerRow, item.sectionHeading, props.headerText);
      if (props.headerUnderline) {""",
        """      frame.target().text(headerRow, item.sectionHeading, props.headerText);
#ifdef XTEZ_BOOK_LISTS
      // The heading is a shelf: a solid plank under the letter or author.
      frame.target().fill(Rect{static_cast<int16_t>(rowArea.x + 2), static_cast<int16_t>(cursorY + headerLh + 2),
                               static_cast<int16_t>(rowArea.width - 4), 3},
                          Paint::solid(Color::Black), 1);
      if (false) {
#else
      if (props.headerUnderline) {
#endif""",
    ),
]

APP_EDITS = [
    (
        """    if (themed.rowGap < 0) {
      themed.rowGap = theme_.listRowGap;
      if (device().hasTouch && themed.rowGap < theme_.listTouchRowGap)
        themed.rowGap = theme_.listTouchRowGap;
    }
""",
        """    if (themed.rowGap < 0) {
      themed.rowGap = theme_.listRowGap;
      if (device().hasTouch && themed.rowGap < theme_.listTouchRowGap)
        themed.rowGap = theme_.listTouchRowGap;
    }
#ifdef XTEZ_BOOK_LISTS
    // XT-EZ book lists: a little air between books. (""" + MARK + """)
    if (themed.rowGap < 6)
      themed.rowGap = 6;
#endif
""",
    ),
]


def apply(path, edits):
    text = path.read_text(encoding="utf-8")
    if MARK in text:
        return False
    for old, new in edits:
        if text.count(old) != 1:
            raise SystemExit(f"xtez_book_lists: anchor not found once in {path}:\n{old[:120]}")
        text = text.replace(old, new)
    path.write_text(text, encoding="utf-8", newline="\n")
    return True


changed = [p.name for p, e in ((UI / "components/lists/list.h", LIST_EDITS), (UI / "FreeInkApp.h", APP_EDITS))
           if apply(p, e)]
if changed:
    print("xtez_book_lists: patched " + ", ".join(changed))

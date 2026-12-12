#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "activities/Activity.h"

// A vertical menu of rows. XT-EZ Home, Tools and Play all use it.
class XtezMenuActivity : public Activity {
 public:
  struct Entry {
    std::string title;
    std::string subtitle;
    std::function<void()> open;
    const uint8_t* icon = nullptr;  // home tiles only
  };

 protected:
  std::string titleText;
  std::vector<Entry> entries;
  int selected = 0;
  bool isRoot = false;
  bool refreshOnReturn = false;
  // Rebuild subtitles each time the screen is shown (state may have changed).
  virtual void refreshEntries() {}
  // Header clock tick (root only) and subtitle refresh after sub-screens.
  void tickCommon();

 public:
  XtezMenuActivity(const char* name, GfxRenderer& renderer, MappedInputManager& mappedInput, std::string title)
      : Activity(name, renderer, mappedInput), titleText(std::move(title)) {}
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
};

// XT-EZ Home: the date, the book in progress, and a bookcase whose books
// open the sections.
class XtezHomeActivity final : public XtezMenuActivity {
  static constexpr int kPerShelf = 3;
  void refreshEntries() override;
  std::string heroDate, heroLine;

 public:
  XtezHomeActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);
  bool isHomeActivity() const override { return true; }
  void loop() override;
  void render(RenderLock&&) override;
};

class XtezToolsActivity final : public XtezMenuActivity {
 public:
  XtezToolsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);
};

// XT-EZ Settings: sleep background, reading font, font downloads, time sync,
// and the full CrossPoint settings.
class XtezSettingsActivity final : public XtezMenuActivity {
  void refreshEntries() override;

 public:
  XtezSettingsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);
};

class XtezPlayActivity final : public XtezMenuActivity {
  void refreshEntries() override;

 public:
  XtezPlayActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);
};

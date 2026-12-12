// XT-EZ time sync: Wi-Fi + SNTP for boards without a battery-backed RTC.

#include <HalClock.h>
#include <Logging.h>
#include <TrustedTime.h>
#include <WiFi.h>

#include "CrossPointSettings.h"
#include "SilentRestart.h"
#include "XtezApps.h"
#include "XtezCommon.h"
#include "activities/network/WifiSelectionActivity.h"
#include "activities/settings/TimezonePickerActivity.h"
#include "fontIds.h"

using xtez::Btn;

void XtezTimeSyncActivity::onEnter() {
  Activity::onEnter();
  state = State::Syncing;
  if (WiFi.status() == WL_CONNECTED) {
    requestUpdate(true);
    return;
  }
  ownsWifi = true;
  waitingForWifi = true;
  startActivityForResult(std::make_unique<WifiSelectionActivity>(renderer, mappedInput),
                         [this](const ActivityResult& result) {
                           waitingForWifi = false;
                           if (result.isCancelled) {
                             finish();
                             return;
                           }
                           state = State::Syncing;
                           requestUpdate(true);
                         });
}

void XtezTimeSyncActivity::onExit() {
  Activity::onExit();
  if (ownsWifi && WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(false);
    delay(30);
    // Reclaims the Wi-Fi heap; the ESP32 clock survives the soft restart and
    // TrustedTime has already saved the synced time to flash.
    silentRestart();
  }
}

void XtezTimeSyncActivity::runSync() {
  if (WiFi.status() != WL_CONNECTED) {
    state = State::Failed;
    requestUpdate();
    return;
  }
  bool ok = trustedtime::syncNow(20000);
  if (halClock.isAvailable()) ok = halClock.syncFromNTP() || ok;
  if (ok) {
    trustedtime::note();
    SETTINGS.clockHasBeenSynced = 1;
    SETTINGS.clockShowInHeader = 1;  // show it top-left from now on
    SETTINGS.saveToFile();
  }
  LOG_INF("XTEZ", "Time sync %s", ok ? "ok" : "failed");
  state = ok ? State::Success : State::Failed;
  requestUpdate();
}

void XtezTimeSyncActivity::loop() {
  if (state == State::Syncing) {
    if (waitingForWifi) return;  // the Wi-Fi picker is still open
    requestUpdateAndWait();
    runSync();
    return;
  }
  if (state == State::Success && mappedInput.wasReleased(Btn::Right)) {
    // Time zone picker; the clock updates when it returns.
    startActivityForResult(std::make_unique<TimezonePickerActivity>(renderer, mappedInput),
                           [this](const ActivityResult&) {
                             SETTINGS.saveToFile();
                             requestUpdate(true);
                           });
    return;
  }
  if (mappedInput.wasReleased(Btn::Back) || mappedInput.wasReleased(Btn::Confirm)) finish();
}

void XtezTimeSyncActivity::render(RenderLock&&) {
  const Rect c = xtez::beginPage(renderer, "Sync time");
  const int mid = c.y + c.height / 2 - 60;
  switch (state) {
    case State::Syncing:
      renderer.drawCenteredText(UI_12_FONT_ID, mid, "Getting the time over Wi-Fi...", true, EpdFontFamily::BOLD);
      break;
    case State::Success: {
      renderer.drawCenteredText(UI_12_FONT_ID, mid - 30, "Clock set", true, EpdFontFamily::BOLD);
      const std::string date = xtez::todayLabel();
      const std::string clock = xtez::clockLabel();
      renderer.drawCenteredText(NOTOSANS_18_FONT_ID, mid + 10, date.c_str(), true, EpdFontFamily::BOLD);
      renderer.drawCenteredText(UI_12_FONT_ID, mid + 60, clock.c_str());
      renderer.drawCenteredText(SMALL_FONT_ID, mid + 110,
                                SETTINGS.clockTimezone == 255 ? "Time zone not set yet - press Right to choose it"
                                                              : "Wrong hour? Press Right to change the time zone");
      break;
    }
    case State::Failed:
      renderer.drawCenteredText(UI_12_FONT_ID, mid, "Could not get the time", true, EpdFontFamily::BOLD);
      renderer.drawCenteredText(SMALL_FONT_ID, mid + 40, "Check the Wi-Fi network and try again.");
      break;
  }
  xtez::drawHints(renderer, mappedInput, state == State::Syncing ? "" : "Back", state == State::Syncing ? "" : "Done",
                  "", state == State::Success ? "Time zone" : "");
  xtez::present(renderer);
}

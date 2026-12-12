// XT-EZ Link test: receive iPhone notifications over Apple's public
// Notification Center Service (ANCS), which iOS offers to any paired
// Bluetooth LE accessory. No iPhone app, private API or jailbreak is used.
//
// This is the validation build the design calls for before the real feature:
//   - The X4 advertises asking for ANCS; the iPhone connects and pairs (the
//     link is encrypted; pairing keys are kept by the Bluetooth stack).
//   - New alerts are fetched (app, title, start of the message) and kept in
//     RAM only: never written to the SD card or flash, and gone on exit.
//   - Alerts already on the phone when it connects are counted, not fetched.
//   - Free memory is shown so the cost of Bluetooth on the X4 is visible.
// Leaving the screen restarts the X4 quietly to hand the memory back.

#include <Arduino.h>
#include <BlePageTurner.h>
#include <Logging.h>
#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>
#include <esp_heap_caps.h>

#include <algorithm>
#include <cstring>

#include "SilentRestart.h"
#include "XtezApps.h"
#include "XtezCommon.h"
#include "fontIds.h"

using xtez::Btn;

namespace {

// ANCS UUIDs (Apple, "ANCS Specification").
const char* const kAncsService = "7905F431-B5CE-4E99-A40F-4B1E122D00D0";
const char* const kNotificationSource = "9FBF120D-6301-42D9-8C58-25E699A21DBD";
const char* const kControlPoint = "69D1D8F3-45E1-49A8-9821-9BBDFDAAD9D9";
const char* const kDataSource = "22EAC6E9-24D6-4BB5-BE44-B36ACE7C7BFB";

constexpr uint8_t kEventAdded = 0;
constexpr uint8_t kFlagPreExisting = 1 << 2;
constexpr uint8_t kCmdGetNotificationAttributes = 0;
constexpr uint8_t kAttrAppId = 0;
constexpr uint8_t kAttrTitle = 1;
constexpr uint8_t kAttrMessage = 3;
constexpr uint16_t kTitleMax = 40;
constexpr uint16_t kMessageMax = 90;
constexpr uint32_t kRequestTimeoutMs = 4000;

XtezLinkActivity* active = nullptr;  // the one running test screen

class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer*, NimBLEConnInfo& info) override {
    if (active) active->onLinkConnect(info.getConnHandle());
  }
  void onDisconnect(NimBLEServer*, NimBLEConnInfo&, int reason) override {
    if (active) active->onLinkDisconnect(reason);
  }
  void onAuthenticationComplete(NimBLEConnInfo& info) override {
    if (active) active->onLinkSecured(info.isEncrypted(), info.isBonded());
  }
};
ServerCallbacks serverCallbacks;

std::string appName(const std::string& id) {
  if (id == "com.apple.MobileSMS") return "Messages";
  if (id == "com.apple.mobilephone") return "Phone";
  if (id == "com.apple.mobilemail") return "Mail";
  if (id == "com.apple.mobilecal") return "Calendar";
  if (id == "com.apple.reminders") return "Reminders";
  if (id == "com.apple.facetime") return "FaceTime";
  const size_t dot = id.rfind('.');
  return dot == std::string::npos ? id : id.substr(dot + 1);
}

uint32_t readU32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

}  // namespace

// ---- Bluetooth callbacks (NimBLE host task): only record, never block -----

void XtezLinkActivity::onLinkConnect(const uint16_t handle) {
  std::lock_guard<std::mutex> g(mu);
  connHandle = handle;
  phase = Phase::Securing;
  phaseSince = millis();
  encrypted = false;
  dirty = true;
}

void XtezLinkActivity::onLinkDisconnect(const int reason) {
  std::lock_guard<std::mutex> g(mu);
  connHandle = 0xFFFF;
  phase = Phase::Waiting;
  subscribed = false;
  pendingUids.clear();
  inFlight = false;
  rx.clear();
  lastReason = reason;
  needAdvertise = true;
  dirty = true;
}

void XtezLinkActivity::onLinkSecured(const bool isEncrypted, const bool isBonded) {
  std::lock_guard<std::mutex> g(mu);
  encrypted = isEncrypted;
  bonded = isBonded;
  if (isEncrypted && phase == Phase::Securing) {
    phase = Phase::Discovering;
    phaseSince = millis();
  }
  dirty = true;
}

void XtezLinkActivity::onNotificationSource(const uint8_t* data, const size_t len) {
  if (len < 8) return;
  std::lock_guard<std::mutex> g(mu);
  if (data[0] != kEventAdded) return;
  if (data[1] & kFlagPreExisting) {
    ++preExisting;  // already on the phone: counted, content not fetched
    dirty = true;
    return;
  }
  ++received;
  if (pendingUids.size() < 8) pendingUids.push_back(readU32(data + 4));
  dirty = true;
}

void XtezLinkActivity::onDataSource(const uint8_t* data, const size_t len) {
  std::lock_guard<std::mutex> g(mu);
  if (!inFlight) return;
  // Responses arrive split across notifications; collect, then parse once
  // all three requested attributes are in.
  if (rx.size() + len > 512) {
    rx.clear();
    inFlight = false;
    return;
  }
  rx.insert(rx.end(), data, data + len);
  if (rx.size() < 5 || rx[0] != kCmdGetNotificationAttributes || readU32(rx.data() + 1) != inFlightUid) {
    if (rx.size() >= 5) {
      rx.clear();
      inFlight = false;
    }
    return;
  }
  Alert alert;
  size_t pos = 5;
  int found = 0;
  while (found < 3) {
    if (pos + 3 > rx.size()) return;  // wait for more
    const uint8_t id = rx[pos];
    const uint16_t n = static_cast<uint16_t>(rx[pos + 1] | (rx[pos + 2] << 8));
    if (pos + 3 + n > rx.size()) return;  // wait for more
    std::string value(reinterpret_cast<const char*>(rx.data() + pos + 3), n);
    if (id == kAttrAppId) alert.app = appName(value);
    if (id == kAttrTitle) alert.title = value;
    if (id == kAttrMessage) alert.message = value;
    pos += 3 + n;
    ++found;
  }
  rx.clear();
  inFlight = false;
  alerts.insert(alerts.begin(), std::move(alert));
  if (alerts.size() > kMaxAlerts) alerts.pop_back();
  ++fetched;
  dirty = true;
}

// ---- Activity (main loop) -------------------------------------------------

void XtezLinkActivity::onEnter() {
  Activity::onEnter();
  active = this;
  heapBefore = heap_caps_get_free_size(MALLOC_CAP_8BIT);
  phase = Phase::Starting;
  requestUpdate(true);
}

void XtezLinkActivity::onExit() {
  Activity::onExit();
  active = nullptr;
  {
    std::lock_guard<std::mutex> g(mu);
    alerts.clear();  // nothing outlives the screen
  }
  if (started) {
    NimBLEDevice::deinit(true);
    // Hands all Bluetooth memory back and leaves the page turner a clean stack.
    silentRestart();
  }
}

bool XtezLinkActivity::startRadio() {
  // The page-turner remote owns the radio in books; make sure it is off.
  if (!bleturner::stopNow(3000)) {
    error = "Page-turner Bluetooth did not stop";
    return false;
  }
  if (NimBLEDevice::isInitialized()) NimBLEDevice::deinit(true);
  if (!NimBLEDevice::init("XT-EZ")) {
    error = "Bluetooth did not start (memory?)";
    return false;
  }
  started = true;
  // Bonded, Secure Connections, no display or keyboard: iOS asks to "Pair".
  NimBLEDevice::setSecurityAuth(true, false, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
  NimBLEDevice::setMTU(185);

  NimBLEServer* server = NimBLEDevice::createServer();
  server->setCallbacks(&serverCallbacks, false);
  server->advertiseOnDisconnect(false);  // restarted from loop()

  // iOS lists a Bluetooth LE accessory in Settings > Bluetooth only when it is
  // a standard accessory type; a bare ANCS solicitation stays invisible. So
  // the X4 also presents the standard HID service as a media remote
  // (Consumer Control only: no keyboard, so the iPhone's on-screen keyboard
  // is unaffected). It never sends a key; it only makes pairing possible
  // from Settings, after which iOS reconnects to it by itself.
  static uint8_t reportMap[] = {
      0x05, 0x0C,        // Usage Page (Consumer)
      0x09, 0x01,        // Usage (Consumer Control)
      0xA1, 0x01,        // Collection (Application)
      0x85, 0x01,        //   Report ID (1)
      0x15, 0x00,        //   Logical Minimum (0)
      0x26, 0xFF, 0x03,  //   Logical Maximum (1023)
      0x19, 0x00,        //   Usage Minimum (0)
      0x2A, 0xFF, 0x03,  //   Usage Maximum (1023)
      0x75, 0x10,        //   Report Size (16)
      0x95, 0x01,        //   Report Count (1)
      0x81, 0x00,        //   Input (Data, Array)
      0xC0,              // End Collection
  };
  auto* hid = new NimBLEHIDDevice(server);  // lives until the exit restart
  hid->setManufacturer("XT-EZ");
  hid->setPnp(0x02, 0x303A, 0x4558, 0x0100);  // USB-IF vendor id source, Espressif VID
  hid->setHidInfo(0x00, 0x01);
  hid->setReportMap(reportMap, sizeof(reportMap));
  hid->getInputReport(1);
  hid->setBatteryLevel(100);
  server->start();

  // Advertising: flags, appearance (HID), HID service, "solicits ANCS"
  // (128-bit, little-endian) = 29 of 31 bytes; name in the scan response.
  NimBLEAdvertisementData adv;
  adv.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
  adv.setAppearance(0x03C0);  // Generic HID
  adv.addServiceUUID(NimBLEUUID(static_cast<uint16_t>(0x1812)));
  const NimBLEUUID ancs(kAncsService);
  std::vector<uint8_t> solicit = {17, 0x15};
  const uint8_t* u = ancs.getValue();
  solicit.insert(solicit.end(), u, u + 16);
  adv.addData(solicit);
  NimBLEAdvertisementData scan;
  scan.setName("XT-EZ");
  NimBLEAdvertising* advertising = NimBLEDevice::getAdvertising();
  advertising->setAdvertisementData(adv);
  advertising->setScanResponseData(scan);
  advertising->enableScanResponse(true);
  if (!advertising->start()) {
    error = "Could not advertise";
    return false;
  }
  heapAfterStart = heap_caps_get_free_size(MALLOC_CAP_8BIT);
  LOG_INF("XLINK", "BLE up, heap %u -> %u, largest %u", static_cast<unsigned>(heapBefore),
          static_cast<unsigned>(heapAfterStart),
          static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)));
  return true;
}

bool XtezLinkActivity::discoverAncs() {
  NimBLEServer* server = NimBLEDevice::getServer();
  NimBLEClient* client = server ? server->getClient(server->getPeerInfoByHandle(connHandle)) : nullptr;
  if (!client) {
    error = "No client for the link";
    return false;
  }
  NimBLERemoteService* service = client->getService(kAncsService);
  if (!service) {
    error = "iPhone did not offer notifications - allow them in the iPhone pairing prompt";
    return false;
  }
  NimBLERemoteCharacteristic* source = service->getCharacteristic(kNotificationSource);
  NimBLERemoteCharacteristic* data = service->getCharacteristic(kDataSource);
  controlPoint = service->getCharacteristic(kControlPoint);
  if (!source || !data || !controlPoint) {
    error = "Notification service incomplete";
    return false;
  }
  // Data Source first, so no attribute response is missed.
  const bool okData = data->subscribe(true, [](NimBLERemoteCharacteristic*, uint8_t* d, size_t n, bool) {
    if (active) active->onDataSource(d, n);
  });
  const bool okSource = source->subscribe(true, [](NimBLERemoteCharacteristic*, uint8_t* d, size_t n, bool) {
    if (active) active->onNotificationSource(d, n);
  });
  if (!okData || !okSource) {
    error = "Subscribe refused (pairing not finished?)";
    return false;
  }
  return true;
}

void XtezLinkActivity::requestNext() {
  uint32_t uid;
  {
    std::lock_guard<std::mutex> g(mu);
    if (inFlight) {
      if (millis() - inFlightSince < kRequestTimeoutMs) return;
      inFlight = false;  // gave up on that one
      rx.clear();
      ++timeouts;
    }
    if (pendingUids.empty()) return;
    uid = pendingUids.front();
    pendingUids.erase(pendingUids.begin());
    inFlight = true;
    inFlightUid = uid;
    inFlightSince = millis();
    rx.clear();
  }
  const uint8_t cmd[] = {kCmdGetNotificationAttributes,
                         static_cast<uint8_t>(uid),
                         static_cast<uint8_t>(uid >> 8),
                         static_cast<uint8_t>(uid >> 16),
                         static_cast<uint8_t>(uid >> 24),
                         kAttrAppId,
                         kAttrTitle,
                         static_cast<uint8_t>(kTitleMax),
                         static_cast<uint8_t>(kTitleMax >> 8),
                         kAttrMessage,
                         static_cast<uint8_t>(kMessageMax),
                         static_cast<uint8_t>(kMessageMax >> 8)};
  if (!controlPoint || !controlPoint->writeValue(cmd, sizeof(cmd), true)) {
    std::lock_guard<std::mutex> g(mu);
    inFlight = false;
    ++timeouts;
  }
}

void XtezLinkActivity::loop() {
  if (mappedInput.wasReleased(Btn::Back)) {
    finish();
    return;
  }
  if (mappedInput.wasReleased(Btn::Confirm)) {
    std::lock_guard<std::mutex> g(mu);
    alerts.clear();
    dirty = true;
  }

  Phase now;
  {
    std::lock_guard<std::mutex> g(mu);
    now = phase;
  }
  switch (now) {
    case Phase::Starting: {
      requestUpdateAndWait();  // show "Starting" before the radio takes over
      const bool ok = startRadio();
      std::lock_guard<std::mutex> g(mu);
      phase = ok ? Phase::Waiting : Phase::Failed;
      dirty = true;
      break;
    }
    case Phase::Waiting: {
      securityAsked = false;
      bool restart;
      {
        std::lock_guard<std::mutex> g(mu);
        restart = needAdvertise;
        needAdvertise = false;
      }
      if (restart) NimBLEDevice::getAdvertising()->start();
      break;
    }
    case Phase::Securing:
      // Already-paired iPhones encrypt on their own; otherwise ask.
      if (!securityAsked && millis() - phaseSince > 1500) {
        securityAsked = true;
        NimBLEDevice::startSecurity(connHandle);
      }
      if (millis() - phaseSince > 40000) {
        std::lock_guard<std::mutex> g(mu);
        error = "Pairing did not finish - tap Pair on the iPhone";
        phase = Phase::Failed;
        dirty = true;
      }
      break;
    case Phase::Discovering: {
      securityAsked = false;
      const bool ok = discoverAncs();
      std::lock_guard<std::mutex> g(mu);
      if (phase == Phase::Discovering) phase = ok ? Phase::Ready : Phase::Failed;
      subscribed = ok;
      heapConnected = heap_caps_get_free_size(MALLOC_CAP_8BIT);
      dirty = true;
      break;
    }
    case Phase::Ready:
      requestNext();
      break;
    case Phase::Failed:
      break;
  }

  bool redraw;
  {
    std::lock_guard<std::mutex> g(mu);
    redraw = dirty;
    dirty = false;
  }
  if (redraw) requestUpdate();
}

void XtezLinkActivity::render(RenderLock&&) {
  const Rect c = xtez::beginPage(renderer, "iPhone alerts (test)");
  std::lock_guard<std::mutex> g(mu);
  int y = c.y;
  const char* status = "";
  const char* hint = "";
  switch (phase) {
    case Phase::Starting:
      status = "Starting Bluetooth...";
      break;
    case Phase::Waiting:
      status = "Waiting for your iPhone";
      hint = "iPhone: Settings > Bluetooth > Other Devices > tap XT-EZ";
      break;
    case Phase::Securing:
      status = "Pairing...";
      hint = "Tap Pair, then Allow notifications, on the iPhone";
      break;
    case Phase::Discovering:
      status = "Connecting to notifications...";
      break;
    case Phase::Ready:
      status = "Connected - receiving alerts";
      hint = "Send yourself a text to test";
      break;
    case Phase::Failed:
      status = "Stopped";
      hint = error.c_str();
      break;
  }
  renderer.drawText(UI_12_FONT_ID, c.x, y, status, true, EpdFontFamily::BOLD);
  y += 32;
  if (*hint) {
    renderer.drawText(SMALL_FONT_ID, c.x, y, xtez::fit(renderer, SMALL_FONT_ID, hint, c.width).c_str());
    y += 26;
  }
  char line[96];
  snprintf(line, sizeof(line), "Encrypted: %s   Bonded: %s   New: %d   Earlier: %d", encrypted ? "yes" : "no",
           bonded ? "yes" : "no", received, preExisting);
  renderer.drawText(SMALL_FONT_ID, c.x, y, line);
  y += 22;
  snprintf(line, sizeof(line), "Memory free: %uK before, %uK radio on, %uK now (largest %uK)",
           static_cast<unsigned>(heapBefore / 1024), static_cast<unsigned>(heapAfterStart / 1024),
           static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_8BIT) / 1024),
           static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) / 1024));
  renderer.drawText(SMALL_FONT_ID, c.x, y, xtez::fit(renderer, SMALL_FONT_ID, line, c.width).c_str());
  y += 22;
  if (timeouts > 0 || lastReason != 0) {
    snprintf(line, sizeof(line), "Fetch timeouts: %d   Last disconnect: 0x%X", timeouts, lastReason);
    renderer.drawText(SMALL_FONT_ID, c.x, y, line);
    y += 22;
  }
  y += 10;
  renderer.drawLine(c.x, y, c.x + c.width, y);
  y += 14;
  if (alerts.empty()) {
    renderer.drawText(SMALL_FONT_ID, c.x, y, "No alerts yet. Kept in memory only, cleared on exit.");
  }
  for (const Alert& a : alerts) {
    if (y > c.y + c.height - 90) break;
    const std::string head = a.app + (a.title.empty() ? "" : "  -  " + a.title);
    renderer.drawText(UI_10_FONT_ID, c.x, y, xtez::fit(renderer, UI_10_FONT_ID, head, c.width, EpdFontFamily::BOLD).c_str(),
                      true, EpdFontFamily::BOLD);
    y += 26;
    if (!a.message.empty()) {
      renderer.drawText(SMALL_FONT_ID, c.x, y, xtez::fit(renderer, SMALL_FONT_ID, a.message, c.width).c_str());
      y += 22;
    }
    y += 12;
  }
  xtez::drawHints(renderer, mappedInput, "Exit", "Clear", "", "");
  xtez::present(renderer);
}

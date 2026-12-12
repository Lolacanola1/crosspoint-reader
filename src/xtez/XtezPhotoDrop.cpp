// XT-EZ "Photo from iPhone": the X4 runs a private, WPA2-protected Wi-Fi
// network and a one-page web server. The iPhone joins by scanning a code
// with the Camera, opens the page by scanning a second code, picks a photo,
// and the page (in Safari) converts it to a 480x800 four-gray image that
// becomes the sleep screen. No app, no internet, nothing leaves the two
// devices. Bluetooth cannot carry files from an iPhone without an app, so
// this uses Wi-Fi.

#include <Arduino.h>
#include <Bitmap.h>
#include <DNSServer.h>
#include <HalStorage.h>
#include <Logging.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_random.h>

#include <cstdio>

#include "SilentRestart.h"
#include "XtezApps.h"
#include "XtezCommon.h"
#include "XtezPhotoPage.h"
#include "fontIds.h"
#include "util/QrUtils.h"

using xtez::Btn;

namespace {
constexpr const char* kDir = "/sleep";
constexpr size_t kMaxUpload = 400 * 1024;
constexpr const char* kCaptiveOk = "<HTML><HEAD><TITLE>Success</TITLE></HEAD><BODY>Success</BODY></HTML>";

// Letters and digits that cannot be confused on paper (no 0/O, 1/l/I).
std::string randomPassword() {
  static const char kChars[] = "abcdefghjkmnpqrstuvwxyz23456789";
  std::string p;
  for (int i = 0; i < 10; ++i) p += kChars[esp_random() % (sizeof(kChars) - 1)];
  return p;
}

std::string nextPhotoPath() {
  Storage.mkdir(kDir);
  for (int i = 1; i < 1000; ++i) {
    char path[48];
    snprintf(path, sizeof(path), "%s/Photo-from-iPhone-%d.bmp", kDir, i);
    if (!Storage.exists(path)) return path;
  }
  return std::string(kDir) + "/Photo-from-iPhone.bmp";
}
}  // namespace

XtezPhotoDropActivity::~XtezPhotoDropActivity() {
  delete server;
  delete dns;
  delete upFile;
}

void XtezPhotoDropActivity::onEnter() {
  Activity::onEnter();
  state = State::Starting;
  requestUpdate(true);
}

void XtezPhotoDropActivity::startNetwork() {
  char name[24];
  snprintf(name, sizeof(name), "XT-EZ Photo %04X", static_cast<unsigned>(esp_random() & 0xFFFF));
  ssid = name;
  password = randomPassword();
  WiFi.mode(WIFI_AP);
  delay(100);
  if (!WiFi.softAP(ssid.c_str(), password.c_str(), 6, false, 1)) {
    error = "Could not start the X4's Wi-Fi";
    state = State::Failed;
    return;
  }
  delay(100);

  // Every name points at the X4, so the phone finds the page whatever it asks.
  dns = new DNSServer();
  dns->start(53, "*", WiFi.softAPIP());

  server = new WebServer(80);
  server->on("/", HTTP_GET, [this] {
    server->sendHeader("Cache-Control", "no-store");
    server->send(200, "text/html", xtez::kPhotoPage);
  });
  // iOS checks this page on joining; answering "Success" keeps the phone
  // happily on the X4's network instead of hopping back to mobile data.
  server->on("/hotspot-detect.html", HTTP_GET, [this] { server->send(200, "text/html", kCaptiveOk); });
  server->on("/upload", HTTP_POST, [this] { finishUpload(); }, [this] { handleUpload(); });
  server->onNotFound([this] {
    server->sendHeader("Location", "http://192.168.4.1/");
    server->send(302, "text/plain", "");
  });
  server->begin();
  state = State::Join;
  LOG_INF("XPHOTO", "Hotspot %s up", ssid.c_str());
}

void XtezPhotoDropActivity::handleUpload() {
  HTTPUpload& up = server->upload();
  switch (up.status) {
    case UPLOAD_FILE_START:
      uploadOk = false;
      uploadBytes = 0;
      tmpPath = std::string(kDir) + "/.incoming.bmp";
      Storage.mkdir(kDir);
      Storage.remove(tmpPath.c_str());
      delete upFile;
      upFile = new HalFile();
      fileOpen = Storage.openFileForWrite("XPHOTO", tmpPath, *upFile);
      state = State::Receiving;
      requestUpdate();
      break;
    case UPLOAD_FILE_WRITE: {
      if (!fileOpen) break;
      uploadBytes += up.currentSize;
      if (uploadBytes > kMaxUpload || upFile->write(up.buf, up.currentSize) != up.currentSize) {
        upFile->close();
        fileOpen = false;
      }
      break;
    }
    case UPLOAD_FILE_END:
      uploadOk = fileOpen;
      if (fileOpen) upFile->close();
      fileOpen = false;
      break;
    default:  // aborted
      if (fileOpen) upFile->close();
      fileOpen = false;
      uploadOk = false;
      break;
  }
}

void XtezPhotoDropActivity::finishUpload() {
  bool valid = false;
  if (uploadOk) {
    HalFile f;
    if (Storage.openFileForRead("XPHOTO", tmpPath, f)) {
      Bitmap bmp(f, true);
      valid = bmp.parseHeaders() == BmpReaderError::Ok && bmp.getWidth() <= 480 && bmp.getHeight() <= 800;
      f.close();
    }
  }
  if (!valid) {
    Storage.remove(tmpPath.c_str());
    server->send(400, "text/plain", "that image could not be used - please try again");
    state = received > 0 ? State::Received : State::Open;
    requestUpdate();
    return;
  }
  const std::string path = nextPhotoPath();
  Storage.rename(tmpPath.c_str(), path.c_str());
  xtez::useSleepImage(path);
  lastPath = path;
  ++received;
  server->send(200, "text/plain", "ok");
  state = State::Received;
  xtez::markNewScreen();
  requestUpdate();
  LOG_INF("XPHOTO", "Saved %s (%u bytes)", path.c_str(), static_cast<unsigned>(uploadBytes));
}

void XtezPhotoDropActivity::onExit() {
  Activity::onExit();
  if (server) server->stop();
  if (dns) dns->stop();
  if (state != State::Starting) {
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_OFF);
    delay(30);
    silentRestart();  // hands the Wi-Fi memory back
  }
}

void XtezPhotoDropActivity::loop() {
  if (state == State::Starting) {
    requestUpdateAndWait();
    startNetwork();
    requestUpdate();
    return;
  }
  if (dns) dns->processNextRequest();
  if (server) server->handleClient();

  if (state == State::Join && WiFi.softAPgetStationNum() > 0) {
    state = State::Open;  // phone joined: show the page code
    requestUpdate();
  }
  if (mappedInput.wasReleased(Btn::Back) || (state == State::Received && mappedInput.wasReleased(Btn::Confirm))) {
    finish();
  }
}

void XtezPhotoDropActivity::render(RenderLock&&) {
  if (state == State::Received && !lastPath.empty()) {
    if (xtez::drawSleepPreview(renderer, mappedInput, lastPath, "Done", "Done")) return;
  }
  const Rect c = xtez::beginPage(renderer, "Photo from iPhone");
  const int qr = 300;
  const int qx = c.x + (c.width - qr) / 2;
  int y = c.y + 6;
  switch (state) {
    case State::Starting:
      renderer.drawCenteredText(UI_12_FONT_ID, c.y + c.height / 3, "Starting the X4's Wi-Fi...", true,
                                EpdFontFamily::BOLD);
      break;
    case State::Join: {
      renderer.drawCenteredText(UI_12_FONT_ID, y, "1. Join the X4's Wi-Fi", true, EpdFontFamily::BOLD);
      y += 30;
      renderer.drawCenteredText(SMALL_FONT_ID, y, "Open the iPhone Camera, point it here, tap Join");
      y += 28;
      const std::string wifi = "WIFI:T:WPA;S:" + ssid + ";P:" + password + ";;";
      QrUtils::drawQrCode(renderer, Rect(qx, y, qr, qr), wifi);
      y += qr + 16;
      renderer.drawCenteredText(SMALL_FONT_ID, y, ("Network: " + ssid).c_str());
      y += 22;
      renderer.drawCenteredText(SMALL_FONT_ID, y, ("Password: " + password).c_str(), true, EpdFontFamily::BOLD);
      break;
    }
    case State::Open:
    case State::Receiving: {
      renderer.drawCenteredText(UI_12_FONT_ID, y, "2. Open the photo page", true, EpdFontFamily::BOLD);
      y += 30;
      renderer.drawCenteredText(SMALL_FONT_ID, y, "Scan with the Camera, tap the link, pick a photo");
      y += 28;
      QrUtils::drawQrCode(renderer, Rect(qx, y, qr, qr), "http://192.168.4.1/");
      y += qr + 16;
      renderer.drawCenteredText(SMALL_FONT_ID, y, "Or type in Safari: 192.168.4.1");
      y += 30;
      if (state == State::Receiving)
        renderer.drawCenteredText(UI_12_FONT_ID, y, "Receiving photo...", true, EpdFontFamily::BOLD);
      break;
    }
    case State::Received:
      renderer.drawCenteredText(UI_12_FONT_ID, c.y + c.height / 3, "Photo saved as your sleep screen", true,
                                EpdFontFamily::BOLD);
      break;
    case State::Failed:
      renderer.drawCenteredText(UI_12_FONT_ID, c.y + c.height / 3, error.c_str(), true, EpdFontFamily::BOLD);
      break;
  }
  xtez::drawHints(renderer, mappedInput, state == State::Received ? "Done" : "Cancel", "", "", "");
  xtez::present(renderer);
}

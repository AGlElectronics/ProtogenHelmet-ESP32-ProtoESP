// Make sure you have everything connected by the schematic in the repository
// and set these defines correctly!

#define MICpin ADC_CHANNEL_7 // Microphone, pin 35 (D35)
#define T_in 33 // Output from Touch Sensor (for KY-032, Capac) - D33
#define T_en 32 // Enable pin to Touch Sensor (for KY-032) - D32
#define DATA_PIN_EARS                                                          \
  4 // Ears(Blush) (from outer to inner, POV-right cheek, (if blush: from top to
    // bottom, right cheek nearest to ear first)) - Changed to GPIO 4 (valid RMT
    // pin)
#define DATA_PIN_VISOR                                                         \
  15 // Face (right cheek, left segment of eye first) - Changed to GPIO 15
     // (valid RMT pin for ESP32-WROOM)
#define I2C_SDA 8   // SDA for Gyro, OLED, INA219, ToF
#define I2C_SCL 9   // SCL for Gyro, OLED, INA219, ToF
#define MAX_CLK 14  // Clock for MAX72xx matrixes if used - D14
#define MAX_MOSI 26 // Data for MAX72xx matrixes if used - D26
#define MAX_CS 27   // ChipSelect for MAX72xx matrixes if used - D27
#define animBtn                                                                \
  5 // Pulling this pin LOW cycles through animations - D5 (pulldown)
#define fanPWM 13 // PWM pin to control 4pin fan

#define visorType                                                              \
  "MAX72XX" // What displays are you using? (WS2812 or MAX72XX so far)
#define HARDWARE_TYPE                                                          \
  MD_MAX72XX::FC16_HW      // flip up-down: ::DR1CR0RR1_HW , flip left-right:
                           // ::PAROLA_HW , flip both: ::ICSTATION_HW
#define MAX72xx_DEVICES 11 // How many MAX72xx matrices for visor?
#define visorLedsNum 704   // How many WS2812 LEDs for visor? (matrixNumber*64)
#define FADESTEPS                                                              \
  4 // how many steps when fading between frames? (0=disabled; work only for
    // WS2812 displays)

bool earPresent = true; // Are you using ear leds?
#define earLedsNum 74   // How many? (74 or 32 rn)

bool blushPresent = false; // Are you using blush leds?
#define blushLedsNum 8     // How many? (might crash under 8)
bool useRGBblush = true;   // Swaps red-green for RGB strip

bool INApresent = false; // Are you using INA219? Set to false if not connected

#define boopMode                                                               \
  "KY-032" //"KY-032" for KY-032, "Capac" for capacitive sensor/boop when HIGH,
           //"APDS9960" for ADPS9960, "VL53L1X" for VL53L1X, leave empty for
           // none

#define revertTilt                                                             \
  8000 // The maximum time that animation caused by tilt gets shown (used as if
       // tilt bugs out etc)

#define oldMatrixFix false // fix for Legacy WS2812B-2020 matrix

#define oledAddr 60 // define oled on address 0x3c

//--------------------------------//No touching after this!

#define MaxFEars 30  // Max amount of Ear frames (hardcoded to assign memory)
#define MaxFVisor 30 // Max amount of Visor frames

#include <Arduino.h>

#include "esp_adc/adc_oneshot.h"
adc_oneshot_unit_handle_t adc_handle;

#define earTypeSize 6
#define visTypeSize 2
String earTypes[earTypeSize] = {
    "custom",        "rainbow",     "white_noise",
    "corner_sabers", "custom_glow", "none"}; // available ear type animations
String visorTypes[visTypeSize] = {
    "custom", "all_rainbow"}; // available visor type animations
String vTAcro[visTypeSize] = {
    "cust", "rnbw"}; // OLED acronyms for visor type animations

#include <ezButton.h>
ezButton hwBtn(animBtn);

#include <StreamUtils.h>
#include <sstream>
#define FASTLED_ESP8266_RAW_PIN_ORDER
// #define FASTLED_RMT5 = 0 //doesnt compile
#define FASTLED_ESP32_FLASH_LOCK 1
#include <FastLED.h>
#define ARDUINOJSON_USE_DOUBLE 0
#include <ArduinoJson.h>

#define CONFIG_LITTLEFS_SPIFFS_COMPAT 1
#include <LittleFS.h>

#include "fileOp.h" //CRC + Config variables store/save/load/default
Config cfg;

#include "Misc.h" //Misc/helping functions
Misc misc;

#include "oled.h"
SSDOLED oled;

#include "SparkFunLSM6DS3.h"
#include <Wire.h>
LSM6DS3 myIMU;

#include <Adafruit_INA219.h> //edited library in this sketch (replace 0.1R with 0.03R resistor on the board)
Adafruit_INA219 ina219;

#include "Adafruit_APDS9960.h"
Adafruit_APDS9960 apds;

#include "Adafruit_VL53L1X.h"
Adafruit_VL53L1X vl53;

//--------------------------------//web / wifi
#include "ESPAsyncWebServer.h"
#include "WiFi.h"
#include <ElegantOTA.h>

AsyncWebServer server(80);

//--------------------------------//Config vars
bool instantReload = false, oledInitDone = false, tiltInitDone = false,
     getfilesProper = true, ToFInitDone = false;
uint8_t currentEarsFrame = 0, currentVisorFrame = 0, numOfSegm, numAnimBlush,
        totalAnims;
String currentAnim = "", animToLoad = "", availAnims[50], getfilesCache;

//--------------------------------//getting stored anims names and count
void getFilesFunc() {
  getfilesCache = "";
  totalAnims = 0;
  File root = LittleFS.open("/anims");
  File file = root.openNextFile();
  while (file) {
    availAnims[totalAnims] = String(file.name());
    getfilesCache += availAnims[totalAnims] + ";";
    totalAnims++;
    file = root.openNextFile();
  }
  getfilesProper = false;
}

//--------------------------------//Structs for anims in psram
struct FramesEars {
  int timespan;
  long ledColor[earLedsNum];
};

struct AnimNowEars {
  int type;
  int numOfFrames;
  FramesEars frames[MaxFEars]; // max amount of ear frames
};

struct FramesVisor {
  int timespan;
  uint64_t leds[20];
  long ledsBlush[blushLedsNum];
  long fColor[(visorLedsNum / 64) + 1];
};

struct AnimNowVisor {
  int type;
  int numOfFrames;
  FramesVisor frames[MaxFVisor]; // max amount of visor frames
  bool isMouth[20];
};

AnimNowEars *earsNow;
AnimNowVisor *visorNow;

//--------------------------------//MAX LEDs
#include <MD_MAX72xx.h>
#include <SPI.h>

MD_MAX72XX mx =
    MD_MAX72XX(HARDWARE_TYPE, MAX_MOSI, MAX_CLK, MAX_CS, MAX72xx_DEVICES);

//--------------------------------//WS2812 LEDs
CRGB earLeds[earLedsNum];
CRGB blushLeds[blushLedsNum];
CRGB visorLeds[visorLedsNum];
CRGB visorLedsNEW[visorLedsNum];
CRGB c2Leds[earLedsNum + blushLedsNum];

CLEDController *ledController[2];

CRGB pixelBuffer[18];
CRGB visorPixelBuffer[10];
uint8_t noiseData[earLedsNum];

DEFINE_GRADIENT_PALETTE(blackWhite_gp){0, 100, 0,   0,   120, 0,
                                       0, 0,   255, 255, 255, 255};
CRGBPalette16 blackWhite = blackWhite_gp;

const std::vector<std::vector<int>> lookupDiag1 = {
    {14, 15, 16},        {13, 27, 28, 1},     {12, 26, 36, 17, 2},
    {25, 35, 29, 18},    {11, 34, 37, 30, 3}, {24, 33, 31, 19},
    {10, 23, 32, 20, 4}, {9, 22, 21, 5},      {8, 7, 6}};

const std::vector<std::vector<int>> lookupDiag2 = {
    {2, 3, 4},           {1, 18, 19, 5},      {16, 17, 30, 20, 6},
    {28, 29, 31, 21},    {15, 36, 37, 32, 7}, {27, 35, 33, 22},
    {14, 26, 34, 23, 8}, {13, 25, 24, 9},     {12, 11, 10}};

//--------------------------------//Load functions
bool loadAnim(String anim, String temp) {
  JsonDocument doc;
  DeserializationError error;

  if (currentAnim != anim || anim == "POSTAnimLoad") {
    if (anim == "POSTAnimLoad") {
      Serial.println(F("[I] POST load"));
      error = deserializeJson(doc, temp);
    } else {
      delay(25);
      // #region agent log
      String animPath = "/anims/" + anim;
      Serial.print(F("[DEBUG] Attempting to open animation file: "));
      Serial.println(animPath);
      Serial.print(F("[DEBUG] File exists check: "));
      Serial.println(LittleFS.exists(animPath) ? "YES" : "NO");
      // #endregion
      File file = LittleFS.open(animPath, "r");
      if (!file) {
        Serial.println(F("[E] There was an error opening the animation file!"));
        // #region agent log
        Serial.print(F("[DEBUG] Failed to open file: "));
        Serial.println(animPath);
        Serial.println(F("[DEBUG] Listing /anims directory:"));
        File animsDir = LittleFS.open("/anims");
        if (animsDir) {
          File dirFile = animsDir.openNextFile();
          int count = 0;
          while (dirFile) {
            count++;
            Serial.print(F("[DEBUG] Found in /anims: "));
            Serial.println(dirFile.name());
            dirFile = animsDir.openNextFile();
          }
          Serial.print(F("[DEBUG] Total files in /anims: "));
          Serial.println(count);
          animsDir.close();
        } else {
          Serial.println(F("[DEBUG] Failed to open /anims directory"));
        }
        // #endregion
        file.close();
        return false;
      }
      Serial.println(F("[I] Animation file opened!"));
      ReadBufferingStream bufferedFile{file, 64};
      error = deserializeJson(doc, bufferedFile);
      file.close();
    }

    if (error) {
      Serial.print(F("[E] Failed to deserialize animation file! : "));
      Serial.println(error.c_str());
      return false;
    }

    currentAnim = anim;

    // Ears anim type
    for (int o = 0; o < earTypeSize; o++) {
      if (doc["ears"]["type"].as<String>() == earTypes[o]) {
        earsNow->type = o;
        break;
      }
    }
    // Ears anim load
    earsNow->numOfFrames = doc["ears"]["frames"].size();
    for (int x = 0; x < earsNow->numOfFrames; x++) {
      earsNow->frames[x].timespan =
          doc["ears"]["frames"][x]["timespan"].as<int>();
      for (int y = 0; y < doc["ears"]["frames"][x]["leds"].size(); y++) {
        earsNow->frames[x].ledColor[y] = strtol(
            doc["ears"]["frames"][x]["leds"][y].as<String>().c_str(), NULL, 16);
      }
    }
    // Visor anim type
    for (int o = 0; o < visTypeSize; o++) {
      if (doc["visor"]["type"].as<String>() == visorTypes[o]) {
        visorNow->type = o;
        break;
      }
    }
    // isMouth
    for (int y = 0; y < doc["visor"]["isMouth"].size(); y++) {
      visorNow->isMouth[y] = doc["visor"]["isMouth"][y].as<bool>();
    }
    // Visor anim load
    visorNow->numOfFrames = doc["visor"]["frames"].size();
    for (int x = 0; x < visorNow->numOfFrames; x++) {
      visorNow->frames[x].timespan =
          doc["visor"]["frames"][x]["timespan"].as<int>();
      numAnimBlush = (uint8_t)doc["visor"]["frames"][x]["ledsBlush"].size();
      for (int y = 0; y < numAnimBlush; y++) {
        if (y < blushLedsNum) {
          visorNow->frames[x].ledsBlush[y] = strtol(
              doc["visor"]["frames"][x]["ledsBlush"][y].as<String>().c_str(),
              NULL, 16);
        }
      }
      numOfSegm = doc["visor"]["frames"][x]["leds"].size();
      // #region agent log
      if (x == 0) { // Log only for first frame
        Serial.print(F("[DEBUG] Animation loaded - segments per frame: "));
        Serial.println(numOfSegm);
        Serial.print(F("[DEBUG] MAX72xx_DEVICES configured: "));
        Serial.println(MAX72xx_DEVICES);
        Serial.print(F("[DEBUG] Expected segments for "));
        Serial.print(MAX72xx_DEVICES);
        Serial.print(F(" matrices: "));
        Serial.println(MAX72xx_DEVICES);
      }
      // #endregion
      for (int y = 0; y < numOfSegm; y++) {
        visorNow->frames[x].fColor[y] =
            strtol(doc["visor"]["frames"][x]["fColor"][y].as<String>().c_str(),
                   NULL, 16); // should return 0 if not present
        visorNow->frames[x].leds[y] =
            strtoull(doc["visor"]["frames"][x]["leds"][y].as<String>().c_str(),
                     NULL, 16); // string to uint64
      }
    }

    instantReload = true;
    currentVisorFrame = 0;
    currentEarsFrame = 0;

    if (cfg.oledEna && oledInitDone) {
      oled.writeAnim(anim.substring(0, anim.length() - 5));
      oled.writeRGB(vTAcro[visorNow->type]);
    }
    return true;
  }
  return false;
}

//--------------------------------//BLE
#define CONFIG_BT_NIMBLE_MAX_CONNECTIONS 2
#define CONFIG_BT_NIMBLE_ROLE_CENTRAL_DISABLED
#define CONFIG_BT_NIMBLE_ROLE_OBSERVER_DISABLED
#include "NimBLEDevice.h"

BLEServer *pServer = NULL;
BLECharacteristic *pCharacteristic;
BLEAdvertising *pAdvertising;

class MyCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic *pCharacteristic,
               NimBLEConnInfo &connInfo) override {
    String temp = String(pCharacteristic->getValue().c_str());
    if (temp.charAt(0) == 'g') { // legacy remote reasons
      pCharacteristic->setValue("i" + String(totalAnims));
      pCharacteristic->notify();
    } else if (temp.charAt(0) == '?') {
      String animtemp;
      for (int i = 0; i < totalAnims; i++) {
        animtemp += availAnims[i].substring(0, availAnims[i].length() - 5);
        animtemp += ";";
      }
      pCharacteristic->setValue(animtemp);
      pCharacteristic->notify(true);
    } else if (temp.charAt(0) == ';') { // command
      if (temp.indexOf("rgb") > 0 && visorType == "WS2812") {
        visorNow->type++;
        if (visorNow->type == visTypeSize)
          visorNow->type = 0;
        if (cfg.oledEna && oledInitDone)
          oled.writeRGB(vTAcro[visorNow->type]);
      } else if (temp.indexOf("set") > 0) {
        temp.remove(0, 4);
        if (cfg.oledEna && oledInitDone)
          oled.writeSet(temp.toInt() + 1);
      }
    } else if (temp.toInt() > 0 &&
               temp.toInt() <= totalAnims) { // legacy remote reasons
      animToLoad = availAnims[temp.toInt() - 1];
    } else {
      for (int i = 0; i < totalAnims; i++) {
        if (temp == availAnims[i].substring(0, availAnims[i].length() - 5)) {
          animToLoad = availAnims[i];
        }
      }
    }
    Serial.print(F("[I] BT Recv.: "));
    Serial.println(temp);
  };
} chrCallbacks;

class ServerCallbacks : public NimBLEServerCallbacks {
  void onDisconnect(NimBLEServer *pServer, NimBLEConnInfo &connInfo,
                    int reason) override {
    NimBLEDevice::startAdvertising();
  }
} serverCallbacks;

bool startBLE() {
  std::string stdStr(cfg.wifiName.c_str(), cfg.wifiName.length());
  BLEDevice::init(stdStr);
  NimBLEDevice::setPower(ESP_PWR_LVL_P9);

  pServer = BLEDevice::createServer();
  pServer->setCallbacks(&serverCallbacks);

  BLEService *pService = pServer->createService("ffe0");

  pCharacteristic = pService->createCharacteristic(
      "ffe1", NIMBLE_PROPERTY::BROADCAST | NIMBLE_PROPERTY::READ |
                  NIMBLE_PROPERTY::NOTIFY | NIMBLE_PROPERTY::WRITE |
                  NIMBLE_PROPERTY::INDICATE);
  pCharacteristic->setValue(totalAnims);
  pCharacteristic->setCallbacks(&chrCallbacks);

  if (!pService->start()) {
    return false;
  }

  pAdvertising = NimBLEDevice::getAdvertising();
  pAdvertising->setName(stdStr);
  pAdvertising->addServiceUUID(BLEUUID(pService->getUUID()));
  pAdvertising->enableScanResponse(true);
  if (!pAdvertising->start(0)) {
    return false;
  }

  return true;
}

//--------------------------------//WiFi server setup
void startWiFiWeb() {
  // #region agent log
  Serial.print(F("[DEBUG] Starting WiFi AP with name: "));
  Serial.println(cfg.wifiName);
  // #endregion
  WiFi.softAP(cfg.wifiName, cfg.wifiPass);

  // #region agent log
  Serial.println(F("[DEBUG] Configuring static file server..."));
  Serial.print(F("[DEBUG] Checking if index.html exists before serveStatic: "));
  Serial.println(LittleFS.exists("/index.html") ? "YES" : "NO");
  // #endregion
  server.serveStatic("/", LittleFS, "/").setDefaultFile("index.html");
  // #region agent log
  Serial.println(F("[DEBUG] Static file server configured"));
  // #endregion

  server.on("/getfiles", HTTP_GET,
            [](AsyncWebServerRequest
                   *request) { // returns current anim + all avaible anims
              if (getfilesProper) {
                getFilesFunc();
              }
              request->send(200, "text/plain",
                            currentAnim + ";" + getfilesCache);
            });

  server.on(
      "/saveconfig", HTTP_GET,
      [](AsyncWebServerRequest *request) { // saves config
        // enabled or disabled features
        if (request->hasParam("boopEna"))
          std::istringstream(request->getParam("boopEna")->value().c_str()) >>
              std::boolalpha >> cfg.boopEna;
        if (request->hasParam("speechEna"))
          std::istringstream(request->getParam("speechEna")->value().c_str()) >>
              std::boolalpha >> cfg.speechEna;
        if (request->hasParam("tiltEna"))
          std::istringstream(request->getParam("tiltEna")->value().c_str()) >>
              std::boolalpha >> cfg.tiltEna;
        if (request->hasParam("bleEna"))
          std::istringstream(request->getParam("bleEna")->value().c_str()) >>
              std::boolalpha >> cfg.bleEna;
        if (request->hasParam("oledEna"))
          std::istringstream(request->getParam("oledEna")->value().c_str()) >>
              std::boolalpha >> cfg.oledEna;
        // brightness
        if (request->hasParam("bEar"))
          cfg.bEar = request->getParam("bEar")->value().toInt();
        if (request->hasParam("bVisor"))
          cfg.bVisor = request->getParam("bVisor")->value().toInt();
        if (request->hasParam("bOled"))
          cfg.bOled = request->getParam("bOled")->value().toInt();
        if (cfg.oledEna && oledInitDone) {
          oled.oledBright(cfg.bOled);
        }
        // anims configs
        if (request->hasParam("rbSpeed"))
          cfg.rbSpeed = request->getParam("rbSpeed")->value().toInt();
        if (request->hasParam("rbWidth"))
          cfg.rbWidth = request->getParam("rbWidth")->value().toInt();
        if (request->hasParam("spMin"))
          cfg.spMin = request->getParam("spMin")->value().toInt();
        if (request->hasParam("spMax"))
          cfg.spMax = request->getParam("spMax")->value().toInt();
        if (request->hasParam("spTrig"))
          cfg.spTrig = request->getParam("spTrig")->value().toInt();
        if (request->hasParam("aTilt"))
          cfg.aTilt = String(request->getParam("aTilt")->value());
        if (request->hasParam("aUp"))
          cfg.aUp = String(request->getParam("aUp")->value());
        if (request->hasParam("aBoop"))
          cfg.aBoop = String(request->getParam("aBoop")->value());
        // neutral tilt
        if (request->hasParam("neutralX"))
          cfg.neutralX = request->getParam("neutralX")->value().toFloat();
        if (request->hasParam("neutralY"))
          cfg.neutralY = request->getParam("neutralY")->value().toFloat();
        if (request->hasParam("neutralZ"))
          cfg.neutralZ = request->getParam("neutralZ")->value().toFloat();
        // side tilt
        if (request->hasParam("tiltX"))
          cfg.tiltX = request->getParam("tiltX")->value().toFloat();
        if (request->hasParam("tiltY"))
          cfg.tiltY = request->getParam("tiltY")->value().toFloat();
        if (request->hasParam("tiltZ"))
          cfg.tiltZ = request->getParam("tiltZ")->value().toFloat();
        // up tilt
        if (request->hasParam("upX"))
          cfg.upX = request->getParam("upX")->value().toFloat();
        if (request->hasParam("upY"))
          cfg.upY = request->getParam("upY")->value().toFloat();
        if (request->hasParam("upZ"))
          cfg.upZ = request->getParam("upZ")->value().toFloat();
        // tilt tolerant
        if (request->hasParam("tiltTol"))
          cfg.tiltTol = request->getParam("tiltTol")->value().toFloat();
        // color
        if (request->hasParam("visColor"))
          cfg.visColorStr = String(request->getParam("visColor")->value());
        cfg.visColor = strtol(cfg.visColorStr.c_str() + 1, NULL, 16);
        // wifi
        if (request->hasParam("wifiName"))
          cfg.wifiName = String(request->getParam("wifiName")->value());
        if (request->hasParam("wifiPass"))
          cfg.wifiPass = String(request->getParam("wifiPass")->value());
        // boop sensors
        if (request->hasParam("boopThresh"))
          cfg.boopThresh = request->getParam("boopThresh")->value().toInt();
        delay(25);
        if (cfg.save()) {
          instantReload = true;
          request->redirect("/saved.html?main");
        } else {
          request->send(200, "text/plain", F("Saving config failed!"));
        }
      });

  server.on(
      "/savefile", HTTP_POST,
      [](AsyncWebServerRequest *request) { // saves data from POST to file
        if (request->hasParam("file", true) &&
            request->hasParam("content", true)) {
          File file = LittleFS.open(
              "/anims/" + request->getParam("file", true)->value() + ".json",
              "w");
          if (!file) {
            Serial.println(F("[E] There was an error opening the file for "
                             "saving an animation!"));
            file.close();
            request->send(200, "text/plain",
                          F("Error opening file for writing!"));
          } else {
            Serial.println(F("[I] File saved!"));
            file.print(request->getParam("content", true)->value());
            file.close();
            getfilesProper = true;
            request->redirect("/saved.html?anim");
          }
        } else {
          request->send(200, "text/plain", F("No valid parameters detected!"));
        }
      });

  server.on("/deletefile", HTTP_GET,
            [](AsyncWebServerRequest *request) { // deletes asked file
              if (request->hasParam("file")) {
                LittleFS.remove("/anims/" + request->getParam("file")->value());
                getfilesProper = true;
                request->redirect("/saved.html?main");
              } else {
                request->send(200, "text/plain",
                              F("Parameter 'file' not present!"));
              }
            });

  server.on("/change", HTTP_GET,
            [](AsyncWebServerRequest
                   *request) { // loads anim from selected avaible anims
              if (request->hasParam("anim")) {
                if (request->getParam("anim")->value() == currentAnim) {
                  request->redirect("/saved.html?main");
                } else if (loadAnim(request->getParam("anim")->value(), "")) {
                  request->redirect("/saved.html?main");
                } else {
                  request->send(200, "text/plain",
                                F("Loading animation has failed!"));
                }
              } else {
                request->send(200, "text/plain",
                              F("No valid parameters detected!"));
              }
            });

  server.on("/change", HTTP_POST,
            [](AsyncWebServerRequest *request) { // loads anim from POST request
              if (request->hasParam("anim", true)) {
                if (loadAnim("POSTAnimLoad",
                             request->getParam("anim", true)->value())) {
                  request->redirect("/saved.html?main");
                } else {
                  request->send(200, "text/plain",
                                F("Loading animation has failed!"));
                }
              } else {
                request->send(200, "text/plain",
                              F("No valid parameters detected!"));
              }
            });

  server.on("/heap", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(200, "text/plain", String(ESP.getFreeHeap()));
  });

  server.on("/fanpwm", HTTP_GET, [](AsyncWebServerRequest *request) {
    if (request->hasParam("duty")) {
      int duty = request->getParam("duty")->value().toInt();
      if (duty < 256 && duty >= 0) {
        // ledcWrite(0, duty);
        ledcWrite(fanPWM, duty); // Arduino 3.x core
        cfg.fanDuty = duty;
        cfg.save();
        request->send(200, "text/plain", "Set PWM to: " + String(duty));
      } else {
        request->send(200, "text/plain", F("Invalid duty cycle"));
      }
    } else {
      request->send(200, "text/plain", F("No valid parameters detected!"));
    }
  });

  server.on("/rgb", HTTP_GET, [](AsyncWebServerRequest *request) {
    if (visorType == "WS2812") {
      visorNow->type++;
      if (visorNow->type == visTypeSize)
        visorNow->type = 0;
      if (cfg.oledEna && oledInitDone)
        oled.writeRGB(vTAcro[visorNow->type]);
      Serial.println("[I] Changing visor type to: " +
                     visorTypes[visorNow->type]);
    }
    request->redirect("/saved.html?main");
  });

  server.on("/gyro", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(200, "text/plain",
                  String(floor(myIMU.readFloatAccelX() * 100) / 100) + ";" +
                      String(floor(myIMU.readFloatAccelY() * 100) / 100) + ";" +
                      String(floor(myIMU.readFloatAccelZ() * 100) / 100));
  });

  server.on("/tof", HTTP_GET, [](AsyncWebServerRequest *request) {
    if (!ToFInitDone) {
      request->send(200, "text/plain", "ToF not initialized!");
    }
    if (boopMode == "APDS9960") {
      request->send(200, "text/plain", String(255 - apds.readProximity()));
    } else if (boopMode == "VL53L1X") {
      if (vl53.dataReady()) {
        request->send(200, "text/plain", String(vl53.distance()));
      }
      request->send(200, "text/plain", "Data not ready!");
    }
  });

  server.onNotFound([](AsyncWebServerRequest *request) {
    // #region agent log
    Serial.print(F("[DEBUG] 404 - Request not found: "));
    Serial.println(request->url().c_str());
    Serial.print(F("[DEBUG] Request method: "));
    Serial.println(request->method() == HTTP_GET ? "GET" : "OTHER");
    // #endregion
    if (request->url() == "/" && !LittleFS.exists("/index.html")) {
      // #region agent log
      Serial.println(F("[DEBUG] Root path requested but index.html missing - "
                       "filesystem not uploaded"));
      // #endregion
      request->send(404, "text/html",
                    "<html><body><h1>Filesystem Not Uploaded</h1>"
                    "<p>The web interface files are missing. Please upload the "
                    "filesystem image:</p>"
                    "<ol><li>In PlatformIO, expand 'Platform' dropdown</li>"
                    "<li>Click 'Upload Filesystem Image'</li>"
                    "<li>Wait for upload to complete</li>"
                    "<li>Refresh this page</li></ol>"
                    "</body></html>");
    } else {
      request->send(404, "text/plain", "Not found");
    }
  });
  ElegantOTA.begin(&server);
  // #region agent log
  Serial.println(F("[DEBUG] Starting web server..."));
  // #endregion
  server.begin();
  // #region agent log
  Serial.println(F("[DEBUG] Web server started"));
  Serial.print(F("[DEBUG] AP IP address: "));
  Serial.println(WiFi.softAPIP());
  // #endregion

  ElegantOTA.setAutoReboot(true);
}

//--------------------------------//Setup
void setup() {
  Serial.begin(115200);
  delay(100); // Give serial time to initialize

  // #region agent log
  Serial.println(F("\n\n[DEBUG] ========== SETUP STARTED =========="));
  Serial.println(F("[DEBUG] Serial communication initialized"));
  // #endregion

  pinMode(animBtn, INPUT_PULLDOWN);
  pinMode(0, INPUT_PULLUP);
  pinMode(fanPWM, OUTPUT);

  if (boopMode == "KY-032") {
    pinMode(T_in, INPUT_PULLUP);
    pinMode(T_en, OUTPUT);
  } else if ((boopMode == "Capac")) {
    pinMode(T_in, INPUT_PULLDOWN);
  }

  hwBtn.setDebounceTime(50);

  // #region agent log
  Serial.println(F("[DEBUG] Attempting to mount LittleFS..."));
  // #endregion
  if (!LittleFS.begin(true)) {
    Serial.println(
        F("[E] An Error has occurred while mounting LittleFS! Halting"));
    // #region agent log
    Serial.println(
        F("[DEBUG] LittleFS.begin() returned false - filesystem mount failed"));
    // #endregion
    while (1) {
    };
  }
  // #region agent log
  Serial.println(F("[DEBUG] LittleFS mounted successfully"));
  // List root directory files
  File root = LittleFS.open("/");
  if (root) {
    Serial.println(F("[DEBUG] Root directory opened, listing files:"));
    File file = root.openNextFile();
    int fileCount = 0;
    while (file) {
      fileCount++;
      Serial.print(F("[DEBUG] File found: "));
      Serial.println(file.name());
      file = root.openNextFile();
    }
    Serial.print(F("[DEBUG] Total files in root: "));
    Serial.println(fileCount);
    root.close();

    // Check specifically for index.html
    if (LittleFS.exists("/index.html")) {
      Serial.println(F("[DEBUG] index.html EXISTS in filesystem"));
      File indexFile = LittleFS.open("/index.html", "r");
      if (indexFile) {
        Serial.print(F("[DEBUG] index.html size: "));
        Serial.println(indexFile.size());
        indexFile.close();
      }
    } else {
      Serial.println(F("[DEBUG] index.html DOES NOT EXIST in filesystem"));
    }
  } else {
    Serial.println(F("[DEBUG] Failed to open root directory"));
  }
  // #endregion

  // Try PSRAM first, fallback to regular heap
  if (psramInit() && ESP.getFreePsram() != 0) {
    earsNow = (AnimNowEars *)ps_malloc(sizeof(AnimNowEars));
    visorNow = (AnimNowVisor *)ps_malloc(sizeof(AnimNowVisor));
    if (earsNow == NULL || visorNow == NULL) {
      // PSRAM allocation failed, use heap
      earsNow = (AnimNowEars *)malloc(sizeof(AnimNowEars));
      visorNow = (AnimNowVisor *)malloc(sizeof(AnimNowVisor));
    }
  } else {
    // No PSRAM available, use regular heap
    earsNow = (AnimNowEars *)malloc(sizeof(AnimNowEars));
    visorNow = (AnimNowVisor *)malloc(sizeof(AnimNowVisor));
  }

  if (earsNow == NULL || visorNow == NULL) {
    Serial.println(
        F("[E] Could not allocate memory for animations! Halting..."));
    while (1) {
    };
  }

  if (!cfg.load()) {
    Serial.println(F("[E] An Error has occurred while loading config file! "
                     "Loading defaults"));
    cfg.setDefault();
  }

  adc_oneshot_unit_init_cfg_t init_config = {
      .unit_id = ADC_UNIT_1,
      .ulp_mode = ADC_ULP_MODE_DISABLE,
  };
  ESP_ERROR_CHECK(adc_oneshot_new_unit(&init_config, &adc_handle));
  adc_oneshot_chan_cfg_t channel_config = {
      .atten = ADC_ATTEN_DB_12,
      .bitwidth = ADC_BITWIDTH_12,
  };
  ESP_ERROR_CHECK(
      adc_oneshot_config_channel(adc_handle, MICpin, &channel_config));

  ledcAttach(fanPWM, 25000, 8);   // suport Arduino 3.x
  ledcWrite(fanPWM, cfg.fanDuty); // Arduino 3.x core
  // ledcSetup(0, 25000, 8); //For Arduino 2.x
  // ledcAttachPin(fanPWM, 0); //For Arduino 2.x
  // ledcWrite(0, cfg.fanDuty); //for Arduino 2.x

  // #region agent log
  Serial.print(F("[DEBUG] Display type: "));
  Serial.println(visorType);
  // #endregion

  if (visorType == "WS2812") {
    // #region agent log
    Serial.println(F("[DEBUG] Initializing WS2812 visor LEDs..."));
    // #endregion
    ledController[0] =
        &FastLED.addLeds<WS2812B, DATA_PIN_VISOR, GRB>(visorLeds, visorLedsNum);
    // #region agent log
    Serial.println(F("[DEBUG] WS2812 visor LEDs initialized"));
    // #endregion
  } else if (visorType == "MAX72XX") {
    // #region agent log
    Serial.print(F("[DEBUG] Initializing MAX72XX matrices..."));
    Serial.print(F(" Devices: "));
    Serial.println(MAX72xx_DEVICES);
    Serial.print(F("[DEBUG] MAX72XX pins - MOSI: "));
    Serial.print(MAX_MOSI);
    Serial.print(F(", CLK: "));
    Serial.print(MAX_CLK);
    Serial.print(F(", CS: "));
    Serial.println(MAX_CS);
    // #endregion
    mx.begin();
    // #region agent log
    Serial.println(F("[DEBUG] MAX72XX matrices initialized"));
    Serial.print(F("[DEBUG] Library configured for "));
    Serial.print(MAX72xx_DEVICES);
    Serial.println(F(" devices"));
    // Try setting intensity and shutdown mode for all devices
    mx.control(MD_MAX72XX::SHUTDOWN,
               MD_MAX72XX::OFF); // Turn on all devices (OFF = not shutdown)
    mx.control(MD_MAX72XX::INTENSITY, 15);           // Set intensity
    mx.control(MD_MAX72XX::SCANLIMIT, 7);            // Scan all 8 rows
    mx.control(MD_MAX72XX::DECODE, MD_MAX72XX::OFF); // No BCD decoding
    mx.control(MD_MAX72XX::UPDATE, MD_MAX72XX::ON);
    mx.control(MD_MAX72XX::UPDATE, MD_MAX72XX::OFF);
    Serial.println(F("[DEBUG] MAX72XX control registers configured"));
    // Test display - turn on all LEDs briefly
    Serial.println(
        F("[DEBUG] Enabling TEST mode - all matrices should turn ON"));
    mx.control(MD_MAX72XX::TEST, MD_MAX72XX::ON);
    delay(1000); // Longer delay to observe
    Serial.println(F("[DEBUG] TEST mode ON - check which matrices are lit"));
    delay(1000);
    mx.control(MD_MAX72XX::TEST, MD_MAX72XX::OFF);
    Serial.println(F("[DEBUG] TEST mode OFF - all matrices should turn off"));
    delay(500);
    // Test each matrix individually - fill entire matrix to verify all matrices
    // work
    Serial.println(F("[DEBUG] Testing individual matrices..."));
    // First, clear all matrices
    mx.clear();
    mx.control(MD_MAX72XX::UPDATE, MD_MAX72XX::ON);
    mx.control(MD_MAX72XX::UPDATE, MD_MAX72XX::OFF);
    delay(500);

    // Test: Fill matrices 0, 1, 5, and 10 to verify addressing
    Serial.println(F("[DEBUG] Testing matrices 0, 1, 5, and 10..."));
    int testMatrices[] = {0, 1, 5, 10};
    for (int t = 0; t < 4; t++) {
      int testMatrix = testMatrices[t];
      Serial.print(F("[DEBUG] Filling matrix "));
      Serial.print(testMatrix);
      Serial.print(F(" (columns "));
      Serial.print(testMatrix * 8);
      Serial.print(F("-"));
      Serial.print((testMatrix * 8) + 7);
      Serial.println(F(")"));

      // Fill entire matrix
      for (int row = 0; row < 8; row++) {
        for (int col = 0; col < 8; col++) {
          int absoluteCol = (testMatrix * 8) + col;
          // #region agent log
          if (row == 0 && col == 0) {
            Serial.print(F("[DEBUG] Writing to row 0, col "));
            Serial.println(absoluteCol);
          }
          // #endregion
          mx.setPoint(row, absoluteCol, 1);
        }
      }
      mx.control(MD_MAX72XX::UPDATE, MD_MAX72XX::ON);
      mx.control(MD_MAX72XX::UPDATE, MD_MAX72XX::OFF);
      Serial.print(F("[DEBUG] Matrix "));
      Serial.print(testMatrix);
      Serial.println(F(" should now be fully lit"));
      delay(1000); // Wait to see if it lights up
    }

    // Verify library device count
    Serial.print(F("[DEBUG] Library getDeviceCount() returns: "));
    Serial.println(mx.getDeviceCount());
    Serial.print(F("[DEBUG] Library getColumnCount() returns: "));
    Serial.println(mx.getColumnCount());

    // Test using setRow() with GLOBAL update() - this should work for all
    // devices
    Serial.println(F("[DEBUG] Testing setRow() with GLOBAL update()..."));
    mx.clear();
    mx.update();
    for (int device = 0; device < mx.getDeviceCount(); device++) {
      // Write all pixels on to this device using setRow()
      for (int r = 0; r < 8; r++) {
        mx.setRow(device, r, 0xFF); // All pixels on
      }
      mx.update(); // Flush ALL device buffers (not just this one)
      Serial.print(F("[DEBUG] Device "));
      Serial.print(device);
      Serial.println(F(" filled with setRow() + GLOBAL update()"));
      delay(500);
      // Clear it
      for (int r = 0; r < 8; r++) {
        mx.setRow(device, r, 0x00);
      }
      mx.update();
    }

    // Test ALL devices at once
    Serial.println(F("[DEBUG] Testing ALL devices filled at once..."));
    mx.clear();
    // Write to ALL devices first
    for (int device = 0; device < mx.getDeviceCount(); device++) {
      for (int r = 0; r < 8; r++) {
        mx.setRow(device, r, 0xAA); // Checkerboard pattern
      }
    }
    // Then update ONCE
    mx.update();
    Serial.println(
        F("[DEBUG] All 11 devices should show checkerboard pattern"));
    delay(3000); // Long delay to observe

    // RAW SPI TEST - Fill ALL devices with SAME data (like TEST mode)
    Serial.println(F("[DEBUG] RAW SPI: Fill ALL 11 at once..."));
    mx.control(MD_MAX72XX::UPDATE, MD_MAX72XX::OFF);

    // Fill ALL devices with 0xFF (same command to ALL, like TEST mode)
    for (int reg = 1; reg <= 8; reg++) {
      digitalWrite(MAX_CS, LOW);
      for (int d = 0; d < 11; d++) {
        shiftOut(MAX_MOSI, MAX_CLK, MSBFIRST, reg);  // Same register
        shiftOut(MAX_MOSI, MAX_CLK, MSBFIRST, 0xFF); // Same data
      }
      digitalWrite(MAX_CS, HIGH);
      delayMicroseconds(10);
    }
    Serial.println(F("[DEBUG] ALL 11 should be fully lit!"));
    delay(3000);

    // Clear all
    for (int reg = 1; reg <= 8; reg++) {
      digitalWrite(MAX_CS, LOW);
      for (int d = 0; d < 11; d++) {
        shiftOut(MAX_MOSI, MAX_CLK, MSBFIRST, reg);
        shiftOut(MAX_MOSI, MAX_CLK, MSBFIRST, 0x00);
      }
      digitalWrite(MAX_CS, HIGH);
    }
    delay(500);

    // Test each device - try DIFFERENT d order
    Serial.println(F("[DEBUG] Testing each device (d=0 first)..."));
    for (int device = 0; device < 11; device++) {
      Serial.print(F("[DEBUG] Device "));
      Serial.println(device);
      for (int reg = 1; reg <= 8; reg++) {
        digitalWrite(MAX_CS, LOW);
        for (int d = 0; d < 11; d++) { // d=0 FIRST this time
          uint8_t opcode = (d == device) ? reg : 0x00;
          uint8_t data = (d == device) ? 0xFF : 0x00;
          shiftOut(MAX_MOSI, MAX_CLK, MSBFIRST, opcode);
          shiftOut(MAX_MOSI, MAX_CLK, MSBFIRST, data);
        }
        digitalWrite(MAX_CS, HIGH);
      }
      delay(400);
      // Clear
      for (int reg = 1; reg <= 8; reg++) {
        digitalWrite(MAX_CS, LOW);
        for (int d = 0; d < 11; d++) {
          shiftOut(MAX_MOSI, MAX_CLK, MSBFIRST, reg);
          shiftOut(MAX_MOSI, MAX_CLK, MSBFIRST, 0x00);
        }
        digitalWrite(MAX_CS, HIGH);
      }
    }
    Serial.println(F("[DEBUG] RAW SPI test complete"));

    // Re-enable library auto-update
    mx.control(MD_MAX72XX::UPDATE, MD_MAX72XX::ON);

    Serial.println(F("[DEBUG] Device order test complete"));
    // #endregion
  }
  if (earPresent || blushPresent) { // RMT4 2 controller fix
    ledController[1] = &FastLED.addLeds<WS2812B, DATA_PIN_EARS, GRB>(
        c2Leds, earLedsNum + blushLedsNum);
  }
  /*if(earPresent) {
    ledController[1] = &FastLED.addLeds<WS2812B, DATA_PIN_EARS, GRB>(earLeds,
  earLedsNum);
  }
  if(blushPresent) {
    ledController[2] = &FastLED.addLeds<WS2812B, DATA_PIN_BLUSH, RGB>(blushLeds,
  blushLedsNum);
  }*/
  FastLED.setCorrection(TypicalPixelString);
  FastLED.setDither(0);

  // #region agent log
  Serial.println(F("[DEBUG] About to call startWiFiWeb()..."));
  yield(); // Feed watchdog
  // #endregion
  startWiFiWeb();
  // #region agent log
  Serial.println(F("[DEBUG] startWiFiWeb() returned, continuing setup..."));
  yield(); // Feed watchdog
  // #endregion

  // #region agent log
  Serial.println(F("[DEBUG] About to call getFilesFunc()..."));
  // #endregion
  getFilesFunc();
  // #region agent log
  Serial.println(F("[DEBUG] getFilesFunc() returned"));
  // #endregion
  if (cfg.bleEna) { // you can disable BLE in config
    // #region agent log
    Serial.println(F("[DEBUG] BLE enabled, starting BLE..."));
    // #endregion
    if (!startBLE()) {
      Serial.println(F("[E] An Error has occurred while starting BLE!"));
    }
    // #region agent log
    Serial.println(F("[DEBUG] BLE start completed"));
    // #endregion
  } else {
    // #region agent log
    Serial.println(F("[DEBUG] BLE disabled, skipping"));
    // #endregion
  }

  // I2C things
  //  #region agent log
  Serial.println(F("[DEBUG] Setting I2C pins..."));
  // #endregion
  Wire.setPins(I2C_SDA, I2C_SCL);
  // #region agent log
  Serial.println(F("[DEBUG] I2C pins set"));
  Serial.println(F("[DEBUG] ========== HARDWARE INIT STATUS =========="));
  Serial.print(F("[DEBUG] Tilt enabled: "));
  Serial.println(cfg.tiltEna ? "YES" : "NO");
  Serial.print(F("[DEBUG] OLED enabled: "));
  Serial.println(cfg.oledEna ? "YES" : "NO");
  Serial.print(F("[DEBUG] INA219 present: "));
  Serial.println(INApresent ? "YES" : "NO");
  Serial.print(F("[DEBUG] Boop mode: "));
  Serial.println(boopMode);
  Serial.print(F("[DEBUG] Boop enabled: "));
  Serial.println(cfg.boopEna ? "YES" : "NO");
  Serial.println(F("[DEBUG] ==========================================="));
  yield();
  // #endregion

  if (cfg.tiltEna) {
    // #region agent log
    Serial.println(F("[DEBUG] Initializing LSM6DS3 tilt sensor..."));
    yield();
    // #endregion
    if (myIMU.begin()) {
      Serial.println(F("[E] An Error has occurred while initializing LSM!"));
      cfg.tiltEna = false;
    } else {
      tiltInitDone = true;
      // #region agent log
      Serial.println(F("[DEBUG] LSM6DS3 initialized successfully"));
      // #endregion
    }
    yield();
  }

  // #region agent log
  Serial.print(F("[DEBUG] OLED enabled: "));
  Serial.println(cfg.oledEna ? "YES" : "NO");
  // #endregion
  if (cfg.oledEna) {
    // #region agent log
    Serial.println(F("[DEBUG] Initializing OLED display..."));
    Serial.println(
        F("[DEBUG] NOTE: OLED not connected - disabling to prevent hang"));
    yield();
    // #endregion

    // Since OLED is not connected, disable it immediately to prevent I2C hang
    Serial.println(F("[I] OLED not connected - disabling OLED in config"));
    cfg.oledEna = false;
    cfg.save(); // Save config to disable OLED
    // #region agent log
    Serial.println(F("[DEBUG] OLED disabled - skipping initialization"));
    // #endregion
    yield();
  }

  // #region agent log
  Serial.print(F("[DEBUG] INA219 present: "));
  Serial.println(INApresent ? "YES" : "NO");
  Serial.print(F("[DEBUG] OLED init done: "));
  Serial.println(oledInitDone ? "YES" : "NO");
  // #endregion
  if (INApresent && oledInitDone) {
    // #region agent log
    Serial.println(F("[DEBUG] Initializing INA219..."));
    yield();
    // #endregion
    if (!ina219.begin()) {
      Serial.println(
          F("[E] An Error has occurred while initializing INA219 chip!"));
      INApresent = false;
    } else {
      ina219.setCalibration_16V_8A();
      // #region agent log
      Serial.println(F("[DEBUG] INA219 initialized successfully"));
      // #endregion
    }
    yield();
  }

  // #region agent log
  Serial.print(F("[DEBUG] Boop mode: "));
  Serial.println(boopMode);
  Serial.print(F("[DEBUG] Boop enabled: "));
  Serial.println(cfg.boopEna ? "YES" : "NO");
  // #endregion
  if (boopMode == "APDS9960" && cfg.boopEna) {
    // #region agent log
    Serial.println(F("[DEBUG] Initializing APDS9960..."));
    yield();
    // #endregion
    if (!apds.begin()) {
      cfg.boopEna = false;
      Serial.println(
          F("[E] An Error has occurred while initializing APDS9960 chip!"));
    } else {
      ToFInitDone = true;
      apds.enableProximity(true);
      // #region agent log
      Serial.println(F("[DEBUG] APDS9960 initialized successfully"));
      // #endregion
    }
    yield();
  } else if (boopMode == "VL53L1X" && cfg.boopEna) {
    // #region agent log
    Serial.println(F("[DEBUG] Initializing VL53L1X..."));
    yield();
    // #endregion
    if (!vl53.begin()) {
      cfg.boopEna = false;
      Serial.println(
          F("[E] An Error has occurred while initializing VL53L1X chip!"));
    } else {
      if (!vl53.startRanging()) {
        cfg.boopEna = false;
        Serial.println(F("[E] An Error has occurred while starting ranging "
                         "with VL53L1X chip!"));
      } else {
        ToFInitDone = true;
        vl53.setTimingBudget(50);
        // #region agent log
        Serial.println(F("[DEBUG] VL53L1X initialized successfully"));
        // #endregion
      }
    }
    yield();
  }

  // #region agent log
  Serial.println(F("[DEBUG] Starting 2s delay before animation load..."));
  unsigned long delayStart = millis();
  // #endregion
  while (millis() < 2000) {
    yield();
    // #region agent log
    if (millis() % 500 == 0 && millis() != delayStart) {
      Serial.print(F("[DEBUG] Delay progress: "));
      Serial.print(millis() - delayStart);
      Serial.println(F("ms"));
    }
    // #endregion
  }
  // #region agent log
  Serial.println(
      F("[DEBUG] 2s delay complete, proceeding to filesystem check..."));
  // #endregion

  // #region agent log
  Serial.println(F("[DEBUG] ========== FILESYSTEM STATUS CHECK =========="));
  Serial.print(F("[DEBUG] index.html exists: "));
  Serial.println(LittleFS.exists("/index.html") ? "YES" : "NO");
  Serial.print(F("[DEBUG] /anims directory exists: "));
  Serial.println(LittleFS.exists("/anims") ? "YES" : "NO");
  Serial.print(F("[DEBUG] default.json exists: "));
  Serial.println(LittleFS.exists("/anims/default.json") ? "YES" : "NO");

  // Count total files
  File rootCheck = LittleFS.open("/");
  if (rootCheck) {
    int totalFiles = 0;
    File fileCheck = rootCheck.openNextFile();
    while (fileCheck) {
      totalFiles++;
      fileCheck = rootCheck.openNextFile();
    }
    rootCheck.close();
    Serial.print(F("[DEBUG] Total files in filesystem: "));
    Serial.println(totalFiles);
    if (totalFiles == 0) {
      Serial.println(F("[DEBUG] WARNING: Filesystem is EMPTY! You need to "
                       "upload filesystem image!"));
    }
  }
  Serial.println(F("[DEBUG] =============================================="));
  // #endregion

  // #region agent log
  Serial.println(F("[DEBUG] About to call loadAnim('default.json')..."));
  // #endregion
  bool animLoadResult = loadAnim("default.json", "");
  // #region agent log
  Serial.print(F("[DEBUG] loadAnim returned: "));
  Serial.println(animLoadResult ? "SUCCESS" : "FAILED");
  // #endregion

  Serial.println("[I] Free heap: " + String(ESP.getFreeHeap()));
  if (ESP.getFreePsram() > 0) {
    Serial.println("[I] Free PSRAM: " + String(ESP.getFreePsram()));
  }

  // #region agent log
  Serial.println(F("[DEBUG] ========== SETUP COMPLETE =========="));
  Serial.println(F("[DEBUG] Entering main loop...\n"));
  // #endregion
}

//--------------------------------//Loop vars
String oldanim, boopoldanim;
bool FdisplayVisor = false, FdisplayBlush = false, FdisplayEar = false,
     booping = false, wasTilt = false, speechFirst = true,
     speechResetDone = false, speak = false, boopRea = false,
     remoteSign = false;
;
float zAx, yAx, finalMicAvg, avgMicArr[10];
int randomNum, boopRead, randomTimespan = 0, startIndex = 1, speaking = 0,
                         currentMicAvg = 0, btnNum = 0, currFade = 1;
unsigned long lastMillsEars = 0, lastMillsVisor = 0, lastMillsTilt = 0,
              laskSpeakCheck = 0, lastSpeak = 0, lastMillsBoop = 0,
              lastMillsSpeechAnim = 0, lastFLED = 0, vaStatLast = 0,
              btnPressTime = 0, tiltChange = 0, check0button = 0, looptime = 0,
              fadeTime = 0;
byte row = 0;

//--------------------------------//Visor bufferer
void setAllVisor(struct CRGB *ledArray, long ledColor, int visorFrame) {
  // #region agent log
  static unsigned long lastSetVisorDebug = 0;
  if (millis() - lastSetVisorDebug > 2000) {
    Serial.print(F("[DEBUG] setAllVisor called - frame: "));
    Serial.print(visorFrame);
    Serial.print(F(", segments: "));
    Serial.print(numOfSegm);
    Serial.print(F(", visorType: "));
    Serial.println(visorType);
    lastSetVisorDebug = millis();
  }
  // #endregion
  uint64_t tempSegment;
  // #region agent log
  static int lastLoggedSegment = -1;
  // #endregion
  // #region agent log
  static unsigned long lastSegmentDataLog = 0;
  bool shouldLogData =
      (millis() - lastSegmentDataLog > 2000); // Log every 2 seconds
  if (shouldLogData) {
    Serial.println(F("[DEBUG] ===== Segment Data Check ====="));
    for (int checkY = 0; checkY < numOfSegm && checkY < 11; checkY++) {
      uint64_t checkSegment = visorNow->frames[visorFrame].leds[checkY];
      Serial.print(F("[DEBUG] Segment "));
      Serial.print(checkY);
      Serial.print(F(" (matrix "));
      Serial.print(checkY);
      Serial.print(F("): data=0x"));
      Serial.print(checkSegment, HEX);
      Serial.print(F(" ("));
      // Count non-zero rows
      int nonZeroRows = 0;
      for (int checkI = 0; checkI < 8; checkI++) {
        uint8_t checkRow = (checkSegment >> checkI * 8) & 0xFF;
        if (checkRow != 0)
          nonZeroRows++;
      }
      Serial.print(nonZeroRows);
      Serial.print(F(" non-zero rows)"));
      if (checkSegment == 0) {
        Serial.print(F(" - EMPTY"));
      }
      Serial.println();
    }
    Serial.println(F("[DEBUG] =============================="));
    lastSegmentDataLog = millis();
  }
  // #endregion

  for (int y = 0; y < numOfSegm; y++) {
    tempSegment = visorNow->frames[visorFrame].leds[y];
    if (visorNow->isMouth[y] && speak &&
        randomNum == 0) { // if sets mouth and we are talking
      tempSegment = misc.speakMatrix(tempSegment);
    }
    if (visorType == "MAX72XX") {
      // For MAX72XX, use setRow() on specific device
      // DO NOT call update() here - wait until all segments are written
      if (y < MAX72xx_DEVICES) {
        // Write all 8 rows for this device using setRow()
        for (int i = 0; i < 8; i++) {
          row = (tempSegment >> i * 8) & 0xFF;
          mx.setRow(y, i, row); // Write row i to device y
        }
        // Don't update here! Will update all at once after loop
      } else {
        // #region agent log
        static bool loggedBoundsError = false;
        if (!loggedBoundsError) {
          Serial.print(F("[DEBUG] WARNING: Segment "));
          Serial.print(y);
          Serial.print(F(" exceeds device count (max: "));
          Serial.print(MAX72xx_DEVICES);
          Serial.println(F(")"));
          loggedBoundsError = true;
        }
        // #endregion
      }
    } else {
      // WS2812 path
      for (int i = 0; i < 8; i++) {
        row = (tempSegment >> i * 8) & 0xFF;
        for (int j = 0; j < 8; j++) {
          long tempColor = ledColor; // use given color
          if (ledColor == 0) {       // if given color == 0, use config color
            tempColor = cfg.visColor;
            if (visorNow->frames[visorFrame].fColor[y] !=
                0) { // if theres color then 0 in anim, use that
              tempColor = visorNow->frames[visorFrame].fColor[y];
            }
          }
          if (oldMatrixFix) {
            ledArray[(y * 64) + (i * 8) + ((i % 2 != 0) ? j : 7 - j)] =
                (bitRead(row, j))
                    ? tempColor
                    : CRGB::Black; // includes fix for bad rgbmatrix
          } else {
            ledArray[(y * 64) + (i * 8) + j] =
                (bitRead(row, j)) ? tempColor : CRGB::Black;
          }
        }
      }
    }
  }
  // After processing ALL segments, update all MAX72XX devices at once
  if (visorType == "MAX72XX") {
    mx.update(); // Flush all device buffers in one SPI transaction
  }
  // #region agent log
  static unsigned long lastProcessedLog = 0;
  if (millis() - lastProcessedLog > 1000) {
    Serial.print(F("[DEBUG] Processed all "));
    Serial.print(numOfSegm);
    Serial.print(F(" segments for frame "));
    Serial.print(visorFrame);
    Serial.print(F(", visorType: "));
    Serial.println(visorType);
    lastProcessedLog = millis();
  }
  // #endregion
  FdisplayVisor = true;
  currFade = 1;
}

void loop() {
  // #region agent log
  static bool firstLoop = true;
  if (firstLoop) {
    Serial.println(F("[DEBUG] ========== LOOP() STARTED =========="));
    firstLoop = false;
  }
  // #endregion

  ElegantOTA.loop();
  //--------------------------------//EAR Leds render
  if (earPresent) {
    if (earsNow->type == 0) { // custom
      if (lastMillsEars + earsNow->frames[currentEarsFrame - 1].timespan <=
              millis() ||
          instantReload) {
        lastMillsEars = millis();
        if (currentEarsFrame == earsNow->numOfFrames) {
          currentEarsFrame = 0;
        } // loop back to first frame if last frame
        for (int y = 0; y < earLedsNum; y++) {
          earLeds[y] = earsNow->frames[currentEarsFrame].ledColor[y];
        } // set ear leds
        currentEarsFrame++;
        FdisplayEar = true;
      }
    } else if (earsNow->type == 1) { // rainbow
      fill_rainbow(pixelBuffer, 4, millis() / cfg.rbSpeed, 255 / cfg.rbWidth);
      if (earLedsNum == 74) {
        for (int x = 0; x < earLedsNum; x++) {
          if (x < 16) {
            earLeds[x] = pixelBuffer[0];
            earLeds[x + 37] = pixelBuffer[0];
          } else if (x < 28) {
            earLeds[x] = pixelBuffer[1];
            earLeds[x + 37] = pixelBuffer[1];
          } else if (x < 36) {
            earLeds[x] = pixelBuffer[2];
            earLeds[x + 37] = pixelBuffer[2];
          } else if (x == 36) {
            earLeds[x] = pixelBuffer[3];
            earLeds[x + 37] = pixelBuffer[3];
          }
        }
      } else {
        for (int x = 0; x < earLedsNum; x++) {
          earLeds[x] = pixelBuffer[0];
        }
      }
      FdisplayEar = true;
    } else if (earsNow->type == 2) { // white_noise
      memset(noiseData, 0, earLedsNum);
      fill_raw_noise8(noiseData, earLedsNum, 2, 0, 50, millis() / 4);
      for (int x = 0; x < earLedsNum; x++) {
        earLeds[x] = ColorFromPalette(blackWhite, noiseData[x]);
      }
      FdisplayEar = true;
    } else if (earsNow->type == 3 &&
               earLedsNum == 74) { // corner_sabers - only 74 led mode
      if (lastFLED + cfg.rbSpeed < millis()) {
        lastFLED = millis();
        startIndex++;
        int tempIndex = startIndex;
        for (int x = 0; x < 18; x++) {
          pixelBuffer[x] =
              ColorFromPalette(RainbowStripeColors_p, tempIndex, 255, NOBLEND);
          tempIndex += 3;
        }
        for (int x = 0; x < 9; x++) {
          for (int y = 0; y < lookupDiag1[x].size(); y++) {
            earLeds[lookupDiag2[x][y] - 1] = pixelBuffer[x];
            earLeds[lookupDiag1[x][y] + 36] = pixelBuffer[x];
          }
        }
        FdisplayEar = true;
      }
    } else if (earsNow->type == 4) { // custom_glow
      fill_rainbow(pixelBuffer, 4, millis() / cfg.rbSpeed, 255 / cfg.rbWidth);
      for (int y = 0; y < earLedsNum; y++) {
        if (earsNow->frames[0].ledColor[y] == 0) {
          earLeds[y] = 0x000000;
        } else {
          earLeds[y] = pixelBuffer[0];
        }
      }
      FdisplayEar = true;
    } else if (earsNow->type == 5) {
    } // none
  }

  //--------------------------------//VISOR+BLUSH Leds render
  if (visorNow->type == 0 ||
      (visorNow->type == 1 && visorType == "MAX72XX")) { // custom
    if (lastMillsVisor + visorNow->frames[currentVisorFrame - 1].timespan <=
            millis() ||
        instantReload) {
      lastMillsVisor = millis();
      if (currentVisorFrame == visorNow->numOfFrames) {
        currentVisorFrame = 0;
      }
      setAllVisor(visorLedsNEW, 0, currentVisorFrame); // set visor leds
      if (blushPresent) {
        for (int x = 0; x < blushLedsNum; x++) {
          blushLeds[x] = visorNow->frames[currentVisorFrame].ledsBlush[x];
        } // set blush leds
        FdisplayBlush = true;
      }
      currentVisorFrame++;
      instantReload = false;
    }
  } else if (visorNow->type == 1 && visorType == "WS2812") { // all_rainbow
    if (lastMillsVisor + visorNow->frames[currentVisorFrame - 1].timespan <=
            millis() ||
        instantReload) {
      lastMillsVisor = millis();
      if (currentVisorFrame == visorNow->numOfFrames) {
        currentVisorFrame = 0;
      }
      currentVisorFrame++;
      instantReload = false;
    }
    fill_rainbow(visorPixelBuffer, 1, millis() / cfg.rbSpeed,
                 128 / cfg.rbWidth);
    setAllVisor(visorLeds,
                ((long)visorPixelBuffer[0].r << 16) |
                    ((long)visorPixelBuffer[0].g << 8) |
                    (long)visorPixelBuffer[0].b,
                currentVisorFrame - 1);
    if (blushPresent) {
      for (int x = 0; x < blushLedsNum; x++) {
        blushLeds[x] = visorNow->frames[currentVisorFrame - 1].ledsBlush[x];
      } // set blush leds
      FdisplayBlush = true;
    }
  }

  //--------------------------------//TILT
  if (lastMillsTilt + 100 <= millis() && cfg.tiltEna) {
    if (misc.isApproxEqual(myIMU.readFloatAccelX(), myIMU.readFloatAccelY(),
                           myIMU.readFloatAccelZ(), cfg.upX, cfg.upY, cfg.upZ,
                           cfg.tiltTol) &&
        !wasTilt) {
      Serial.println(F("[I] Tilt: UP!"));
      wasTilt = true;
      oldanim = currentAnim;
      tiltChange = millis();
      loadAnim(cfg.aUp, "");
    } else if (misc.isApproxEqual(myIMU.readFloatAccelX(),
                                  myIMU.readFloatAccelY(),
                                  myIMU.readFloatAccelZ(), cfg.tiltX, cfg.tiltY,
                                  cfg.tiltZ, cfg.tiltTol) &&
               !wasTilt) {
      Serial.println(F("[I] Tilt: Side!"));
      wasTilt = true;
      oldanim = currentAnim;
      tiltChange = millis();
      loadAnim(cfg.aTilt, "");
    } else if ((tiltChange + revertTilt < millis() ||
                misc.isApproxEqual(myIMU.readFloatAccelX(),
                                   myIMU.readFloatAccelY(),
                                   myIMU.readFloatAccelZ(), cfg.neutralX,
                                   cfg.neutralY, cfg.neutralZ, cfg.tiltTol)) &&
               wasTilt) {
      Serial.println(F("[I] Tilt: Neutral!"));
      wasTilt = false;
      loadAnim(oldanim, "");
    }
    lastMillsTilt = millis();
  } else if (!tiltInitDone && cfg.tiltEna) {
    if (myIMU.begin()) {
      Serial.println(F("[E] An Error has occurred while connecting to LSM!"));
      cfg.tiltEna = false;
    } else {
      tiltInitDone = true;
    }
  }

  // looptime = micros();
  //--------------------------------//SPEECH Detection
  if (cfg.speechEna) { //~~8.8ms qwq~~ nuuh 1.2 with 32samples
    int nvol = 0, micline = 0, rawInput = 0;
    for (int i = 0; i < 32; i++) {
      adc_oneshot_read(adc_handle, MICpin, &rawInput);
      micline = abs(rawInput - 512);
      nvol = max(micline, nvol);
    }
    if (currentMicAvg == 9) {
      currentMicAvg = 0;
    } else {
      avgMicArr[currentMicAvg++] = nvol;
    }
  }
  // Serial.println(">SPK1:"+String(micros()-looptime));
  // looptime = micros();

  if (cfg.speechEna && laskSpeakCheck + 10 <= millis()) {
    finalMicAvg = 0;
    for (int i = 0; i < 10; i++) {
      finalMicAvg += avgMicArr[i];
    }
    if (finalMicAvg / 10 > cfg.spTrig) {
      speaking++;
      lastSpeak = millis();
    }
    if (speaking > 4 && !speak) {
      speak = true;
      speechResetDone = false;
      if (cfg.oledEna && oledInitDone) {
        oled.speak(true);
      }
      Serial.println(F("[I] Speak"));
    }
    if (lastSpeak + 500 < millis() && speak) {
      speak = false;
      speechFirst = true;
      if (cfg.oledEna && oledInitDone) {
        oled.speak(false);
      }
      Serial.println(F("[I] unSpeak"));
      speaking = 0;
    }
    laskSpeakCheck = millis();
  }
  //--------------------------------//SPEECH Animation
  if (cfg.speechEna && speak &&
      lastMillsSpeechAnim + randomTimespan <= millis()) {
    randomTimespan = random(cfg.spMin, cfg.spMax);
    if (speechFirst == true) {
      randomNum = 0;
      speechFirst = false;
    } else {
      randomNum = random(2);
    }
    if (visorNow->type == 0) { // custom
      setAllVisor(visorLedsNEW, 0, currentVisorFrame - 1);
    }
    lastMillsSpeechAnim = millis();
  }
  //--------------------------------//SPEECH Reset frames
  if (!speechResetDone && !speak && lastMillsSpeechAnim + 800 < millis()) {
    if (visorNow->type == 0) { // custom
      setAllVisor(visorLedsNEW, 0, currentVisorFrame - 1);
    } else if (visorNow->type == 1) { // all_rainbow
      setAllVisor(visorLeds,
                  ((long)visorPixelBuffer[0].r << 16) |
                      ((long)visorPixelBuffer[0].g << 8) |
                      (long)visorPixelBuffer[0].b,
                  currentVisorFrame - 1);
    }
    speechResetDone = true;
  }

  //--------------------------------//Single button anim change
  hwBtn.loop();
  if (hwBtn.isPressed()) { // detect press
    btnPressTime = millis();
  }
  if (hwBtn.isReleased()) {
    if (millis() - btnPressTime < 1500) { // short press
      btnNum++;
      if (btnNum >= totalAnims) {
        btnNum = 0;
      } else {
        animToLoad = availAnims[btnNum];
      }
      Serial.println("Changing to " + availAnims[btnNum] +
                     ", amount of anims: " + String(totalAnims));
    }
  }

  //--------------------------------//BOOP Detection
  if (millis() > 200 && cfg.boopEna) {
    if (boopMode == "KY-032") {
      digitalWrite(T_en, HIGH);
      delayMicroseconds(210);
      if (booping == false && !digitalRead(T_in)) {
        delayMicroseconds(395);
        if (!digitalRead(T_in)) {
          Serial.println(F("[I] IR BOOP"));
          booping = true;
          boopoldanim = currentAnim;
          loadAnim(cfg.aBoop, "");
          lastMillsBoop = millis();
        }
        digitalWrite(T_en, LOW);
      } else if (booping == true && lastMillsBoop + 1000 < millis() &&
                 digitalRead(T_in)) {
        digitalWrite(T_en, LOW);
        Serial.println(F("[I] IR unBOOP"));
        booping = false;
        if (!wasTilt) {
          loadAnim(boopoldanim, "");
        }
      }
    } else if (boopMode == "Capac") {
      if (booping == false && digitalRead(T_in)) {
        delayMicroseconds(395);
        if (digitalRead(T_in)) {
          Serial.println(F("[I] Touch BOOP"));
          booping = true;
          boopoldanim = currentAnim;
          loadAnim(cfg.aBoop, "");
          lastMillsBoop = millis();
        }
      } else if (booping == true && lastMillsBoop + 1000 < millis() &&
                 !digitalRead(T_in)) {
        Serial.println(F("[I] Touch unBOOP"));
        booping = false;
        if (!wasTilt) {
          loadAnim(boopoldanim, "");
        }
      }
    } else if (boopMode == "APDS9960") {
      if (ToFInitDone) {
        if (booping == false && (255 - apds.readProximity()) < cfg.boopThresh) {
          Serial.println(F("[I] ToF BOOP"));
          booping = true;
          boopoldanim = currentAnim;
          loadAnim(cfg.aBoop, "");
          lastMillsBoop = millis();
        } else if (booping == true && lastMillsBoop + 1000 < millis() &&
                   (255 - apds.readProximity()) > cfg.boopThresh) {
          Serial.println(F("[I] ToF unBOOP"));
          booping = false;
          if (!wasTilt) {
            loadAnim(boopoldanim, "");
          }
        }
      } else {
        if (!apds.begin()) {
          cfg.boopEna = false;
          Serial.println(
              F("[E] An Error has occurred while initializing APDS9960 chip!"));
        } else {
          ToFInitDone = true;
          apds.enableProximity(true);
        }
      }
    } else if (boopMode == "VL53L1X") {
      if (ToFInitDone) {
        int16_t distance = -1;
        if (vl53.dataReady()) {
          distance = vl53.distance();
        }
        if (booping == false && distance < cfg.boopThresh && distance != -1) {
          Serial.println(F("[I] ToF BOOP"));
          booping = true;
          boopoldanim = currentAnim;
          loadAnim(cfg.aBoop, "");
          lastMillsBoop = millis();
        } else if (booping == true && lastMillsBoop + 1000 < millis() &&
                   distance > cfg.boopThresh && distance != -1) {
          Serial.println(F("[I] ToF unBOOP"));
          booping = false;
          if (!wasTilt) {
            loadAnim(boopoldanim, "");
          }
        }
      } else {
        if (!vl53.begin()) {
          cfg.boopEna = false;
          Serial.println(
              F("[E] An Error has occurred while initializing VL53L1X chip!"));
        } else {
          if (!vl53.startRanging()) {
            cfg.boopEna = false;
            Serial.println(F("[E] An Error has occurred while starting ranging "
                             "with VL53L1X chip!"));
          } else {
            ToFInitDone = true;
            vl53.setTimingBudget(50);
          }
        }
      }
    }
  }

  //--------------------------------//OLED routine, ~~10ms qwq~~, 1-5ms.. eh
  // better
  if (cfg.oledEna && oledInitDone && vaStatLast + 1000 < millis()) {
    // looptime = micros();
    if (INApresent) {
      oled.writeINA(ina219.getBusVoltage_V(), ina219.getCurrent_mA());
    }
    if (cfg.bleEna) {
      if (pServer->getConnectedCount() == 0) {
        remoteSign = !remoteSign;
        oled.remote(remoteSign);
      } else if (pServer->getConnectedCount() > 0 && remoteSign == false) {
        oled.remote(true);
        remoteSign = true;
      }
    } else if (!cfg.bleEna && remoteSign) {
      oled.remote(false);
      remoteSign = false;
    }
    vaStatLast = millis();
    // Serial.println(">OLED:"+String(micros()-looptime));
  }
  if (!oledInitDone && cfg.oledEna) {
    if (!oled.init(oledAddr, cfg.bOled, INApresent)) {
      Serial.println(
          F("[E] An Error has occurred while initializing SSD1306."));
      cfg.oledEna = false;
    } else {
      oledInitDone = true;
    }
  }

  if ((FdisplayEar || FdisplayBlush || FdisplayVisor)) {
    if (visorType == "WS2812") {
      if (FdisplayVisor) {
        if (visorNow->type == 0) {
          if (FADESTEPS == 0) { // just fading
            memcpy(visorLeds, visorLedsNEW, sizeof(CRGB) * visorLedsNum);
            ledController[0]->showLeds(cfg.bVisor);
            FdisplayVisor = false;
          } else if (fadeTime + (visorLedsNum * 0.03) < millis()) {
            for (uint16_t i = 0; i < visorLedsNum; i++) {
              visorLeds[i] = blend(visorLeds[i], visorLedsNEW[i],
                                   (currFade * 255) / FADESTEPS);
            }
            ledController[0]->showLeds(cfg.bVisor); // visor
            currFade++;
            if (currFade > FADESTEPS) {
              memcpy(visorLeds, visorLedsNEW, sizeof(CRGB) * visorLedsNum);
              FdisplayVisor = false;
              currFade = 1;
            }
          }
          /*for (uint8_t step = 1; step <= FADESTEPS; step++) {
            for (uint16_t i = 0; i < visorLedsNum; i++) {
              visorLeds[i] = blend(visorLeds[i], visorLedsNEW[i], (step * 255) /
          FADESTEPS);
            }
            ledController[0]->showLeds(cfg.bVisor); //visor
            delay(21);
          }
          memcpy(visorLeds, visorLedsNEW, sizeof(CRGB) * visorLedsNum);
          FdisplayVisor = false;*/
        } else {
          ledController[0]->showLeds(cfg.bVisor);
          FdisplayVisor = false;
        }
      }
    } else if (visorType == "MAX72XX") {
      if (FdisplayVisor) {
        // #region agent log
        static unsigned long lastDisplayDebug = 0;
        static int updateCount = 0;
        if (millis() - lastDisplayDebug > 1000) {
          Serial.print(F("[DEBUG] Updating MAX72XX display, intensity: "));
          Serial.print(cfg.bVisor);
          Serial.print(F(", update count: "));
          Serial.println(updateCount);
          lastDisplayDebug = millis();
        }
        updateCount++;
        // #endregion
        if (cfg.bVisor > 15) {
          cfg.bVisor = 15;
        }
        mx.control(MD_MAX72XX::INTENSITY, cfg.bVisor);
        // update(device) is already called per device in setAllVisor
        // Use update() to flush any remaining changes
        mx.update();
        FdisplayVisor = false;
      }
    }
    if (blushPresent && useRGBblush) {
      for (int i = 0; i < blushLedsNum; i++) {
        uint32_t temp = blushLeds[i].r;
        blushLeds[i].r = blushLeds[i].g;
        blushLeds[i].g = temp;
      }
    }
    if (earPresent && !blushPresent && FdisplayEar) { // RMT4 2 controllers fix
      for (int i = 0; i < earLedsNum; i++) {
        c2Leds[i] = earLeds[i];
      }
      ledController[1]->showLeds(cfg.bEar);
      FdisplayEar = false;
    } else if (blushPresent && !earPresent && FdisplayBlush) {
      for (int i = 0; i < blushLedsNum; i++) {
        c2Leds[i] = blushLeds[i];
      }
      ledController[1]->showLeds(cfg.bEar);
      FdisplayBlush = false;
    } else if (blushPresent && earPresent &&
               (FdisplayBlush || FdisplayEar)) { // ear-blush-ear
      for (int i = 0; i < (earLedsNum / 2); i++) {
        c2Leds[i] = earLeds[i];
      }
      for (int i = (earLedsNum / 2); i < (earLedsNum / 2) + blushLedsNum; i++) {
        c2Leds[i] = blushLeds[i - (earLedsNum / 2)];
      }
      for (int i = (earLedsNum / 2) + blushLedsNum;
           i < earLedsNum + blushLedsNum; i++) {
        c2Leds[i] = earLeds[i - blushLedsNum];
      }
      ledController[1]->showLeds(cfg.bEar);
      FdisplayEar = false;
      FdisplayBlush = false;
    }
    /*if(FdisplayEar && earPresent) {
      ledController[1]->showLeds(cfg.bEar); //ears
      FdisplayEar = false;
    }
    if(FdisplayBlush && blushPresent) {
      ledController[2]->showLeds(cfg.bBlush); //blush
      FdisplayBlush = false;
    }*/
  }

  // press boot button for 10sec to reset
  if (check0button + 10000 < millis() && check0button + 10500 > millis() &&
      digitalRead(0) == LOW) {
    Serial.println(F("[I] Resetting to defaults"));
    cfg.setDefault();
    delay(20);
    ESP.restart();
  } else if (digitalRead(0) == HIGH && check0button + 10000 > millis() &&
             check0button < millis()) {
    check0button = 0;
  } else if (digitalRead(0) == LOW && check0button + 10000 < millis() &&
             check0button < millis()) {
    check0button = millis();
  }

  if (animToLoad != "") {
    loadAnim(animToLoad, "");
    animToLoad = "";
    wasTilt = false;
    booping = false;
  }
}

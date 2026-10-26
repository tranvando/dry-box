/*
 * Tu say nhua in 3D — Arduino Nano
 * MOSFET 24V/15A + PTC, AHT10 buong, PTC analog cat an toan,
 * OLED 0.96" I2C, rotary encoder.
 *
 * Thu vien Arduino IDE: U8g2 (olikraus)
 */

#include <Wire.h>
#include <EEPROM.h>
#include <U8g2lib.h>
#include "config.h"

U8G2_SSD1306_128X64_NONAME_1_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);

enum MenuItem : uint8_t {
  MENU_TARGET_T = 0,
  MENU_TARGET_RH,
  MENU_HOURS,
  MENU_RUN,
  MENU_COUNT
};

enum UiMode : uint8_t { MODE_HOME, MODE_MENU, MODE_EDIT };

struct Settings {
  uint16_t magic;
  float targetC;
  float targetRh;
  uint16_t hours;
};

const uint16_t SETTINGS_MAGIC = 0xDB01;
const int EEPROM_ADDR = 0;

static Settings settings;
static UiMode uiMode = MODE_HOME;
static uint8_t menuIndex = 0;

static volatile int8_t encDelta = 0;
static bool lastClk = HIGH;
static bool lastSw = HIGH;
static unsigned long swDownMs = 0;
static bool swHandled = false;

static float chamberC = NAN;
static float chamberRh = NAN;
static float heaterC = NAN;
static bool ahtOk = false;
static bool heaterOk = false;
static bool heatOn = false;
static bool running = false;
static bool safetyTrip = false;
static char statusMsg[22] = "SAN SANG";

static unsigned long runStartMs = 0;
static unsigned long lastSenseMs = 0;
static unsigned long lastDrawMs = 0;
static unsigned long lastAhtOkMs = 0;
static unsigned long bootMs = 0;
static uint8_t ptcFailCount = 0;

static void onEncClk() {
  bool clk = digitalRead(PIN_ENC_CLK);
  bool dt = digitalRead(PIN_ENC_DT);
  if (clk == LOW && lastClk == HIGH) {
    encDelta += (dt == HIGH) ? 1 : -1;
  }
  lastClk = clk;
}

static Settings defaultSettings() {
  Settings s;
  s.magic = SETTINGS_MAGIC;
  s.targetC = DEFAULT_TARGET_C;
  s.targetRh = DEFAULT_TARGET_RH;
  s.hours = DEFAULT_HOURS;
  return s;
}

static void loadSettings() {
  EEPROM.get(EEPROM_ADDR, settings);
  if (settings.magic != SETTINGS_MAGIC ||
      settings.targetC < TARGET_T_MIN || settings.targetC > TARGET_T_MAX ||
      settings.targetRh < TARGET_RH_MIN || settings.targetRh > TARGET_RH_MAX ||
      settings.hours < 1 || settings.hours > MAX_HOURS) {
    settings = defaultSettings();
  }
}

static void saveSettings() {
  settings.magic = SETTINGS_MAGIC;
  EEPROM.put(EEPROM_ADDR, settings);
}

static bool aht10Init() {
  Wire.beginTransmission(AHT10_ADDR);
  if (Wire.endTransmission() != 0) return false;
  delay(40);
  Wire.beginTransmission(AHT10_ADDR);
  Wire.write(0xBE);
  Wire.write(0x08);
  Wire.write(0x00);
  if (Wire.endTransmission() != 0) return false;
  delay(20);
  return true;
}

static bool aht10Read(float &tC, float &rh) {
  Wire.beginTransmission(AHT10_ADDR);
  Wire.write(0xAC);
  Wire.write(0x33);
  Wire.write(0x00);
  if (Wire.endTransmission() != 0) return false;
  delay(80);

  if (Wire.requestFrom((int)AHT10_ADDR, 6) != 6) return false;
  uint8_t d[6];
  for (uint8_t i = 0; i < 6; i++) d[i] = Wire.read();
  if (d[0] & 0x80) return false;

  uint32_t rawH = ((uint32_t)d[1] << 12) | ((uint32_t)d[2] << 4) | (d[3] >> 4);
  uint32_t rawT = (((uint32_t)d[3] & 0x0F) << 16) | ((uint32_t)d[4] << 8) | d[5];
  rh = rawH * 100.0f / 1048576.0f;
  tC = rawT * 200.0f / 1048576.0f - 50.0f;
  if (rh < 0) rh = 0;
  if (rh > 100) rh = 100;
  return (tC > -20 && tC < 120);
}

// Beta: R = R25 * exp(B*(1/T - 1/T0)), T Kelvin
static float ptcResistanceOhm() {
  int raw = analogRead(PIN_PTC_ADC);
  float v = raw * (VCC_ADC / 1023.0f);
  if (v < 0.05f) return 1e9f;
  if (v > VCC_ADC - 0.05f) return 0.1f;
  return R_FIXED_OHM * v / (VCC_ADC - v);
}

static float ptcTempC() {
  float r = ptcResistanceOhm();
  if (r < 50.0f || r > 2e6f) return NAN;
  float invT = (1.0f / T0_KELVIN) + (log(r / PTC_R25_OHM) / PTC_BETA);
  return (1.0f / invT) - 273.15f;
}

static void setHeater(bool on) {
  heatOn = on;
  digitalWrite(PIN_MOSFET, on ? HIGH : LOW);
}

static void tripSafety(const char *msg) {
  safetyTrip = true;
  running = false;
  setHeater(false);
  strncpy(statusMsg, msg, sizeof(statusMsg) - 1);
  statusMsg[sizeof(statusMsg) - 1] = '\0';
}

static void updateControl() {
  heaterC = ptcTempC();
  heaterOk = !isnan(heaterC) && heaterC > -10 && heaterC < 180;
  if (heaterOk) ptcFailCount = 0;
  else if (ptcFailCount < 10) ptcFailCount++;

  ahtOk = aht10Read(chamberC, chamberRh);
  if (ahtOk) lastAhtOkMs = millis();

  bool warmed = (millis() - bootMs) > 2000;
  if (warmed && ptcFailCount >= 3) {
    tripSafety("LOI CAM BIEN PTC");
    return;
  }
  if (!heaterOk) {
    setHeater(false);
    return;
  }
  if (heaterC >= HEATER_CUTOFF_C) {
    tripSafety("CAT PTC NONG");
    return;
  }
  if (safetyTrip && heaterC < HEATER_RECOVER_C && heaterOk) {
    // Chi bo trip PTC khi nguoi dung bam Start lai; van giu cat cho den khi reset bang tay.
  }

  if (!ahtOk && (millis() - lastAhtOkMs) > SENSOR_FAIL_MS) {
    tripSafety("LOI AHT10");
    return;
  }

  if (ahtOk && chamberC >= CHAMBER_MAX_C) {
    tripSafety("CAT BUONG NONG");
    return;
  }

  if (!running || safetyTrip) {
    setHeater(false);
    if (!safetyTrip && !running) strncpy(statusMsg, "DUNG", sizeof(statusMsg));
    return;
  }

  unsigned long runMs = (unsigned long)settings.hours * 3600000UL;
  if (millis() - runStartMs >= runMs) {
    running = false;
    setHeater(false);
    strncpy(statusMsg, "XONG", sizeof(statusMsg));
    return;
  }

  bool needHeat = false;
  if (ahtOk) {
    if (chamberC < settings.targetC - HYST_C) needHeat = true;
    else if (chamberC > settings.targetC + 0.3f) needHeat = false;
    else needHeat = heatOn;

    if (chamberRh > settings.targetRh + 3.0f && chamberC < settings.targetC + 2.0f) {
      if (chamberC < settings.targetC + 0.5f) needHeat = true;
    }
  }

  if (heaterC > HEATER_RECOVER_C + 5.0f && heaterC > settings.targetC + 20.0f) {
    needHeat = false;
  }

  setHeater(needHeat);
  strncpy(statusMsg, needHeat ? "DANG SAY" : "GIU NHIET", sizeof(statusMsg));
}

static int8_t consumeEncoder() {
  noInterrupts();
  int8_t d = encDelta;
  encDelta = 0;
  interrupts();
  return d;
}

static bool consumeClick() {
  bool sw = digitalRead(PIN_ENC_SW);
  bool clicked = false;
  if (lastSw == HIGH && sw == LOW) {
    swDownMs = millis();
    swHandled = false;
  }
  if (lastSw == LOW && sw == HIGH && !swHandled) {
    if (millis() - swDownMs < 800) clicked = true;
  }
  if (sw == LOW && !swHandled && (millis() - swDownMs) > 1200) {
    swHandled = true;
    uiMode = MODE_HOME;
  }
  lastSw = sw;
  return clicked;
}

static void applyEncoder(int8_t d) {
  if (d == 0) return;
  if (uiMode == MODE_HOME) {
    uiMode = MODE_MENU;
    return;
  }
  if (uiMode == MODE_MENU) {
    int8_t n = (int8_t)menuIndex + (d > 0 ? 1 : -1);
    if (n < 0) n = MENU_COUNT - 1;
    if (n >= MENU_COUNT) n = 0;
    menuIndex = (uint8_t)n;
    return;
  }

  switch (menuIndex) {
    case MENU_TARGET_T:
      settings.targetC += (d > 0 ? 1.0f : -1.0f);
      if (settings.targetC < TARGET_T_MIN) settings.targetC = TARGET_T_MIN;
      if (settings.targetC > TARGET_T_MAX) settings.targetC = TARGET_T_MAX;
      break;
    case MENU_TARGET_RH:
      settings.targetRh += (d > 0 ? 1.0f : -1.0f);
      if (settings.targetRh < TARGET_RH_MIN) settings.targetRh = TARGET_RH_MIN;
      if (settings.targetRh > TARGET_RH_MAX) settings.targetRh = TARGET_RH_MAX;
      break;
    case MENU_HOURS:
      if (d > 0 && settings.hours < MAX_HOURS) settings.hours++;
      if (d < 0 && settings.hours > 1) settings.hours--;
      break;
    default:
      break;
  }
}

static void applyClick() {
  if (uiMode == MODE_HOME) {
    uiMode = MODE_MENU;
    return;
  }
  if (uiMode == MODE_MENU) {
    if (menuIndex == MENU_RUN) {
      if (safetyTrip) {
        safetyTrip = false;
        strncpy(statusMsg, "SAN SANG", sizeof(statusMsg));
      }
      running = !running;
      if (running) {
        runStartMs = millis();
        strncpy(statusMsg, "DANG SAY", sizeof(statusMsg));
      } else {
        setHeater(false);
        strncpy(statusMsg, "DUNG", sizeof(statusMsg));
      }
      uiMode = MODE_HOME;
    } else {
      uiMode = MODE_EDIT;
    }
    return;
  }
  saveSettings();
  uiMode = MODE_MENU;
}

static void remainHms(char *buf, size_t n) {
  if (!running) {
    snprintf(buf, n, "%uh", settings.hours);
    return;
  }
  unsigned long total = (unsigned long)settings.hours * 3600000UL;
  unsigned long left = 0;
  unsigned long elapsed = millis() - runStartMs;
  if (elapsed < total) left = (total - elapsed) / 1000UL;
  unsigned int h = left / 3600;
  unsigned int m = (left % 3600) / 60;
  snprintf(buf, n, "%u:%02u", h, m);
}

static void drawHome() {
  char line[24];
  char tbuf[8];
  u8g2.setFont(u8g2_font_6x12_tf);
  u8g2.drawStr(0, 10, "TU SAY NHUA 3D");

  if (ahtOk) snprintf(line, sizeof(line), "Buong %4.1fC  %4.1f%%", chamberC, chamberRh);
  else snprintf(line, sizeof(line), "Buong ---  ---");
  u8g2.drawStr(0, 24, line);

  if (heaterOk) dtostrf(heaterC, 4, 1, tbuf);
  else strncpy(tbuf, "---", sizeof(tbuf));
  snprintf(line, sizeof(line), "PTC  %sC", tbuf);
  u8g2.drawStr(0, 36, line);

  char rem[8];
  remainHms(rem, sizeof(rem));
  snprintf(line, sizeof(line), "Dat %4.0fC %4.0f%% %s", settings.targetC, settings.targetRh, rem);
  u8g2.drawStr(0, 48, line);

  snprintf(line, sizeof(line), "%s %s", heatOn ? "HEAT" : "OFF ", statusMsg);
  u8g2.drawStr(0, 62, line);
}

static void drawMenu() {
  u8g2.setFont(u8g2_font_6x12_tf);
  u8g2.drawStr(0, 10, uiMode == MODE_EDIT ? "CHINH GIA TRI" : "MENU  (giu = ve)");

  for (uint8_t i = 0; i < MENU_COUNT; i++) {
    char line[24];
    const char *mark = (i == menuIndex) ? ">" : " ";
    if (i == MENU_TARGET_T) snprintf(line, sizeof(line), "%s T  %4.0f C", mark, settings.targetC);
    else if (i == MENU_TARGET_RH) snprintf(line, sizeof(line), "%s RH %4.0f %%", mark, settings.targetRh);
    else if (i == MENU_HOURS) snprintf(line, sizeof(line), "%s t  %u h", mark, settings.hours);
    else snprintf(line, sizeof(line), "%s %s", mark, running ? "Dang say -> Dung" : "Dung -> Start");
    u8g2.drawStr(0, 24 + i * 11, line);
  }
}

static void drawUi() {
  u8g2.firstPage();
  do {
    if (uiMode == MODE_HOME) drawHome();
    else drawMenu();
  } while (u8g2.nextPage());
}

void setup() {
  pinMode(PIN_MOSFET, OUTPUT);
  digitalWrite(PIN_MOSFET, LOW);
  pinMode(PIN_PTC_ADC, INPUT);
  pinMode(PIN_ENC_CLK, INPUT_PULLUP);
  pinMode(PIN_ENC_DT, INPUT_PULLUP);
  pinMode(PIN_ENC_SW, INPUT_PULLUP);

  lastClk = digitalRead(PIN_ENC_CLK);
  attachInterrupt(digitalPinToInterrupt(PIN_ENC_CLK), onEncClk, CHANGE);

  Wire.begin();
  Wire.setClock(100000);

  u8g2.begin();
  loadSettings();

  if (!aht10Init()) {
    strncpy(statusMsg, "LOI AHT10", sizeof(statusMsg));
  }
  lastAhtOkMs = millis();
  bootMs = millis();
}

void loop() {
  applyEncoder(consumeEncoder());
  if (consumeClick()) applyClick();

  unsigned long now = millis();
  if (now - lastSenseMs >= 400) {
    lastSenseMs = now;
    updateControl();
  }
  if (now - lastDrawMs >= 200) {
    lastDrawMs = now;
    drawUi();
  }
}

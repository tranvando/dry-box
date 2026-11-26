/*
 * 3D-filament dryer — Arduino Nano
 * D3 is active-high: HIGH turns the PTC on, LOW turns it off.
 * AHT10 reads the chamber. The NTC on A0 is the heater safety sensor.
 * 0.96" I2C OLED and a rotary encoder.
 *
 * Arduino IDE library: U8g2 by olikraus.
 */

#include <Wire.h>
#include <EEPROM.h>
#include <U8g2lib.h>
#include "config.h"

U8G2_SSD1306_128X64_NONAME_1_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);

enum MenuItem : uint8_t {
  MENU_MAT = 0,
  MENU_TARGET_T,
  MENU_TARGET_RH,
  MENU_HOURS,
  MENU_CUTOFF,
  MENU_PULSE,
  MENU_RUN,
  MENU_COUNT
};

enum Material : uint8_t { MAT_PLA = 0, MAT_PETG, MAT_CUSTOM, MAT_COUNT };

enum UiMode : uint8_t { MODE_HOME, MODE_MENU, MODE_EDIT };

struct Settings {
  uint16_t magic;
  float targetC;
  float targetRh;
  uint16_t hours;
  float cutoffC;
  uint8_t material;
};

const uint16_t SETTINGS_MAGIC = 0xDB01;
const int EEPROM_ADDR = 0;

static Settings settings;
static UiMode uiMode = MODE_HOME;
static uint8_t menuIndex = 0;

static volatile int8_t encDelta = 0;
static volatile int8_t encAccum = 0;
static bool lastClk = HIGH;
static bool btnClicked = false;
static bool btnEdge = false;
static unsigned long ignoreEncUntil = 0;
static volatile uint8_t swIdle = HIGH;
static volatile uint8_t swLevel = HIGH;
static volatile uint8_t swRaw = HIGH;
static volatile uint8_t swStable = HIGH;
static volatile unsigned long swRawMs = 0;
static volatile unsigned long swDownMs = 0;
static volatile uint8_t swDown = 0;
static volatile uint8_t swHoldSent = 0;
static volatile uint8_t swHoldFlag = 0;
static volatile uint8_t swClicks = 0;

static void serviceButton();

static float chamberC = NAN;
static float chamberRh = NAN;
static float heaterC = NAN;
static bool ahtOk = false;
static bool heaterOk = false;
static bool heatOn = false;
static bool running = false;
static bool ptcPulse = false;
static unsigned long ptcPulseStart = 0;
static bool safetyTrip = false;
static char statusMsg[22] = "READY";

static unsigned long runStartMs = 0;
static unsigned long lastSenseMs = 0;
static unsigned long lastDrawMs = 0;
static unsigned long lastAhtOkMs = 0;
static unsigned long lastInputMs = 0;
static unsigned long bootMs = 0;
static bool screenOff = false;
static uint8_t ptcFailCount = 0;

static void onEncClk() {
  bool clk = digitalRead(PIN_ENC_CLK);
  bool dt = digitalRead(PIN_ENC_DT);
  if (clk == lastClk) return;
  encAccum += (clk == dt) ? -1 : 1;
  lastClk = clk;
  if (encAccum >= 2) {
    encDelta++;
    encAccum = 0;
  } else if (encAccum <= -2) {
    encDelta--;
    encAccum = 0;
  }
}

static Settings defaultSettings() {
  Settings s;
  s.magic = SETTINGS_MAGIC;
  s.targetC = DEFAULT_TARGET_C;
  s.targetRh = DEFAULT_TARGET_RH;
  s.hours = DEFAULT_HOURS;
  s.cutoffC = DEFAULT_CUTOFF_C;
  s.material = MAT_PLA;
  return s;
}

static bool nearTemp(float a, float b) {
  return a > b - 0.5f && a < b + 0.5f;
}

static void syncMaterialFromTemp() {
  if (nearTemp(settings.targetC, PLA_TARGET_C)) settings.material = MAT_PLA;
  else if (nearTemp(settings.targetC, PETG_TARGET_C)) settings.material = MAT_PETG;
  else settings.material = MAT_CUSTOM;
}

static void applyMaterial(uint8_t mat) {
  settings.material = mat;
  if (mat == MAT_PLA) settings.targetC = PLA_TARGET_C;
  else if (mat == MAT_PETG) settings.targetC = PETG_TARGET_C;
}

static const char *materialName(uint8_t mat) {
  if (mat == MAT_PLA) return "PLA";
  if (mat == MAT_PETG) return "PETG";
  return "Cust";
}

static void loadSettings() {
  EEPROM.get(EEPROM_ADDR, settings);
  bool coreOk = settings.magic == SETTINGS_MAGIC &&
      settings.targetC >= TARGET_T_MIN && settings.targetC <= TARGET_T_MAX &&
      settings.targetRh >= TARGET_RH_MIN && settings.targetRh <= TARGET_RH_MAX &&
      settings.hours >= 1 && settings.hours <= MAX_HOURS;
  if (!coreOk) {
    settings = defaultSettings();
    return;
  }
  if (!(settings.cutoffC >= CUTOFF_T_MIN && settings.cutoffC <= CUTOFF_T_MAX)) {
    settings.cutoffC = DEFAULT_CUTOFF_C;
  }
  if (settings.material >= MAT_COUNT) syncMaterialFromTemp();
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
  unsigned long waitStart = millis();
  while (millis() - waitStart < 80) serviceButton();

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

// Beta model: R = R25 * exp(B * (1/T - 1/T0)), T in kelvin.
static float ptcResistanceOhm() {
  int raw = analogRead(PIN_NTC_ADC);
  float v = raw * (VCC_ADC / 1023.0f);
  if (v < 0.05f) return 1e9f;
  if (v > VCC_ADC - 0.05f) return 0.1f;
  return R_FIXED_OHM * (VCC_ADC - v) / v;
}

static float ptcTempC() {
  float r = ptcResistanceOhm();
  if (r < 50.0f || r > 2e6f) return NAN;
  float invT = (1.0f / T0_KELVIN) + (log(r / NTC_R25_OHM) / NTC_BETA);
  return (1.0f / invT) - 273.15f;
}

static void setHeater(bool on) {
  heatOn = on;
  digitalWrite(PIN_MOSFET, on ? HIGH : LOW);
}

static unsigned int ptcPulseLeftSec() {
  if (!ptcPulse) return 0;
  unsigned long elapsed = millis() - ptcPulseStart;
  if (elapsed >= PTC_AUTO_OFF_MS) return 0;
  return (unsigned int)((PTC_AUTO_OFF_MS - elapsed) / 1000UL);
}

static void startOrResetPtcPulse() {
  bool restart = ptcPulse;
  if (running) running = false;
  ptcPulse = true;
  ptcPulseStart = millis();
  setHeater(true);
  strncpy(statusMsg, restart ? "PTC RST" : "PTC ON", sizeof(statusMsg));
  statusMsg[sizeof(statusMsg) - 1] = '\0';
  Serial.println(restart ? F("PTC timer reset") : F("PTC timer start"));
}

static void wakeScreen() {
  lastInputMs = millis();
  if (!screenOff) return;
  screenOff = false;
  u8g2.setPowerSave(0);
  lastDrawMs = 0;
}

static void tripSafety(const char *msg) {
  bool fresh = !safetyTrip;
  safetyTrip = true;
  running = false;
  ptcPulse = false;
  setHeater(false);
  strncpy(statusMsg, msg, sizeof(statusMsg) - 1);
  statusMsg[sizeof(statusMsg) - 1] = '\0';
  if (fresh) wakeScreen();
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
    tripSafety("NTC FAIL");
    return;
  }
  if (!heaterOk) {
    ptcPulse = false;
    setHeater(false);
    return;
  }
  bool ptcHold = heaterC >= settings.cutoffC
      || (!heatOn && heaterC > settings.cutoffC - CUTOFF_RECOVER_DROP);

  if (!ahtOk && (millis() - lastAhtOkMs) > SENSOR_FAIL_MS) {
    tripSafety("AHT10 FAIL");
    return;
  }

  if (ahtOk && chamberC >= CHAMBER_MAX_C) {
    tripSafety("CHAMBER HOT");
    return;
  }

  if (ptcPulse) {
    unsigned long elapsed = millis() - ptcPulseStart;
    if (elapsed >= PTC_AUTO_OFF_MS) {
      ptcPulse = false;
      setHeater(false);
      strncpy(statusMsg, "PTC OFF", sizeof(statusMsg));
      statusMsg[sizeof(statusMsg) - 1] = '\0';
      Serial.println(F("PTC auto off"));
      return;
    }
    if (ptcHold) {
      setHeater(false);
      strncpy(statusMsg, "COOL", sizeof(statusMsg));
      return;
    }
    setHeater(true);
    snprintf(statusMsg, sizeof(statusMsg), "PTC %us", ptcPulseLeftSec());
    return;
  }

  if (!running || safetyTrip) {
    setHeater(false);
    if (!safetyTrip && !running) strncpy(statusMsg, "STOP", sizeof(statusMsg));
    return;
  }

  unsigned long runMs = (unsigned long)settings.hours * 3600000UL;
  if (millis() - runStartMs >= runMs) {
    running = false;
    setHeater(false);
    strncpy(statusMsg, "DONE", sizeof(statusMsg));
    wakeScreen();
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

  if (ptcHold) needHeat = false;

  setHeater(needHeat);
  strncpy(statusMsg, ptcHold ? "COOL" : (needHeat ? "DRYING" : "HOLD"), sizeof(statusMsg));
}

static int8_t consumeEncoder() {
  noInterrupts();
  int8_t d = encDelta;
  encDelta = 0;
  interrupts();
  return d;
}

ISR(TIMER2_COMPA_vect) {
  uint8_t raw = (PIND & (1 << PD5)) ? HIGH : LOW;
  unsigned long now = millis();
  swLevel = raw;
  if (raw != swRaw) {
    swRaw = raw;
    swRawMs = now;
    return;
  }
  if (now - swRawMs < 20) return;
  if (raw == swStable) {
    if (swDown && !swHoldSent && now - swDownMs >= 1000) {
      swHoldSent = 1;
      swHoldFlag = 1;
    }
    return;
  }
  swStable = raw;
  if (raw != swIdle) {
    swDown = 1;
    swHoldSent = 0;
    swDownMs = swRawMs;
    encDelta = 0;
    encAccum = 0;
  } else if (swDown) {
    swDown = 0;
    if (!swHoldSent) swClicks++;
  }
}

static void serviceButton() {
  uint8_t clicks;
  uint8_t hold;
  uint8_t down;
  noInterrupts();
  clicks = swClicks;
  swClicks = 0;
  hold = swHoldFlag;
  swHoldFlag = 0;
  down = swDown;
  interrupts();
  if (down) ignoreEncUntil = millis() + 300;
  if (clicks) {
    btnEdge = true;
    ignoreEncUntil = millis() + 300;
    if (!screenOff) btnClicked = true;
  }
  if (hold) {
    btnEdge = true;
    if (!screenOff) uiMode = MODE_HOME;
  }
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
    case MENU_MAT: {
      int8_t m = (settings.material == MAT_PETG) ? 1 : 0;
      m += (d > 0 ? 1 : -1);
      if (m < 0) m = 0;
      if (m > 1) m = 1;
      applyMaterial((uint8_t)m);
      break;
    }
    case MENU_TARGET_T:
      settings.targetC += (d > 0 ? 1.0f : -1.0f);
      if (settings.targetC < TARGET_T_MIN) settings.targetC = TARGET_T_MIN;
      if (settings.targetC > TARGET_T_MAX) settings.targetC = TARGET_T_MAX;
      syncMaterialFromTemp();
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
    case MENU_CUTOFF:
      settings.cutoffC += (d > 0 ? 1.0f : -1.0f);
      if (settings.cutoffC < CUTOFF_T_MIN) settings.cutoffC = CUTOFF_T_MIN;
      if (settings.cutoffC > CUTOFF_T_MAX) settings.cutoffC = CUTOFF_T_MAX;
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
    if (menuIndex == MENU_PULSE) {
      if (!safetyTrip) startOrResetPtcPulse();
      uiMode = MODE_HOME;
    } else if (menuIndex == MENU_RUN) {
      ptcPulse = false;
      if (safetyTrip) {
        safetyTrip = false;
        strncpy(statusMsg, "READY", sizeof(statusMsg));
      }
      running = !running;
      if (running) {
        runStartMs = millis();
        strncpy(statusMsg, "DRYING", sizeof(statusMsg));
      } else {
        setHeater(false);
        strncpy(statusMsg, "STOP", sizeof(statusMsg));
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
  char n1[8];
  char n2[8];
  u8g2.setFont(u8g2_font_6x12_tf);
  u8g2.drawStr(0, 10, "FILAMENT DRYER");

  if (ahtOk) {
    dtostrf(chamberC, 4, 1, n1);
    dtostrf(chamberRh, 4, 1, n2);
    snprintf(line, sizeof(line), "Box %sC %s%%", n1, n2);
  } else {
    snprintf(line, sizeof(line), "Box ---  ---");
  }
  u8g2.drawStr(0, 24, line);

  if (heaterOk) dtostrf(heaterC, 4, 1, tbuf);
  else strncpy(tbuf, "---", sizeof(tbuf));
  dtostrf(settings.cutoffC, 3, 0, n1);
  snprintf(line, sizeof(line), "PTC %s/%sC", tbuf, n1);
  u8g2.drawStr(0, 36, line);

  char rem[8];
  remainHms(rem, sizeof(rem));
  dtostrf(settings.targetC, 2, 0, n1);
  dtostrf(settings.targetRh, 2, 0, n2);
  snprintf(line, sizeof(line), "%-4s %sC %s%% %s", materialName(settings.material), n1, n2, rem);
  u8g2.drawStr(0, 48, line);

  snprintf(line, sizeof(line), "%s %s%s", heatOn ? "HEAT" : "OFF ", statusMsg,
           swLevel != swIdle ? " *" : "");
  u8g2.drawStr(0, 62, line);
}

static void drawMenu() {
  u8g2.setFont(u8g2_font_6x12_tf);
  u8g2.drawStr(0, 10, uiMode == MODE_EDIT ? "EDIT VALUE" : "MENU (hold=home)");

  const uint8_t visible = 4;
  uint8_t start = 0;
  if (menuIndex >= visible) start = menuIndex - visible + 1;

  for (uint8_t row = 0; row < visible; row++) {
    uint8_t i = start + row;
    char line[24];
    const char *mark = (i == menuIndex) ? ">" : " ";
    char nbuf[8];
    if (i == MENU_MAT) snprintf(line, sizeof(line), "%s Mat %s", mark, materialName(settings.material));
    else if (i == MENU_TARGET_T) {
      dtostrf(settings.targetC, 4, 0, nbuf);
      snprintf(line, sizeof(line), "%s Temp %s C", mark, nbuf);
    } else if (i == MENU_TARGET_RH) {
      dtostrf(settings.targetRh, 4, 0, nbuf);
      snprintf(line, sizeof(line), "%s RH   %s %%", mark, nbuf);
    } else if (i == MENU_HOURS) snprintf(line, sizeof(line), "%s Time %u h", mark, settings.hours);
    else if (i == MENU_CUTOFF) {
      dtostrf(settings.cutoffC, 4, 0, nbuf);
      snprintf(line, sizeof(line), "%s NTC  %s C", mark, nbuf);
    } else if (i == MENU_PULSE) {
      snprintf(line, sizeof(line), "%s %s", mark, ptcPulse ? "Pulse reset" : "Pulse 5s");
    } else snprintf(line, sizeof(line), "%s %s", mark, running ? "Drying -> Stop" : "Stop -> Start");
    u8g2.drawStr(0, 24 + row * 11, line);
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
  Serial.begin(115200);
  digitalWrite(PIN_MOSFET, LOW);
  pinMode(PIN_MOSFET, OUTPUT);
  digitalWrite(PIN_MOSFET, LOW);
  pinMode(PIN_NTC_ADC, INPUT);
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
    strncpy(statusMsg, "AHT10 FAIL", sizeof(statusMsg));
  }
  lastAhtOkMs = millis();
  bootMs = millis();
  lastInputMs = millis();

  delay(50);
  uint8_t level = digitalRead(PIN_ENC_SW) ? HIGH : LOW;
  noInterrupts();
  swIdle = swLevel = swRaw = swStable = level;
  swRawMs = swDownMs = millis();
  swDown = 0;
  swHoldSent = 0;
  swHoldFlag = 0;
  swClicks = 0;
  TCCR2A = (1 << WGM21);
  TCCR2B = (1 << CS22) | (1 << CS21) | (1 << CS20);
  OCR2A = 78;
  TCNT2 = 0;
  TIFR2 = (1 << OCF2A);
  TIMSK2 |= (1 << OCIE2A);
  interrupts();
  Serial.print(F("SW D5 idle="));
  Serial.println(level);
}

static void applyInput(int8_t d, bool activity, bool clicked) {
  if (d != 0 && (long)(millis() - ignoreEncUntil) < 0) d = 0;
  if (screenOff) {
    if (activity || clicked) wakeScreen();
  } else {
    if (activity || clicked) lastInputMs = millis();
    applyEncoder(d);
    if (clicked) applyClick();
  }
}

void loop() {
  int8_t d = consumeEncoder();
  serviceButton();
  bool clicked = btnClicked;
  bool activity = d != 0 || btnEdge;
  btnClicked = false;
  btnEdge = false;
  applyInput(d, activity, clicked);

  unsigned long now = millis();
  if (now - lastSenseMs >= 400) {
    lastSenseMs = now;
    updateControl();
  }
  if (btnClicked || btnEdge) {
    bool lateClick = btnClicked;
    bool lateEdge = btnEdge;
    btnClicked = false;
    btnEdge = false;
    applyInput(0, lateEdge, lateClick);
  }
  if (!screenOff && now - lastInputMs >= SCREEN_IDLE_MS) {
    screenOff = true;
    u8g2.setPowerSave(1);
  }
  if (!screenOff && now - lastDrawMs >= 200) {
    lastDrawMs = now;
    drawUi();
  }
}

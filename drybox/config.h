#pragma once

// ====== Arduino Nano hardware ======
// Feed the Nano 5V pin from a 24V-to-5V buck. Share one ground.
// The OLED, AHT10, encoder, and NTC divider all use that 5V rail.
// Shared I2C on A4 (SDA) and A5 (SCL): OLED 0x3C, AHT10 0x38.
// The 24V fan is wired straight across +24V and COM. It has no Nano pin.
const uint8_t PIN_MOSFET = 3;          // D3 -> 1k -> 2N2222 base. HIGH = PTC on, LOW = off
const uint8_t PIN_NTC_ADC = A0;        // Midpoint of the NTC divider
const uint8_t PIN_ENC_CLK = 2;         // Encoder CLK (external interrupt INT0)
const uint8_t PIN_ENC_DT = 4;          // Encoder DT
const uint8_t PIN_ENC_SW = 5;          // Encoder button, active LOW

const uint8_t OLED_ADDR = 0x3C;
const uint8_t AHT10_ADDR = 0x38;

// ====== NTC divider (heater cutoff) ======
// 5V -- NTC -- A0 -- R_FIXED -- GND
// A hot NTC drops in resistance, so the voltage on A0 rises.
const float VCC_ADC = 5.0f;
const float R_FIXED_OHM = 100000.0f;   // Fixed resistor, 100k
const float NTC_R25_OHM = 100000.0f;   // NTC resistance at 25°C, 100k
const float NTC_BETA = 3950.0f;        // B3950; change if the NTC body says otherwise
const float T0_KELVIN = 298.15f;       // 25°C

// ====== Safety limits ======
const float CUTOFF_T_MIN = 60.0f;      // Lowest selectable NTC cutoff
const float CUTOFF_T_MAX = 120.0f;     // Highest selectable NTC cutoff
const float DEFAULT_CUTOFF_C = 90.0f;  // PTC pauses when the NTC reaches this
const float CUTOFF_RECOVER_DROP = 2.0f;  // Stay off until the NTC falls this far below the cutoff
const float CHAMBER_MAX_C = 75.0f;     // Chamber ceiling from the AHT10
const float TARGET_T_MIN = 35.0f;
const float TARGET_T_MAX = 70.0f;
const float TARGET_RH_MIN = 10.0f;
const float TARGET_RH_MAX = 40.0f;
const float HYST_C = 1.5f;             // Chamber hysteresis, keeps the MOSFET from chattering
const uint16_t SENSOR_FAIL_MS = 3000;  // Lost sensor -> heater off

// ====== Operating defaults ======
const float PLA_TARGET_C = 50.0f;      // PLA dry temperature
const float PETG_TARGET_C = 65.0f;     // PETG dry temperature
const float DEFAULT_TARGET_C = PLA_TARGET_C;
const float DEFAULT_TARGET_RH = 20.0f;
const uint16_t DEFAULT_HOURS = 4;
const uint32_t SCREEN_IDLE_MS = 60000UL; // Blank the OLED after 1 minute without input
const uint32_t PTC_AUTO_OFF_MS = 5000UL; // Pulse test length. Use 10000 or 30000 to change it
const uint16_t MAX_HOURS = 48;

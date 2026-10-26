#pragma once

// ====== Phần cứng Arduino Nano ======
// I2C dùng chung A4 (SDA) + A5 (SCL): OLED 0x3C, AHT10 0x38
const uint8_t PIN_MOSFET = 9;          // PWM / ON-OFF cổng MOSFET
const uint8_t PIN_PTC_ADC = A0;        // Điểm giữa cầu phân áp cảm biến nhiệt PTC
const uint8_t PIN_ENC_CLK = 2;         // Encoder CLK (ngắt ngoài INT0)
const uint8_t PIN_ENC_DT = 3;          // Encoder DT
const uint8_t PIN_ENC_SW = 4;          // Nút nhấn encoder (active LOW)

const uint8_t OLED_ADDR = 0x3C;
const uint8_t AHT10_ADDR = 0x38;

// ====== Cầu phân áp cảm biến PTC (cắt MOSFET) ======
// 5V -- R_FIXED -- A0 -- PTC -- GND
// PTC nóng thì R tăng, điện áp A0 giảm.
const float VCC_ADC = 5.0f;
const float R_FIXED_OHM = 10000.0f;    // Điện trở cố định (đổi đúng giá trị bạn hàn)
const float PTC_R25_OHM = 10000.0f;    // R của PTC ở 25°C (xem datasheet)
const float PTC_BETA = 3950.0f;        // Hệ số Beta (K)
const float T0_KELVIN = 298.15f;       // 25°C

// ====== Giới hạn an toàn ======
const float HEATER_CUTOFF_C = 95.0f;   // Cắt MOSFET nếu PTC gia nhiệt vượt ngưỡng
const float HEATER_RECOVER_C = 85.0f;  // Cho phép bật lại sau khi nguội
const float CHAMBER_MAX_C = 75.0f;     // Trần nhiệt độ buồng (AHT10)
const float TARGET_T_MIN = 35.0f;
const float TARGET_T_MAX = 70.0f;
const float TARGET_RH_MIN = 10.0f;
const float TARGET_RH_MAX = 40.0f;
const float HYST_C = 1.5f;             // Trễ nhiệt buồng, tránh chập mạch MOSFET
const uint16_t SENSOR_FAIL_MS = 3000;  // Mất cảm biến -> cắt nhiệt

// ====== Mặc định vận hành ======
const float DEFAULT_TARGET_C = 50.0f;  // PLA thường 45-50, PETG/ABS 55-65
const float DEFAULT_TARGET_RH = 20.0f;
const uint16_t DEFAULT_HOURS = 6;
const uint16_t MAX_HOURS = 48;

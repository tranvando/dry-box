#pragma once

// ====== Phần cứng Arduino Nano ======
// Buck 5V vào chân 5V, GND chung. OLED + AHT10 + encoder + cầu NTC lấy 5V này.
// I2C dùng chung A4 (SDA) + A5 (SCL): OLED 0x3C, AHT10 0x38
// Quạt 24V nối thẳng +24V/COM, không qua Nano.
const uint8_t PIN_MOSFET = 3;          // D3 -> 1k -> Base 2N2222. HIGH = bật PTC, LOW = tắt
const uint8_t PIN_NTC_ADC = A0;        // Điểm giữa cầu phân áp NTC
const uint8_t PIN_ENC_CLK = 2;         // Encoder CLK (ngắt ngoài INT0)
const uint8_t PIN_ENC_DT = 4;          // Encoder DT
const uint8_t PIN_ENC_SW = 5;          // Nút nhấn encoder (active LOW)

const uint8_t OLED_ADDR = 0x3C;
const uint8_t AHT10_ADDR = 0x38;

// ====== Cầu phân áp cảm biến NTC (cắt MOSFET) ======
// 5V -- NTC -- A0 -- R_FIXED -- GND
// NTC nóng thì R giảm, điện áp A0 tăng.
const float VCC_ADC = 5.0f;
const float R_FIXED_OHM = 100000.0f;   // Điện trở cố định 100k
const float NTC_R25_OHM = 100000.0f;   // NTC 100k ở 25°C
const float NTC_BETA = 3950.0f;        // B3950; đổi nếu thân NTC ghi hệ số khác
const float T0_KELVIN = 298.15f;       // 25°C

// ====== Giới hạn an toàn ======
const float CUTOFF_T_MIN = 60.0f;      // Ngưỡng NTC thấp nhất được chọn
const float CUTOFF_T_MAX = 120.0f;     // Ngưỡng NTC cao nhất được chọn
const float DEFAULT_CUTOFF_C = 90.0f;  // Tắt PTC khi NTC bàn nhiệt đạt ngưỡng
const float CUTOFF_RECOVER_DROP = 2.0f;  // Tắt khi NTC >= ngưỡng, bật lại khi thấp hơn ngưỡng bấy nhiêu
const float CHAMBER_MAX_C = 75.0f;     // Trần nhiệt độ buồng (AHT10)
const float TARGET_T_MIN = 35.0f;
const float TARGET_T_MAX = 70.0f;
const float TARGET_RH_MIN = 10.0f;
const float TARGET_RH_MAX = 40.0f;
const float HYST_C = 1.5f;             // Trễ nhiệt buồng, tránh chập mạch MOSFET
const uint16_t SENSOR_FAIL_MS = 3000;  // Mất cảm biến -> cắt nhiệt

// ====== Mặc định vận hành ======
const float PLA_TARGET_C = 50.0f;      // Sấy PLA
const float PETG_TARGET_C = 65.0f;     // Sấy PETG
const float DEFAULT_TARGET_C = PLA_TARGET_C;
const float DEFAULT_TARGET_RH = 20.0f;
const uint16_t DEFAULT_HOURS = 4;
const uint32_t SCREEN_IDLE_MS = 60000UL; // 1 phút không đụng nút thì tắt OLED
const uint32_t PTC_AUTO_OFF_MS = 5000UL; // Xung thử PTC, tự tắt. Đổi 10000 hoặc 30000 nếu cần
const uint16_t MAX_HOURS = 48;

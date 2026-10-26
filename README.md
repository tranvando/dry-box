# Tủ sấy nhựa in 3D — Arduino Nano

Firmware điều khiển sấy filament: **AHT10** giữ nhiệt/ẩm buồng, **cảm biến PTC + trở** cắt MOSFET khi gia nhiệt quá nóng, **OLED 0.96" I2C** và **rotary encoder**.

Nguồn đề xuất: **24 V / 15 A**. Nano và OLED/AHT10 phải chạy **5 V** (lấy từ USB hoặc buck 24 V → 5 V). Không đưa 24 V vào chân Arduino.

## Thư viện

Arduino IDE → Library Manager: cài **U8g2** (olikraus). Board: **Arduino Nano**, Processor **ATmega328P** (hoặc Old Bootloader nếu không nạp được).

Mở `drybox/drybox.ino` rồi Upload.

## Sơ đồ nối dây

```
                    24V+ ──── PTC gia nhiệt ──── Drain MOSFET
                                                    |
                                        Gate ←── 220 Ω ←── D9 Nano
                                                    |
                                                   10 kΩ pulldown → GND
                                                    |
                                        Source ─────────────────── 24V− / GND chung
```

**GND chung:** 24 V−, GND MOSFET, GND Nano, GND cảm biến.

| Thiết bị | Nano | Ghi chú |
|---|---|---|
| OLED SDA / AHT10 SDA | A4 | Cùng bus I2C |
| OLED SCL / AHT10 SCL | A5 | OLED thường 0x3C, AHT10 0x38 |
| OLED/AHT10 VCC | 5 V | |
| MOSFET Gate | D9 | Logic-level (IRLZ44N, IRLZ34N, IRLB8721…) |
| PTC nhiệt + trở | A0 | Cầu phân áp bên dưới |
| Encoder CLK | D2 | INT0 |
| Encoder DT | D3 | |
| Encoder SW | D4 | Active LOW, có pull-up nội |
| Encoder + | 5 V | |

### Cầu phân áp cắt MOSFET (PTC + trở)

```
5V ── R_FIXED (10 kΩ) ── A0 ── PTC cảm biến ── GND
```

Khi PTC nóng, điện trở tăng, điện áp A0 giảm. Firmware đổi ra °C bằng mô hình Beta rồi **cắt MOSFET** nếu ≥ `HEATER_CUTOFF_C` (mặc định 95 °C).

Sửa đúng thông số trong `drybox/config.h`: `R_FIXED_OHM`, `PTC_R25_OHM`, `PTC_BETA`.

Nếu cảm biến của bạn là **NTC 100 k** (phổ biến) thì vẫn dùng cùng cầu, nhưng đặt `PTC_R25_OHM = 100000` và Beta theo datasheet.

## Cách dùng

- Màn hình chính: nhiệt/ẩm buồng (AHT10), nhiệt PTC gia nhiệt, setpoint, thời gian còn lại, trạng thái.
- Xoay hoặc nhấn encoder → menu.
- Menu: nhiệt độ đặt, độ ẩm đặt, số giờ, Start/Stop. Nhấn lần nữa khi đang chỉnh để lưu EEPROM.
- Giữ nút encoder ~1.2 s để về màn hình chính.
- Sau sự cố an toàn (PTC nóng, mất AHT10, buồng > 75 °C) phải vào **Start** lại — không tự bật nhiệt.

Gợi ý setpoint: PLA 45–50 °C, PETG/ABS 55–65 °C; độ ẩm đích 15–20 %.

## An toàn

- MOSFET logic-level, tản nhiệt tốt vì dòng PTC lúc lạnh có thể gần 15 A.
- Có diode TVS / cầu chì 15 A trên 24 V nếu có thể.
- AHT10 đặt trong buồng, **không** dán vào PTC. Cảm biến PTC mới dán/kẹp sát bề mặt gia nhiệt.
- Firmware **không PWM** MOSFET: bật/tắt có trễ 1.5 °C để giảm nhiệt MOS và EMI.

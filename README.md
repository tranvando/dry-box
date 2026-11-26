# 3D filament dryer — Arduino Nano

Firmware for a filament dry box. An **AHT10** holds the chamber temperature and humidity. An **NTC** on the heater cuts the PTC when the element gets too hot. A **0.96" I2C OLED** and a **rotary encoder** are the controls.

Use a **24 V** supply that can feed the 200 W PTC. The Nano, OLED, AHT10, encoder, and NTC divider must run from **5 V** (a 24 V to 5 V buck, or USB). Never feed 24 V into an Arduino pin.

## Library

In Arduino IDE, install **U8g2** by olikraus. Board: **Arduino Nano**. Processor: **ATmega328P** (choose Old Bootloader if upload fails).

Open `drybox/drybox.ino` and upload. Serial Monitor is **115200**.

## Wiring

Common ground: 24 V COM, buck, Nano, MOSFET, fan, encoder, OLED, AHT10, and the NTC divider.

The 24 V fan goes straight across +24 V and COM. It does not use a Nano pin.

| Device | Nano | Notes |
|---|---|---|
| 5 V | 5V | Buck output. Also feeds the OLED, AHT10, encoder, and NTC |
| Ground | GND | Common ground |
| OLED + AHT10 SDA | A4 | One I2C bus. OLED `0x3C`, AHT10 `0x38` |
| OLED + AHT10 SCL | A5 | |
| Encoder CLK | D2 | External interrupt |
| Encoder DT | D4 | |
| Encoder SW | D5 | Active low, internal pull-up. Press is LOW |
| Encoder + | 5V | Header order on the module: CLK, DT, SW, +, GND |
| NTC divider | A0 | See below |
| Heater drive | D3 | Active-high through 1 kΩ. HIGH = PTC on, LOW = PTC off |

D3 is written LOW before it becomes an output, so the PTC stays off at power-up and reset.

### Heater module

Power screws: **+** to 24 V, **−** to ground. The other two screws go to the PTC. The PTC leads have no polarity.

The three thin leads:

| Lead | Connect to |
|---|---|
| Red | Nano 5 V. Not 24 V |
| Black | GND |
| Blue | D3 through the 1 kΩ resistor (brown-black-red-gold) |

D3 HIGH turns the PTC on. Do not fit the 2N2222 on this module. A transistor that pulls the blue lead to ground inverts the firmware, so the heater can turn on while D3 is low.

Use the 2N2222 only with a module that turns on when its control pin is pulled to ground: D3, 1 kΩ, base; emitter to GND; collector to that control pin. Flat face toward you, legs down: E, B, C from left to right.

### NTC divider

```
5V -- NTC 100k -- A0 -- 100k -- GND
```

The probe has no polarity. A hot NTC falls in resistance and the voltage on A0 rises. At 25 °C, A0 is about 2.5 V. `NTC_BETA` in `config.h` is 3950; change it if the probe body says otherwise.

## Use

The home screen shows chamber temperature and humidity, PTC temperature against the cutoff, the material preset, the setpoint, and the time left.

- Turn the encoder to open the menu. Turn again to move.
- Click to select. Click again while editing to save to EEPROM.
- Hold the encoder about 1 second to return home.
- The first turn or click after the screen sleeps only wakes the OLED. Control keeps running while the screen is off.
- The screen blanks after 1 minute with no input.

Menu items: material (PLA 50 °C, PETG 65 °C, or a custom temperature), chamber temperature 35–70 °C, humidity 10–40 %, time 1–48 h, NTC cutoff 60–120 °C, a 5 second PTC pulse, and Start/Stop.

**Start** begins the countdown. PLA/PETG only changes the temperature, not the hours. Power loss keeps the saved settings and cancels a run that was in progress.

**Pulse** turns the PTC on for `PTC_AUTO_OFF_MS` (5 seconds). Pressing it again restarts the countdown. It does not replace a drying run.

While drying, the PTC switches off at the NTC cutoff (default 90 °C) and is allowed back on 2 °C below that cutoff if the chamber still needs heat. The screen shows `COOL`. The run clock keeps going.

A missing NTC, a missing AHT10, or a chamber at 75 °C or above latches the heater off. Press **Start** to run again.

## Safety

- The PTC is about 200 W. Give the MOSFET module airflow.
- Fuse the 24 V feed.
- Put the AHT10 in the chamber air, not on the PTC. Clamp the NTC to the heater.
- The MOSFET is switched on and off. It is not driven with PWM.

# AlpacaSafetyRoR - Hardware Reference (revision 2.1, 2026-12-02)

> **Sample circuit - verify against your own boards' datasheets. Mains wiring is not covered.**
> This document describes low-voltage (12 V DC) wiring only. Anything connected to mains voltage
> (PSU input, gate-kit supply) must be done by a qualified person according to local regulations.

## 1. Overview

AlpacaSafetyRoR is an ESP32 controller for a roll-off roof (ASCOM Alpaca Dome + SafetyMonitor). It reads
weather sensors (BME280, MLX90614, optional TSL2591), decides whether it is safe to observe, and drives the
roof through one of two interchangeable back-ends:

| Variant | Schematic | `driver_type` |
|---|---|---|
| BTS7960 (IBT-2) H-bridge driving a DC gear motor directly | [wiring-hbridge.svg](wiring-hbridge.svg) | 1 (HBridge) |
| Commercial garage/gate kit with one level input | [wiring-gate.svg](wiring-gate.svg) | 2 (GateLevel) |

Both variants use the same endstops, local buttons, beacon, status LED and I2C sensors. All pin numbers are the
firmware defaults (`include/Config.h`) and can be changed in the web UI.

## 2. Choosing a back-end

| | H-bridge (BTS7960 / IBT-2) | Gate / garage kit |
|---|---|---|
| Motor control | Firmware: PWM ramp, direction, stop anywhere | Kit: ESP32 only gives "open" / "close" level |
| Stop mid-travel | Yes | **No** |
| Current sensing / overcurrent stop | Yes (IS pins, `hb_overcurrent_raw`) | Kit's own force/obstacle detection |
| Obstacle / photocell safety | You must add it | Included in the kit |
| Limit switches | You wire endstops + over-travel switches | Kit's own, plus our NC endstops for feedback |
| Motor size | Any 12 V DC motor within BTS7960 limits (about 43 A peak, use heatsink/fan) | Whatever the kit drives |
| Reset / power loss | EN pulled low, motor stops, roof stays where it is | Relay releases, **kit closes the roof** (fail-safe) |
| Effort | More wiring, more to verify | Very little wiring, but mains-side kit |
| Typical use | Custom roofs, DIY motors | Roofs already motorised by a kit |

## 3. GPIO allocation

Pins to avoid: GPIO6-11 (flash), and strapping pins 0/2/5/12/15 for loads. GPIO34/35/36/39 are input-only and
have no internal pull-up (hence the external pull-ups).

| GPIO | H-bridge variant | Gate variant |
|---|---|---|
| 25 | BTS7960 RPWM (open direction, LEDC 20 kHz) | Gate relay IN (ON = open, OFF = close); 10 kOhm pull-up to 3.3 V so the active-LOW relay stays OFF during reset |
| 26 | BTS7960 LPWM (close direction) | spare |
| 27 | BTS7960 R_EN + L_EN tied; 10 kOhm pull-down to GND (driver disabled during reset) | spare |
| 34 | BTS7960 R_IS current sense (input-only) | spare (input-only) |
| 35 | BTS7960 L_IS current sense (input-only) | spare (input-only) |
| **Both variants** | | |
| 32 | Endstop OPEN: NC microswitch to GND, 10 kOhm pull-up to 3.3 V, 1 kOhm series + 100 nF to GND at the ESP32 | same |
| 33 | Endstop CLOSED: same circuit | same |
| 39 (VN) | OPEN push-button (NO) to GND, external 10 kOhm pull-up + 100 nF | same |
| 36 (VP) | CLOSE push-button (NO) to GND, external 10 kOhm pull-up + 100 nF | same |
| 4 | STOP push-button NC to GND, 10 kOhm pull-up (pressed or broken wire = STOP) | same |
| 13 | Beacon/buzzer: 220 Ohm to MOSFET gate, 100 kOhm gate pull-down | same |
| 23 | WiFi status LED via 330 Ohm to GND | same |
| 22 / 21 | I2C SDA / SCL, 4.7 kOhm pull-ups to 3.3 V (omit if the breakouts already have them) | same |
| 0 | BOOT button on the DevKit (long press 3 s = setup access point) | same |
| 14, 16, 17, 18, 19 | spare (16/17 = UART2, e.g. future rain sensor) | same |

## 4. Power supply and grounding

```
12 V DC PSU --> F1 main fuse --+--> motor branch (H-bridge: F2 -> e-stop -> B+/B-)
                               +--> beacon / buzzer (+12 V)
                               +--> buck 12 -> 5 V (>= 2 A, LM2596 / MP1584)
                                       +--> ESP32 VIN (5 V)
                                       +--> relay board JD-VCC (gate variant)
ESP32 3V3 pin --> sensors, relay opto-side VCC (gate), IBT-2 VCC (H-bridge, see below), all pull-ups
All grounds meet at ONE star point (PSU minus / buck IN-).
```

- Adjust the buck converter to 5.1 V **before** connecting the ESP32.
- Size F1 for the sum of motor branch and electronics; F2 (motor fuse, 10-15 A slow-blow) protects the motor
  wiring and must be smaller than F1. Use a 12 V PSU with at least the motor's stall current plus 2 A margin.
- Motor current return runs back to the star point on its own thick wire; do not return it through thin signal grounds.
- The ESP32 3V3 regulator on a DevKit is limited (typically about 500 mA). Sensors, relay opto side and
  pull-ups use only a few mA; do not power anything else from it.

## 5. Wiring - H-bridge variant (BTS7960 / IBT-2)

![H-bridge wiring (sample circuit)](wiring-hbridge.svg)

### Wiring list

| # | From | To | Wire |
|---|---|---|---|
| 1 | PSU + | F1 main fuse | red, 2.5 mm2 |
| 2 | F1 | motor fuse F2 (10-15 A slow) | red, 1.5-2.5 mm2 |
| 3 | F2 | latching NC emergency-stop mushroom (breaks the motor supply in hardware) | red, 1.5-2.5 mm2 |
| 4 | E-stop | IBT-2 B+ | red, 1.5-2.5 mm2 |
| 5 | IBT-2 B- | GND star point | black, 1.5-2.5 mm2 |
| 6 | IBT-2 M+ | over-travel limit LS_OPEN (NC) // diode D1 | black, 1.5-2.5 mm2 |
| 7 | LS_OPEN | LS_CLOSE (NC) // diode D2, then motor terminal 1 | black, 1.5-2.5 mm2 |
| 8 | Motor terminal 2 | IBT-2 M- | black, 1.5-2.5 mm2 |
| 9 | ESP32 GPIO25 | IBT-2 RPWM | blue, 0.25 mm2 |
| 10 | ESP32 GPIO26 | IBT-2 LPWM | blue, 0.25 mm2 |
| 11 | ESP32 GPIO27 | IBT-2 R_EN and L_EN (tied); 10 kOhm from this node to GND | blue, 0.25 mm2 |
| 12 | ESP32 3V3 | IBT-2 VCC (see 5.1) | magenta, 0.25 mm2 |
| 13 | ESP32 GND (star) | IBT-2 GND | black, 0.25 mm2 |
| 14 | IBT-2 R_IS | node A: R_IS 1 kOhm to GND; then 1 kOhm series to GPIO34; at GPIO34: 100 nF to GND and clamp diode (BAT54S or 3.3 V Zener) to 3V3 | blue, 0.25 mm2 |
| 15 | IBT-2 L_IS | same network to GPIO35 | blue, 0.25 mm2 |
| 16 | Endstop OPEN (NC) | one side GND, other side GPIO32 (10 kOhm to 3V3, 1 kOhm series, 100 nF to GND at ESP) | 0.25 mm2, shielded if > 5 m |
| 17 | Endstop CLOSED (NC) | same, GPIO33 | 0.25 mm2, shielded if > 5 m |
| 18 | OPEN / CLOSE buttons (NO) | GND and GPIO39 / GPIO36 (10 kOhm to 3V3, 100 nF to GND) | 0.25 mm2 |
| 19 | STOP button (NC) | GND and GPIO4 (10 kOhm to 3V3) | 0.25 mm2 |
| 20 | GPIO13 | 220 Ohm to MOSFET gate; 100 kOhm gate to GND; drain to beacon -; beacon + to +12 V; 1N4007 across the load (cathode to +12 V) | blue 0.25 mm2 / red 0.75 mm2 |
| 21 | GPIO23 | 330 Ohm, LED anode; LED cathode to GND | 0.25 mm2 |
| 22 | GPIO22 / GPIO21 | sensor SDA / SCL, 4.7 kOhm to 3V3 each | green, 0.25 mm2 |
| 23 | Buck OUT+ | ESP32 VIN | orange, 0.5 mm2 |

### 5.1 IBT-2 logic level

The IBT-2 has a 74HC244 input buffer. At VCC = 5 V a 74HC needs at least about 3.5 V for a valid HIGH, which the
ESP32's 3.3 V outputs do not guarantee. Therefore power the IBT-2 logic (VCC) from the **3.3 V** rail. Alternative: supply
VCC with 5 V and put a 74AHCT125 level shifter on RPWM, LPWM and EN.

### 5.2 Motor over-travel limits

Two NC limit switches are wired in series with the M+ lead (one beyond each endstop). Each is bridged by a power diode
(e.g. 6A10) oriented so that, once a limit has opened, the motor can still be driven **back out** of it:

- LS_OPEN opens current from M+ to the motor (open direction); D1 conducts in the reverse direction (anode motor side).
- LS_CLOSE opens current from the motor back to M+ (close direction); D2 conducts in the opposite sense of D1.

These are a hardware backstop if an endstop or the firmware fails. If the motor runs the wrong way, swap M+/M- (or
the RPWM/LPWM pins in settings, but then also swap the limit-switch roles).

### 5.3 Current sense and `hb_overcurrent_raw`

Each IS pin outputs a current proportional to the load: `I_IS = I_load / k_ILIS`, with k_ILIS about 8500 (typical).
Many IBT-2 boards have no load resistor on IS; check yours and add R_IS = 1 kOhm to GND. 10 A therefore gives about
1.18 mA, i.e. about 1.18 V on 1 kOhm.

In a fault condition the IS pin can source up to about 4.5 V, so the 1 kOhm series resistor and the clamp diode
(BAT54S or 3.3 V Zener) to 3V3 are **mandatory** to protect the ESP32 pin. The 100 nF capacitor filters PWM noise.

`hb_overcurrent_raw` is in ADC counts (0-4095, 11 dB attenuation, about 0-3.1 V):

```
counts = (I_load / 8500 * R_IS) / 3.1 * 4095
```

| I_load | V on R_IS = 1 kOhm | counts (approx.) |
|---|---|---|
| 5 A | 0.59 V | 777 |
| 10 A | 1.18 V | 1553 |
| 15 A | 1.76 V | 2331 |

The firmware default is 2500 (about 16 A with R_IS = 1 kOhm). Set 0 to disable. k_ILIS varies between parts and the
ESP32 ADC is not linear near its limits: treat these numbers as a starting point, measure real stall/run current with a
clamp meter and tune. `hb_blanking_ms` (default 300) ignores the inrush at motor start.

## 6. Wiring - gate variant (garage / gate kit)

![Gate kit wiring (sample circuit)](wiring-gate.svg)

The kit has ONE level input: contact closed = open the roof, contact open = close the roof.

### Wiring list

| # | From | To | Wire |
|---|---|---|---|
| 1 | PSU + | F1 main fuse | red, 0.75-1.5 mm2 |
| 2 | F1 | buck IN+ and beacon + | red, 0.75 mm2 |
| 3 | Buck OUT+ | ESP32 VIN and relay JD-VCC | orange, 0.5 mm2 |
| 4 | ESP32 3V3 | relay VCC (opto side) | magenta, 0.25 mm2 |
| 5 | ESP32 GPIO25 | relay IN; 10 kOhm from this node to 3V3 | blue, 0.25 mm2 |
| 6 | ESP32 GND / buck GND | relay GND | black, 0.25 mm2 |
| 7 | Relay COM | kit "open" level input terminal A | 0.5 mm2 |
| 8 | Relay NO | kit "open" level input terminal B | 0.5 mm2 |
| 9 | E-stop mushroom (NC, latching) | kit STOP / safety input terminals (in series) | per kit manual |
| 10 | Endstops, buttons, beacon, LED, I2C | identical to the H-bridge list items 16-22 | see above |

### 6.1 Relay module

Use a 5 V opto-isolated, active-LOW module (1 channel; 2 channels if you prefer the second for the beacon):

- **Remove the JD-VCC jumper.**
- VCC (opto side) <- **3.3 V**, JD-VCC (relay coil) <- 5 V, IN <- GPIO25 with a 10 kOhm pull-up to 3.3 V.
- Why: with VCC at 3.3 V a HIGH from the ESP32 (about 3.3 V) leaves no voltage across the opto LED, so it is fully OFF.
  With VCC at 5 V a 3.3 V HIGH would leave the relay partly on. The pull-up keeps the line HIGH (relay OFF) while the
  ESP32 pin is floating during reset and boot.
- ON (LOW) = contact closed = open the roof. Firmware: `gate_active_low = true`.
- Use only COM/NO as a **dry contact**. Check the kit's input voltage and the relay's contact rating (low-voltage logic inputs only).

### 6.2 Kit safety and behaviour

- The kit keeps its own motor, limit switches, obstacle/force detection and photocells.
- Wire the emergency-stop mushroom to the **kit's STOP/safety input**, not to the ESP32 only.
- Our NC endstops (GPIO32/33) are still required: the firmware needs real position feedback.
- The kit **cannot be stopped mid-travel by the firmware**. Any ESP32 reset or power loss releases the relay and the kit
  **closes the roof**. This is fail-safe by design but also happens on OTA update or watchdog reset. Plan for it
  (do not update firmware with the telescope in a risky state).

## 7. Endstops

- **Why NC:** the switch is closed (to GND) while the roof is NOT at the limit and opens at the limit. The input has a
  10 kOhm pull-up, so pin HIGH = limit reached. A broken wire or lost contact also reads HIGH = "reached", which stops
  the motion: failure is safe. Firmware default `endstop_active_low = false` matches this wiring.
- **Debounce:** 1 kOhm + 100 nF (about 100 us time constant) at the ESP32 removes contact noise and some induced
  interference; the firmware additionally debounces (`DEFAULT_DOME_DEBOUNCE_MS` = 40 ms).
- **Mounting:** use sealed microswitches with roller lever, mount rigidly so the roof pushes the lever fully, adjust to
  trigger just before the mechanical end. Keep them separate from the motor over-travel limits.
- **Cable:** > 5 m or near the motor: shielded twisted pair (shield to GND at the ESP32 end only), keep away from the motor leads.
- **Plausibility checks in firmware:**
  - minimum travel time (default 5000 ms): an endstop reached sooner is treated as a fault;
  - the endstop we are leaving must release within `endstop_release_ms` (default 5000 ms) after the start;
  - both endstops active at the same time = fault;
  - movement timeout (default 60 s).

## 8. Local controls and beacon

- OPEN / CLOSE buttons (NO to GND) start a move; STOP (NC to GND, GPIO4) stops it. A pressed STOP or a broken STOP wire
  both read HIGH = STOP.
- Beacon/buzzer on GPIO13 via an N-MOSFET (AO3400 or IRLZ44N) with 220 Ohm gate resistor and 100 kOhm gate pull-down.
  The 12 V load is switched on the low side; put a 1N4007 flyback diode across any inductive load (buzzer coil/relay).
  Firmware default `beacon_active_high = true`.
- The beacon sounds/flashes before any move for `prewarn_ms` (default 3000 ms).
- The WiFi LED on GPIO23 shows connection state; the DevKit BOOT button (GPIO0), long-press 3 s, starts the setup access point.

## 9. Sensors and sky head

| Sensor | I2C address | Supply | Notes |
|---|---|---|---|
| BME280 | 0x76 | 3.3 V | temperature/humidity/pressure. Shaded, ventilated (radiation shield), away from heat sources |
| MLX90614 | 0x5A | 3.3 V | use the 3 V version (xCx / "3V" variant, e.g. MLX90614ESF-BAA...) or a 3.3 V-regulated breakout. Point at zenith with a clear view, no glass in the path (normal glass blocks IR) |
| TSL2591 | 0x29 | 3.3 V | optional SQM (enable in settings, reboot to apply). Behind a glass / IR-cut window facing zenith |

- Keep the I2C cable to the sky-sensor head short (< 1-2 m) or use an I2C bus extender (e.g. P82B715) or
  shielded twisted pair (SDA and SCL each twisted with GND).
- 4.7 kOhm pull-ups to 3.3 V at the ESP32 end; omit if the breakouts already have them (parallel pull-ups lower the resistance too far).

## 10. Safety checklist

1. A **hardware** emergency stop (latching NC mushroom) cuts the motor supply (H-bridge) or the kit's stop input (gate).
2. Fuses: F1 on the supply, F2 on the motor branch, sized to the wiring.
3. Over-travel limit switches with bypass diodes on the motor (H-bridge variant).
4. First power-up **with the motor disconnected** (H-bridge) / kit input wires disconnected (gate).
5. With a multimeter, verify the idle level **during reset** (hold EN/RST low): GPIO27/R_EN must be LOW, relay IN must be
   HIGH (relay OFF), nothing may twitch. Verify also during boot.
6. Verify the endstop reading in the web UI **Dome tab** before connecting the motor: operate each endstop by hand,
   confirm correct state, and unplug one to confirm a broken wire reads "reached".
7. Verify motion direction with a short pulse before leaving the roof; verify e-stop and buttons.
8. Test the current limit (H-bridge) and the safety-close behaviour at a safe time.
9. Gate variant: remember a reset closes the roof.
10. Mains wiring: not covered here; use a certified PSU and enclosure.

## 11. Bill of materials (indicative)

| Qty | Part | Variant |
|---|---|---|
| 1 | ESP32 DevKit V1 (30-pin) | both |
| 1 | 12 V DC PSU, sized to the motor + 2 A | both |
| 1 | Buck converter 12 to 5 V, >= 2 A (LM2596 / MP1584) | both |
| 1 | Main fuse F1 + holder | both |
| 1 | IBT-2 module (BTS7960) | H-bridge |
| 1 | Motor fuse F2 (10-15 A slow) + holder | H-bridge |
| 1 | DC gear motor, 12 V | H-bridge |
| 1 | Latching NC emergency-stop mushroom | both |
| 2 | NC limit switches (over-travel, rated for motor current) | H-bridge |
| 2 | Power diodes 6A10 | H-bridge |
| 2 | BAT54S (or 3.3 V Zener) clamp diodes | H-bridge |
| 1 | 5 V opto-isolated relay module, active-LOW, 1 (or 2) channel | gate |
| 1 | Garage/gate kit with level input | gate |
| 2 | NC microswitches (endstops, sealed) | both |
| 2 | NO push-buttons (OPEN, CLOSE) | both |
| 1 | NC push-button (STOP) | both |
| 1 | Beacon or buzzer, 12 V | both |
| 1 | N-MOSFET AO3400 or IRLZ44N | both |
| 1 | Diode 1N4007 (flyback) | both |
| 1 | LED (WiFi status) | both |
| 1 | BME280 breakout (3.3 V) | both |
| 1 | MLX90614 3 V version or 3.3 V breakout | both |
| 1 | TSL2591 breakout + glass / IR-cut window | optional |
| 1 | P82B715 or shielded twisted pair (long I2C) | optional |
| 6 (+1) | Resistor 10 kOhm: pull-ups for 2 endstops, 2 buttons, STOP; +1 EN pull-down (H-bridge) or relay IN pull-up (gate) | both |
| 2 | Resistor 1 kOhm: 2 endstop series; H-bridge adds 2 R_IS + 2 IS series | both (+4 H-bridge) |
| 2 | Resistor 4.7 kOhm (I2C pull-ups) | both |
| 3 | Resistor 220 Ohm, 330 Ohm, 100 kOhm (one each) | both |
| 4 | Capacitor 100 nF: 2 endstops + 2 buttons; H-bridge adds 2 for IS | both (+2 H-bridge) |
| - | Wire 1.5-2.5 mm2 (motor), 0.25-0.75 mm2 (signals), shielded pair, terminals, enclosure (IP65) | both |

## 12. Firmware settings reference

Names verified against `src/SettingsManager.h` and `include/Config.h`.

| Hardware choice | Setting | Default |
|---|---|---|
| Back-end | `driver_type` (0 None, 1 HBridge, 2 GateLevel) | 0 |
| RPWM / LPWM / EN pins | `hb_rpwm_pin`, `hb_lpwm_pin`, `hb_en_pin` | 25, 26, 27 |
| Current sense pins (-1 disables) | `hb_is_r_pin`, `hb_is_l_pin` | 34, 35 |
| PWM frequency / ramp | `hb_pwm_freq`, `hb_ramp_ms` | 20000 Hz, 1500 ms |
| Maximum duty | `hb_max_duty_pct` | 100 |
| Overcurrent threshold (ADC counts, 0 = off) | `hb_overcurrent_raw` | 2500 |
| Inrush blanking | `hb_blanking_ms` | 300 |
| Gate relay | `gate_pin`, `gate_active_low` | 25, true |
| Endstops | `endstop_open_pin`, `endstop_close_pin`, `endstop_active_low` | 32, 33, false |
| Buttons | `button_open_pin`, `button_close_pin`, `button_stop_pin` | 39, 36, 4 |
| Beacon | `beacon_pin`, `beacon_active_high` | 13, true |
| Pre-move warning | `prewarn_ms` | 3000 |
| Endstop release check | `endstop_release_ms` | 5000 |

To select the **H-bridge** variant: `driver_type = 1` and the `hb_*` fields. For the **gate** variant:
`driver_type = 2`, `gate_pin = 25`, `gate_active_low = true`.

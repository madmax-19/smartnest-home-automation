# SmartNest: IoT Home Automation

SmartNest is a cloud-connected home automation system. An **ESP32** controls the lights, fans, an automatic gate, a front door and the sensors. A web dashboard lets you control and monitor everything from anywhere. The two never talk to each other directly. Both read and write the same **Supabase** database.

**Live site:** https://smartnest-home-automation.onrender.com/

```
 Dashboard (HTML/JS, Render)  <-->  Supabase (Postgres, Auth, Realtime)  <-->  ESP32 (relays, gate, door, fans, sensors)
```

---

## Features

### Dashboard
- Home screen with sign in and sign up; the dashboard opens after login
- Real-time room switches (bathroom, bedroom, dining, kitchen, living) and **All ON / All OFF**
- **Gate:** Open, Close, Stop, animated gate and a speed slider
- **Main door:** Open and Close buttons (servo motor)
- **Bedroom fan:** a speed slider (small DC motor). **Kitchen fan:** switches with the kitchen
- Live temperature and humidity chart, estimated power and cost, scenes (Good night, Leaving home, Welcome home)
- Voice control, a simple AI chat, a Ctrl+K command box, an activity log you can download as CSV
- High-temperature alert, emergency (panic) button, light and dark mode, installable on a phone
- **Offline protection:** when the ESP32 stops sending its heartbeat for 60 seconds, controls pause and commands are blocked (the panic button still works)

### Roles
| Role | What it can do |
|---|---|
| **Admin** | Controls everything and opens the Admin page to manage users |
| **Operator** | Controls every switch and feature, but cannot open the Admin page or change roles |
| **Guest** | View only |
| **Device** | The ESP32's own account |

New sign-ups start as **guests**. Admin roles cannot be changed from the website, only from the Supabase SQL Editor.

### Firmware (ESP32)
- Polls Supabase every 3 s for device states and every 1 s for the gate command
- Sends a heartbeat every 20 s and DHT11 readings every 30 s
- The gate moves for a timed distance (a 15 cm gap) on its own task, so slow Wi-Fi cannot delay the stop. Limit switches can be turned on again with one setting
- 16x2 LCD with temperature and humidity, and a 1.3" OLED with an analog clock, status screen and screensavers

---

## Hardware

| Part | Notes |
|---|---|
| ESP32 Dev Module | Main controller (Arduino core 3.x) |
| DHT11 | Temperature and humidity |
| 16x2 I2C LCD (0x27) | Dining room display, through an I2C level shifter |
| 1.3" OLED (SH1106, software SPI) | Living room display |
| LEDs / relay module | 5 room outputs |
| L298N driver + DC gear motor | Automatic gate |
| SG90 servo | Front door |
| Small DC motor and a 5V fan | Bedroom and kitchen fans, each through a transistor |
| LM2596 buck converter | 12V to 5V for the ESP32, relays and servo |
| 12V adapter | Gate motor |

### Pin map (ESP32)
| Function | GPIO |
|---|---|
| DHT11 | 27 |
| LCD I2C (SDA / SCL) | 21 / 22 |
| OLED CLK, MOSI, DC, CS, RESET | 13, 14, 17, 32, 16 |
| Room outputs: bathroom, bedroom, dining, kitchen, living | 18, 19, 23, 25, 26 |
| Bedroom fan (PWM, same pin as the bedroom output) | 19 |
| Kitchen fan (same pin as the kitchen output) | 25 |
| Gate motor: IN1, IN2, ENA (PWM) | 12, 4, 5 |
| Limit switches: open, close (optional) | 33, 15 |
| Door servo signal | 2 |

Each fan and the servo run from the **5V** rail through a transistor or directly, and never from a GPIO pin. All grounds are joined together.

---

## Repository layout
```
index.html, sw.js, manifest.webmanifest, icon-192.png, icon-512.png   the website
firmware/smartnest_esp32/
  smartnest_esp32.ino        the ESP32 sketch
  secrets.example.h          template for secrets.h (secrets.h is NOT committed)
database/                    SQL files, run in the order listed in database/README.md
docs/                        project presentation
```

---

## Setup

### 1. Supabase
1. Create a project and enable **Email** sign-in under Authentication.
2. Run the SQL files in `database/` in order (see `database/README.md`).
3. Create a login for the ESP32 and set its role to **device**.

### 2. ESP32 firmware
1. Install the ESP32 board package (3.x) and these libraries: ArduinoJson (v7), DHT sensor library, Adafruit Unified Sensor, LiquidCrystal_I2C, Adafruit GFX, Adafruit SH110X.
2. Copy `secrets.example.h` to `secrets.h` in the same folder and fill in your values.
3. Upload `smartnest_esp32.ino`. Open the Serial Monitor at 115200.

### 3. Website (Render)
Create a **Static Site** from this repository. Leave the build command empty and set the publish directory to `.`. Every commit to `main` redeploys. Put your Supabase URL and **publishable** key in `index.html`.

---

## Security notes
- Never commit `secrets.h`, a Supabase **secret or service-role** key, or a password.
- Row-level security is the real protection: only admin, operator and device accounts can change devices, the gate, the door or the readings.
- The firmware uses `client.setInsecure()`, which skips certificate checks. This is acceptable for a prototype.
- **230V warning:** if you switch to AC bulbs, use a closed enclosure and insulated wiring, keep it away from the ESP32, and have it checked by someone who knows mains wiring.

---

## Troubleshooting
- **Commands do nothing:** check the ESP32 status in the top bar. When it is offline, commands are blocked on purpose.
- **Gate stops at the wrong place:** adjust `GATE_CM_PER_SEC` in the sketch after timing the gate over its full gap.
- **Gate runs at full speed:** remove the ENA jumper on the L298N.
- **Servo only twitches:** check the 5V supply, the common ground and the capacitor across the servo.
- **Fan does not run:** check the transistor's pin order and the common ground.
- **Site looks unchanged after a deploy:** hard refresh (Ctrl+Shift+R) or clear the site data.

---

## Known limitations and ideas
- The AI chat is a simple rule-based parser.
- Ideas: floor-plan view, per-room energy, a motion or door sensor with a security mode, and Google Home or Alexa integration.

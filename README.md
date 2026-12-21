# ElectroTrolley

![ElectroTrolley on its track beneath a Christmas tree, with blue roof lights, illuminated windows, and red end lamps](images/electrotrolley.webp)

ElectroTrolley is an [MTH RailTown O gauge trolley](https://www.mthtrains.com/products/30-5260) rebuilt around an ESP32-S3. Drive it from an iPhone over Bluetooth Low Energy, or let it make automatic trips around a loop. The trolley counts laps using a single track magnet. When it stops, passenger shadows move across the illuminated windows.

## Try it without hardware

<p align="center">
  <img src="graphics/trolley.png" width="360" alt="Side view of the red and cream RailTown trolley used in TrolleySim">
</p>

Open [TrolleySim.xcodeproj](TrolleySim/TrolleySim.xcodeproj) in Xcode and run **TrolleySim** on **My Mac** (macOS 15+), an iPhone or iPad simulator, or an iOS 18+ device. Keep the full checkout together because the simulator shares Swift files with the controller app.

Pick **Space** and press **Forward** to see the lights and motor ramp together. After 2.6 seconds, a white flash marks the jump to cruising speed. Press **Stop**, then enable **Auto** to watch a full trip. The white dot follows the trolley around the virtual track and the cyan mark shows the magnet.

The [simulator guide](TrolleySim/README.md) describes the lighting model, sound, and differences from the physical trolley.

## Build the physical trolley

The original electronics are replaced by an **Adafruit QT Py ESP32-S3** with 8 MB flash and no PSRAM, a DRV8871 motor driver, a MAX98357 I²S amplifier and speaker, an analog Hall sensor, and 42 addressable RGBW LEDs.

| Component | Signal | QT Py pin | GPIO |
| --- | --- | --- | --- |
| DRV8871 | Forward / reverse PWM | SCK / RX | 36 / 16 |
| MAX98357 | DIN / BCLK / LRC | A0 / A1 / A2 | 18 / 17 / 9 |
| Hall sensor | Analog output | A3 | 8 |
| RGBW LEDs | Data in | SDA | 7 |

Wire the LEDs as one 800 kHz GRBW chain in the order used by [the firmware](src/main.cpp). Pixels 0–15 light the roof, 16–39 light the passenger compartment, and 40 and 41 are the front and rear lamps.

### Install the firmware and sound files

Use PlatformIO Core **6.2.0 or later**. [platformio.ini](platformio.ini) pins the pioarduino platform and selects the [8 MB partition layout](tinyuf2-large.csv). From the repository root, build both the firmware and the SPIFFS audio image.

```sh
pio run -e release
pio run -e release -t buildfs
```

Connect the QT Py over USB and upload both images.

```sh
pio run -e release -t upload
pio run -e release -t uploadfs
```

Repeat the filesystem upload after changing [data/](data/). A firmware upload alone leaves the sound files unchanged. For serial diagnostics, use the `debug` environment and a 115200 baud monitor. See the [filesystem build notes](tools/README.md) for audio formats and packaging.

### Connect the iPhone

> [!WARNING]
> **Disconnecting Bluetooth or closing the app leaves the trolley running.** Press **Stop** and allow time for deceleration. An active USB data connection inhibits motor power only. The internal speed ramp and Auto continue, so the motor can start when the computer sleeps or the cable is unplugged. A power-only cable does not inhibit the motor.

1. Place one magnet beside the track where the Hall sensor can detect it. Power up **away from the magnet** so the sensor can measure its baseline.
2. Open [TrolleyApp.xcodeproj](TrolleyApp/TrolleyApp.xcodeproj) in Xcode, select your signing team, and run **TrolleyApp** on a physical iPhone with iOS 18 or later.
3. Allow Bluetooth access. The app connects to the first matching trolley and reads its themes, settings, and current state. No pairing step is required. The onboard LED is blue while advertising, green when connected, and magenta if Bluetooth initialization fails.
4. With USB disconnected, select **Basic** and press **Forward**. Listen for a bell each time the trolley passes the magnet before trying **Auto**. If the sensor misses the magnet, Auto keeps running until it counts enough passes or you press **Stop**.

## Drive the trolley

| Control | Behavior |
| --- | --- |
| Reverse, Stop, Forward | Request the selected default speed in either direction, or ramp to a stop. All three turn off Auto. |
| Speed | Drag from −100% to +100%. The center snaps to zero. The display shows the requested speed. The motor ramps through zero when reversing. |
| Auto | Stop, wait for boarding, then pause 1–4 seconds. Choose a random direction and speed, count 2–4 magnet passes, slow to a stop, and repeat. Braking begins at the last pass, so the trolley rolls beyond the magnet. |
| Lighting and Volume | Adjust independently from 0–100%. Lighting at zero blacks out the trolley. Muting audio leaves the music-driven animations running. |
| Settings | Set the direction buttons’ default speed (5–50%), motor PWM limits, and frequency. The initial settings are 5% speed, 30–75% duty, and 500 Hz. |

On first boot, the trolley uses **Basic** with 50% lighting and 100% volume. It saves the theme, lighting, volume, and motor settings after one second without edits. Every boot starts with the motor stopped and Auto off.

## Themes

The iPhone reads the theme list from the trolley on each connection. Festive, Northern Lights, Party, Sugar Plum, and Winter Bells analyze the music before the volume control. The firmware matches each analysis window to the I²S playback clock so the LEDs follow the sound even when audio is buffered.

| Theme | What to watch for |
| --- | --- |
| Basic | Red dots cross a cyan roof in the direction of travel. |
| Emergency | Alternating blue flashes, blinking direction lamps, and a siren. |
| Festive | A scrolling rainbow above an interior that dims on the beat. |
| Holidays | A red chase over green with sparkles and direction-dependent window lights. |
| Northern Lights | Emerald, teal, and violet curtains with white ripples on musical accents. |
| Party | A live 16-band spectrum across the roof and white flashes inside. |
| Space | A warp launch, blue-white trails, and a three-second arrival. Cruise speed is three times the selected speed, capped at 70% on the control scale. |
| Spooky | Purple and green patterns with electrical crackles, flickering windows, and brief motor slowdowns. |
| Storm | Lightning and thunder, with rain while moving. |
| Sugar Plum | Pink and gold twinkles over plum, lavender windows, and purple tail lamps. |
| Winter Bells | Four groups of icy bell pulses, gold ripples, and a candlelit interior. |

## Development

The [BLE protocol](protocol/BLEProtocol.md) documents discovery, commands, and state updates. The [firmware](src/) and [iPhone app](TrolleyApp/TrolleyApp/) share the same wire format. [TrolleySim](TrolleySim/) runs its own motion and lighting model.

On a Mac with Xcode, Python 3, and PlatformIO installed, build both environments before running the [checks](tests/). The audio interrupt check inspects both linked firmware images.

```sh
pio run -e release -e debug
for check in tests/check_*.py
do
    python3 "$check" || break
done
```

The checks cover Bluetooth reconnects, C++ and Swift packet compatibility, motor settings, USB behavior, audio timing, SPIFFS contents, and simulator agreement with the firmware. Verify actual movement, magnet detection, sound, and Bluetooth range on the physical trolley.

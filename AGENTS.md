### ElectroTrolley

- A digital O Gauge trolley with LED lights, motor control, and sound.

- Based on an MTH Trains trolley:
https://www.mthtrains.com/products/30-5260

- The electrical components were removed and replaced with an ESP32-S3 based control board with a DRV8871 motor controller and a MAX98357 i2s audio output board with a built-in audio amplifier. A hall sensor connected to an analog input pin allows sensing a magnet at one point on the track.

- Some details of the project are found in the main.cpp file

- The trolley uses Bluetooth Low Energy (BLE) with a SwiftUI/CoreBluetooth iOS app in `TrolleyApp/`. Its transport follows the related RGBWings project, with a distinct trolley service UUID. HomeKit, HomeSpan, and Wi-Fi control have been removed.

### Bluetooth controls

The implementation in `src/main.cpp`, `src/TrolleyProtocol.h`, and `src/TrolleyBLE.cpp` is the source of truth. The wire format is documented in `protocol/BLEProtocol.md`.

| Control | Description |
| --- | --- |
| Themes | The app reads the available theme IDs, names, and alphabetical display order from the trolley on each connection. Theme IDs remain stable when reordered. Selecting a theme stops the previous theme music. First-boot default: Basic. |
| Auto | Enables repeated automatic trips. Turning it off requests a gradual stop. Always off at boot. |
| Speed | Signed slider from −100% (reverse) to +100% (forward). Zero requests a stop. Any manual speed command disables Auto. The slider snaps to zero within ±4% and holds there until dragged beyond ±8%, with haptic feedback. Backward-play, stop, and forward-play symbol buttons send −50%, 0%, and +50%, respectively, in both the iOS app and simulator. Always zero at boot. |
| Lighting | Global 0–100% brightness for both strips and direction lights, including direct theme effects. Zero turns all trolley lights off. First-boot default: 50%. The onboard status LED is independent. |
| Volume | Master 0–100% sound volume, using a logarithmic curve above zero. Zero mutes all sound. First-boot default: 100%. |

The iOS app keeps the Auto label and switch together on one line, moving them below the direction buttons when the row is too narrow.

Nonzero signed speed maps to the motor's configured operating range of approximately 30–75% PWM; zero stops it. Speed changes and reversals ramp gradually. Reported speed is the requested target, not measured motion. Theme, Lighting, and Volume are saved to NVS after one second without a settings change. Auto and speed are never restored on reboot.

The app scans by service UUID and automatically connects to the first matching trolley. After a disconnect, failed connection, or command/read timeout, it clears queued commands and resumes scanning after one second while Bluetooth is available. Turning Bluetooth back on also resumes scanning. Disconnect/error messages appear at the bottom with centered text, stay for three seconds, and fade over 0.3 seconds; replacing a message resets its timer. The app reads the theme catalog and state and subscribes to updates before enabling controls. Commands receive both BLE write acknowledgements and application results, followed by state readback. Slider drags retain the latest unsent value while commands are in flight. Reconnection adopts trolley state without replaying old commands. Motion, Auto, lights, and audio continue after disconnect or app backgrounding.

BLE callbacks only enqueue commands. The Arduino loop applies commands and updates the motor, LEDs, and audio. Advertising resumes after disconnect. The onboard status LED is blue while advertising, green while connected, and magenta if BLE initialization fails. Hardware pin assignments remain unchanged. Motor PWM uses Arduino LEDC; RGB/RGBW output uses Adafruit NeoPixel.

### Operating modes

- **Manual:** With Auto off, Speed controls motion directly. The trolley continues until commanded to stop or change direction; passing the track magnet does not stop it.
- **Automatic:** Enabling Auto first requests a stop, waits for the trolley to stop and the passenger animation to finish, then waits a random 1–4 seconds. It chooses a random direction and a speed from 40% to just under 80% on the signed control scale, travels for 2–4 magnet detections, and requests a gradual stop. This cycle repeats while Auto remains enabled. One magnet at the house serves as the lap marker; stopping begins at the final detection, so the trolley coasts beyond it while decelerating.

Both operating modes use the selected theme. Starting or reversing plays `ding-2.wav`; beginning a stop plays `ding-1.wav`. Passing the magnet plays `ding-3.wav`, except at the final detection of an automatic trip. When the motor stops, dark moving pixels on the lower strip simulate passengers boarding and leaving. Passenger shadows fade their opacity in and out over 0.2 seconds at each end of their travel in both firmware and simulator.

### Themes

The upper strip has 16 pixels, the lower/interior strip has 24, and separate front/rear pixels indicate direction. Normally the leading end is white and the other end red; both are red while stopped. Direction lights use their normal theme behavior while Bluetooth is advertising or connected; they are blue during initialization or if BLE initialization fails. Party and Emergency customize the direction lights as described below.

| Theme | Lighting and sound behavior |
| --- | --- |
| Basic | Cyan upper strip with red moving dots indicating speed and direction while moving; white interior. No theme music. |
| Emergency | Alternating blue upper and interior flashes and blinking direction lights while moving, with `siren.mp3`. When stopped, the upper blue clusters stay lit and the interior returns to white. |
| Festive | Scrolling rainbow upper strip and interior dimming in response to music beats. Plays `believe.mp3` while moving. |
| Holidays | Green upper strip with a broad red chase, plus sparkles while moving. Interior end sections turn red/green according to direction. Plays `jingle.mp3` while moving. |
| Northern Lights | Flowing emerald, teal, and violet curtains above, with overlapping white ripples across both strips on musical accents. Plays `wizards.mp3` while moving. The curtains slow and ripples fade during stopping; while stopped, a slow aurora continues above a warm white interior. Normal direction lights. |
| Party | Rainbow audio-spectrum display on the upper strip, random white interior flashes while moving, and a cycling hue on the leading direction light. Plays `sandstorm.mp3` while moving. |
| Space | Red upper strip with a white moving dot while traveling and the normal interior lighting. Partially implemented: the planned timed space sound/warp sequence is not active. |
| Spooky | Purple/green noise animation above and intermittent interior flickering with `short-circuit.wav`. The flicker sequence also briefly reduces motor speed before it ramps back toward the target. Effects continue while stopped. |
| Storm | Dark blue upper strip with moving white lightning, interior dimming, and `thunder.wav` effects, including while stopped. Plays `heavy-rain.mp3` while moving at 20% music-channel gain, also scaled by master Volume and the stopping fade. |
| Sugar Plum | Plum-purple upper strip with small pink and gold twinkles responding to musical attacks, plus a soft lavender interior with subtle white twinkles. Plays `sugarplum.mp3` while moving. Twinkles fade during stopping, leaving steady purple above and lavender inside. Normal direction lights. |
| Winter Bells | Deep blue upper strip with four groups of icy white bell pulses responding to musical attacks; louder passages extend the trails and send gold ripples from the center. Warm candlelight interior gently swells with occasional icy sparkles. Plays `CarolBells.mp3` while moving. Effects soften during stopping, then settle to blue above and warm white inside, with the normal passenger animation and direction lights. |

Theme music starts/repeats while moving, fades during a commanded stop, and stops when the motor stops. Changing themes stops the previous music. Volume and Lighting controls are independent of the operating mode and theme; muting sound does not disable the animations. Lighting scales every trolley pixel after gamma correction, including effects marked `direct`; zero produces a full blackout. Volume zero mutes music and effects without stopping their animations.

### Development checks

- `python3 tests/check_filesystem.py` validates the portable SPIFFS builder, decodes every project audio file through the image's page indexes, and checks SDK layout/magic, hidden files, capacity errors, and repeatable packing.
- `python3 tests/check_simulator.py` checks the local Swift simulator in `TrolleySim/`, including ramping, Auto trips, passenger opacity fades in C++/Swift, mute, blackout, persistence, firmware theme/resource agreement, and Winter Bells, Sugar Plum, and Northern Lights RGBW frame parity between C++ and Swift. Open `TrolleySim/TrolleySim.xcodeproj` to run on macOS or iOS; see `TrolleySim/README.md`.
- `python3 tests/check_protocol.py` compiles host C++ and Swift checks for protocol validation, signed speed, dynamic theme catalogs, and the zero detent, including packets exchanged between both implementations.
- `python3 tests/check_bluetooth.py` drives the actual Swift Bluetooth client with a host transport double to check automatic reconnection, failures, Bluetooth power recovery, discarded commands, and message replacement/expiry.
- Build both firmware configurations with `pio run -e release` and `pio run -e debug`.
- Build audio images with `pio run -e debug -t buildfs` (or `-e release`), then upload with `pio run -e debug -t uploadfs`. The shared `tools/platformio_spiffs.py` hook uses the bundled Espressif Python generator so these tasks work on Apple Silicon without the Intel-only `mkspiffs` executable. See `tools/README.md`.
- Build the iOS app using `TrolleyApp/TrolleyApp.xcodeproj` (iOS 18 or later). Bluetooth privacy usage text is configured in `project.xcproj`.
- Real BLE discovery, motor output, audio playback, and automatic lap stopping need validation on a physical trolley and iPhone; the iOS Simulator has no real BLE connection.

# Notes

- Keep this file up to date.

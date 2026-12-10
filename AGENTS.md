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
| Speed | Signed slider from −100% (reverse) to +100% (forward). Zero requests a stop. Any manual speed command disables Auto. The iOS slider treats the middle 10% of travel as zero and snaps to center on release there. Each active side uses its first 75% of travel for 0–30% speed and its final 25% for 30–100%, symmetrically in both directions. Entering zero gives haptic feedback. The iOS backward/forward-play buttons request −Default Speed/+Default Speed; Stop sends zero. Always zero at boot. |
| Default Speed | Settings slider from 5% to 50%, defaulting to 5%, saved on the trolley. Sets the magnitude used by the iOS Rev/Fwd buttons. Changing it affects future button presses without changing current motion or Auto. |
| Lighting | Global 0–100% brightness for both strips and direction lights, including direct theme effects. Zero turns all trolley lights off. First-boot default: 50%. The onboard status LED is independent. |
| Volume | Master 0–100% sound volume, using a logarithmic curve above zero. Zero mutes all sound. First-boot default: 100%. |
| Motor settings | The iOS app's upper-left Settings button appears only while connected and ready, opening a panel with an upper-right X. Disconnecting closes the panel. Minimum and maximum PWM duty sliders enforce 0% ≤ min < max ≤ 100%; defaults are 30% and 75%. The PWM slider selects 50, 100, 500, 1000, 2500, or 5000 Hz; default: 500 Hz. Changes apply immediately, preserving the signed speed command and Auto mode; speed-limit changes use the normal motor ramp. |

The iOS app keeps the Auto label and switch together on one line, moving them below the direction buttons when the row is too narrow.

Nonzero signed speed maps to the motor's configured operating range (30–75% PWM by default); zero stops it. Speed changes and reversals ramp gradually. Space keeps the selected signed control value for reporting, but drives toward three times its magnitude, capped at 70% on the control scale, with its timed departure/stop ramps. Reported speed is the requested target, not measured motion. Theme, Lighting, Volume, motor limits, PWM frequency, and Default Speed are saved to NVS after one second without a settings change. Motor settings restore before PWM output initialization. Auto and speed are never restored on reboot.

The app scans by service UUID and automatically connects to the first matching trolley. After a disconnect, failed connection, or command/read timeout, it clears queued commands and resumes scanning after one second while Bluetooth is available. Turning Bluetooth back on also resumes scanning. Disconnect/error messages appear at the bottom with centered text, stay for three seconds, and fade over 0.3 seconds; replacing a message resets its timer. The app reads the theme catalog, state, and motor settings and subscribes to updates before enabling controls. Commands receive both BLE write acknowledgements and application results, followed by state and motor-settings readback. Slider drags retain the latest unsent value while commands are in flight; dependent motor limits are ordered to keep min < max. Reconnection adopts trolley state without replaying old commands. Earlier firmware without the motor-settings characteristic remains usable, with Settings adjustments disabled. Motion, Auto, lights, and audio continue after disconnect or app backgrounding.

BLE callbacks only enqueue commands. The Arduino loop applies commands and updates the motor, LEDs, and audio. Advertising resumes after disconnect. The onboard status LED is blue while advertising, green while connected, and magenta if BLE initialization fails. Hardware pin assignments remain unchanged. Motor PWM uses Arduino LEDC; RGB/RGBW output uses Adafruit NeoPixel.

### Operating modes

- **Manual:** With Auto off, Speed controls motion directly. The trolley continues until commanded to stop or change direction; passing the track magnet does not stop it.
- **Automatic:** Enabling Auto first requests a stop, waits for the trolley to stop and the passenger animation to finish, then waits a random 1–4 seconds. It chooses a random direction and a speed from 40% to just under 80% on the signed control scale, travels for 2–4 magnet detections, and requests a gradual stop. This cycle repeats while Auto remains enabled. One magnet at the house serves as the lap marker; stopping begins at the final detection, so the trolley coasts beyond it while decelerating.

Both operating modes use the selected theme. Except in Space, starting or reversing plays `ding-2.wav` and beginning a stop plays `ding-1.wav`. Space uses its warp departure/reversal/arrival sounds instead of those bells. Passing the magnet plays `ding-3.wav`, except at the final detection of an automatic trip. When the motor stops, dark moving pixels on the lower strip simulate passengers boarding and leaving. Passenger shadows fade their opacity in and out over 0.2 seconds at each end of their travel in both firmware and simulator.

An active USB data connection to a computer inhibits only motor power: both DRV8871 PWM outputs are held at zero while TinyUSB reports a connected, nonsuspended bus. Speed targets, the internal speed ramp, Auto, LEDs, sound, settings, and BLE commands continue normally. The loop refreshes motor output on USB connection/suspend/resume/disconnection changes even at a steady speed, and every PWM write rechecks USB. When the USB bus becomes inactive, motor output resumes at the current internal speed. This software interlock does not detect a power-only USB supply or a suspended computer connection.

### Themes

The upper strip has 16 pixels, the lower/interior strip has 24, and separate front/rear pixels indicate direction. Normally the leading end is white and the other end red; both are red while stopped. Direction lights use their normal theme behavior while Bluetooth is advertising or connected; they are blue during initialization or if BLE initialization fails. Party and Emergency customize the direction lights as described below.

| Theme | Lighting and sound behavior |
| --- | --- |
| Basic | Cyan upper strip with red moving dots indicating speed and direction while moving; white interior. No theme music. |
| Emergency | Alternating blue upper and interior flashes and blinking direction lights while moving, with `siren.mp3`. When stopped, the upper blue clusters stay lit and the interior returns to white. |
| Festive | Scrolling rainbow upper strip and interior dimming in response to music beats. Plays `believe.mp3` while moving. |
| Holidays | Green upper strip with a broad red chase, plus sparkles while moving. Two interior pixels at each end turn red/green according to direction during travel. Plays `jingle.mp3` while moving. |
| Northern Lights | Flowing emerald, teal, and violet curtains above, with overlapping white ripples across both strips on musical accents. Plays `wizards.mp3` while moving. The curtains slow and ripples fade during stopping; while stopped, a slow aurora continues above a warm white interior. Normal direction lights. |
| Party | Rainbow audio-spectrum display on the upper strip, random white interior flashes while moving, and a cycling hue on the leading direction light. Plays `sandstorm.mp3` while moving. |
| Space | Plays `warp.wav` on departure. Over its 2.6-second buildup, accelerates to 3× the chosen signed control speed, capped at 70% (5% → 15%; PWM mapping still uses the configured motor limits). At 2.6 seconds, both strips flash full RGBW white for 50 ms and fade for 350 ms over an outward blue-white pulse; global Lighting still applies. `warp-ambience.mp3` begins at the flash and loops during travel, with the rest of the startup WAV allowed to finish. Stop starts `warp-out.wav`, ends ambience, and ramps to zero over 3 seconds; the remaining sound tail finishes while stopped. Reversal finishes warp-out before a full departure in the opposite direction. Stopped: dim indigo stars and a warm white interior with normal passengers. Selecting Space while moving adopts cruise/ambience and ramps toward the boosted target. Normal direction lights and magnet-pass bell; no start/reversal/stop bells. |
| Spooky | Purple/green noise animation above and intermittent interior flickering with `short-circuit.wav`. The flicker sequence also briefly reduces motor speed before it ramps back toward the target. Effects continue while stopped. |
| Storm | Dark blue upper strip with moving white lightning, interior dimming, and `thunder.wav` effects, including while stopped. Plays `heavy-rain.mp3` while moving at 20% music-channel gain, also scaled by master Volume and the stopping fade. |
| Sugar Plum | Plum-purple upper strip with small pink and gold twinkles responding to musical attacks, plus a soft lavender interior with subtle white twinkles. Plays `sugarplum.mp3` while moving. Twinkles fade during stopping, leaving steady purple above and lavender inside. Normal direction lights. |
| Winter Bells | Deep blue upper strip with four groups of icy white bell pulses responding to musical attacks; louder passages extend the trails and send gold ripples from the center. Warm candlelight interior gently swells with occasional icy sparkles. Plays `CarolBells.mp3` while moving. Effects soften during stopping, then settle to blue above and warm white inside, with the normal passenger animation and direction lights. |

Theme music starts/repeats while moving, fades during a commanded stop, and stops when the motor stops. Changing themes stops the previous music. Volume and Lighting controls are independent of the operating mode and theme; muting sound does not disable the animations. Lighting scales every trolley pixel after gamma correction, including effects marked `direct`; zero produces a full blackout. Volume zero mutes music and effects without stopping their animations.

Party, Festive, Winter Bells, Sugar Plum, and Northern Lights use playback-synchronized audio analysis in firmware. `AudioOutputFFT` queues each spectrum/beat/source-energy frame at the center of its 512-sample window, including the music input's position in the mixer. `AudioOutputI2SClock` tracks transmitted DMA frames and interpolates within the current buffer. Before drawing both strips, the Arduino loop publishes only analysis whose samples have reached that playback position. Each LED tick gets the latest due spectrum, any due beats, and the peak due source energy; future analysis stays queued. Stops, new tracks, analysis enable changes, and output generations discard stale readings. The queue holds at most 32 frames. DMA callbacks only update integer playback counters; FFT and LED work remain in the Arduino loop. Source analysis remains independent of Volume, and TrolleySim retains its existing playback timing.

The I2S DMA callback uses `esp_timer_get_time()` directly: the SDK enables IRAM-safe I2S interrupts, but its Arduino `micros()` wrapper is flash-resident. A hardware core dump confirmed a cache-disabled panic in that wrapper while Stop opened `ding-1.wav` during music playback. Check the linked release and debug ELF files with `tests/check_audio_isr.py`; marking only the callback `IRAM_ATTR` is insufficient if it calls flash code.

Space uses the provided `warp.wav` and `warp-out.wav` on the second WAV effects channel, plus `warp-ambience.mp3` on the music channel. All three are mono 11025 Hz; WAVs use 16-bit PCM. The old generated Space clips and generator have been removed. Space suppresses `ding-2.wav` and `ding-1.wav`; the magnet-pass `ding-3.wav` remains enabled. Same-direction speed adjustments do not replay startup; during charging they retarget the remaining ramp, and during cruise they use the normal gradual ramp. New starts can interrupt warp-out. The 3-second deceleration starts with audible warp-out; its approximately 1.06-second remaining tail is allowed to finish. Natural audio EOF drains queued PCM through I2S without blocking the Arduino loop, so tails are not truncated.

Space firmware aligns its motion/visual timeline with the configured audio output queue: five 576-frame I2S DMA buffers plus the 64-frame mixer, about 267 ms at 11025 Hz. Startup audio is queued immediately, acceleration begins when it is audible, and the flash happens 2.6 seconds later at full boosted speed. Ambience is queued one output lead before the flash to reach the speaker with it. Stop similarly compensates warp-out playback before its 3-second deceleration. TrolleySim uses zero hardware compensation. Theme changes cancel Space effects and restore the selected speed with the normal ramp.

### Development checks

- `python3 tests/check_audio_sync.py` compiles the real FFT, arduinoFFT, mixer, and I2S playback-clock code with a host hardware double. It checks DMA interpolation, a fully buffered pipeline within one LED tick, FFT window-center timestamps, delayed LED consumption, source analysis at zero gain, natural-EOF audio draining, resets, backpressure, counter wrap, and bounded queues. Install PlatformIO dependencies first (`pio pkg install -e debug`) if `.pio/libdeps/` is missing.
- `python3 tests/check_audio_isr.py` checks both built firmware ELF files for flash-resident calls from the I2S callback and verifies that its timer is in IRAM. Run after building release and debug; a single ELF path can be supplied to inspect an archived build. Host audio checks also reject Arduino `micros()` calls during simulated DMA interrupts.
- `python3 tests/check_filesystem.py` validates the portable SPIFFS builder, decodes every project audio file through the image's page indexes, and checks SDK layout/magic, hidden files, capacity errors, and repeatable packing.
- `python3 tests/check_simulator.py` checks the local Swift simulator in `TrolleySim/`, including ramping, Auto trips, passenger opacity fades in C++/Swift, mute, blackout, persistence, firmware theme/resource agreement, Space timed motor ramps, 70% control cap, warp/ambience event/phase/RGBW parity, and supplied audio format/resource agreement, and Winter Bells, Sugar Plum, and Northern Lights RGBW frame parity between C++ and Swift. Open `TrolleySim/TrolleySim.xcodeproj` to run on macOS or iOS; see `TrolleySim/README.md`.
- `python3 tests/check_protocol.py` compiles host C++ and Swift checks for protocol validation, signed speed, dynamic theme catalogs, the iOS slider's center zone and speed mapping, and the simulator's sticky zero detent, including packets exchanged between both implementations.
- `python3 tests/check_motor_settings.py` compiles the actual firmware handlers with host USB/PWM/NVS doubles to check the USB output-only interlock, unchanged motion/Auto state, live limit and frequency changes, min/max rejection, PWM rollback, delayed saves, restore, and write retries. Protocol checks also cover motor-setting packets and all six frequency choices; Bluetooth checks cover handshake/readback, rapid edits, limit ordering, and discarded settings on reconnect.
- `python3 tests/check_bluetooth.py` drives the actual Swift Bluetooth client with a host transport double to check automatic reconnection, failures, Bluetooth power recovery, discarded commands, and message replacement/expiry.
- Build both firmware configurations with `pio run -e release` and `pio run -e debug`.
- Build audio images with `pio run -e debug -t buildfs` (or `-e release`), then upload with `pio run -e debug -t uploadfs`. The shared `tools/platformio_spiffs.py` hook uses the bundled Espressif Python generator so these tasks work on Apple Silicon without the Intel-only `mkspiffs` executable. See `tools/README.md`.
- Build the iOS app using `TrolleyApp/TrolleyApp.xcodeproj` (iOS 18 or later). Bluetooth privacy usage text is configured in `project.xcproj`.
- Real BLE discovery, motor output, audio playback, and automatic lap stopping need validation on a physical trolley and iPhone; the iOS Simulator has no real BLE connection.

# Notes

- Keep this file up to date.

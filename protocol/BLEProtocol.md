# ElectroTrolley Bluetooth protocol

Version 1 follows RGBWings' command/result/state/catalog structure, using a
separate service so the apps cannot accidentally control each other's devices.
The firmware uses [NimBLE-Arduino](../platformio.ini) and `TrolleyApp` uses CoreBluetooth and SwiftUI.
There is no Wi-Fi or HomeKit dependency.

## Discovery and connection

Local name: `ElectroTrolley`. The service UUID is in the advertisement; the name
is in the scan response. Advertising resumes after disconnect. One controlling
central and one outstanding command are supported. No pairing/bonding is required.

Every UUID ends in `-6e89-4b4a-a2c4-3f9049e62410`:

| Attribute | Prefix | Properties |
| --- | --- | --- |
| Service | `d7b10000` | Primary service |
| Command | `d7b10001` | Write with response |
| Result | `d7b10002` | Read, indicate |
| State | `d7b10003` | Read, notify |
| Theme catalog | `d7b10004` | Read; supports GATT long reads |
| Motor settings | `d7b10005` | Read, notify |

The app discovers the four original characteristics and Motor settings, subscribes
to Result, State, and Motor settings, and reads State, Motor settings, and the
complete Theme catalog before enabling controls. Motor settings is an additive
version-1 extension: older firmware without that characteristic still connects,
with settings adjustments disabled. The original six-byte State is unchanged.
CoreBluetooth handles long reads. It scans by service UUID and connects to the
first matching trolley. Every connection reloads the catalog and current state.
Unsupported versions and malformed data disable controls and show an error.
Disconnects, failed connection attempts, and command/read timeouts clear queued
commands and schedule another scan after one second. Scanning waits while
Bluetooth is unavailable and resumes automatically when it turns on. A failed
handshake also disconnects before retrying. Disconnect/error messages are centered
at the bottom, remain for three seconds, then fade out over 0.3 seconds. A new
message cancels the previous dismissal and gets its own three-second display.

The trolley continues its current motion, automatic trips, lights, and audio
after disconnection or app backgrounding. Reconnection adopts trolley state and
never replays commands. Theme, Lighting, Volume, motor limits, PWM frequency, and Default Speed are saved to NVS after
one second without a settings change. On reboot, Auto is off and speed is zero;
the first-boot defaults are Basic, Lighting 50%, Volume 100%, motor limits
30%–75%, PWM 500 Hz, and Default Speed 5%. Motor settings restore before the PWM pins are attached.

## Theme catalog

Binary bytes: `[version=1, count, id, UTF-8 name, NUL, id, UTF-8 name, NUL, ...]`.
The entire value must fit within 512 bytes. IDs must be unique; names must be
nonempty. The app displays names and order supplied by the trolley, without a
hard-coded theme list. Themes are displayed alphabetically; IDs remain stable.

| ID | Theme |
| --- | --- |
| 1 | Basic |
| 8 | Emergency |
| 2 | Festive |
| 3 | Holidays |
| 11 | Northern Lights |
| 4 | Party |
| 7 | Space |
| 5 | Spooky |
| 6 | Storm |
| 10 | Sugar Plum |
| 9 | Winter Bells |

## Commands and confirmation

Every command is exactly four bytes: `[version=1, sequence, command, value]`.
The app increments the one-byte sequence with wraparound. Values are absolute
settings, not relative changes. Speed is a two's-complement signed int8.

| Command | Setting | Value | Effect |
| --- | --- | --- | --- |
| 1 | Theme | Catalog ID | Select theme and stop previous theme music. |
| 2 | Auto | 0 or 1 | 1 starts the automatic trip state machine from a stop; 0 disables Auto and requests a stop. |
| 3 | Speed | −100…100 | Disables Auto and sets signed target speed; negative reverses, zero stops. |
| 4 | Lighting | 0…100 | Global brightness, including direct effects; zero blacks out all trolley LEDs. |
| 5 | Volume | 0…100 | Master audio gain; zero mutes, nonzero uses the existing logarithmic curve. |
| 6 | Minimum motor speed | 0…99 | Set minimum PWM duty percentage; must remain below the current maximum. |
| 7 | Maximum motor speed | 1…100 | Set maximum PWM duty percentage; must remain above the current minimum. |
| 8 | Motor PWM | 0…5 | Select the frequency by index: 50, 100, 500, 1000, 2500, 5000 Hz. |
| 9 | Default Speed | 5…50 | Save the magnitude used by the iOS Rev/Fwd buttons; leaves current motion and Auto unchanged. |

Motor speed maps into the configured PWM range (30–75% by default) and ramps gradually. The iOS
app treats the middle 10% of slider travel as zero and centers the thumb when
released there. Each outer 45% maps from 0% to 100% speed in its direction: the
first 75% of that active travel maps linearly to 0–30% speed, and the final 25%
maps linearly to 30–100%. The inverse mapping positions the thumb correctly for
button presses, readback, Auto trips, and reconnects. Entering zero produces
selection haptics. Reverse, Stop, and Forward buttons send Speed −Default Speed,
0, and +Default Speed, respectively, disabling Auto. Default Speed starts at 5%.
The onboard status LED is independent of the Lighting slider.

While the ESP32-S3 detects an active USB host data connection, both motor PWM
outputs stay off. This affects only physical motor power: commands, requested
speed, the internal ramp, Auto, lights, and sound continue normally. Motor output
resumes at the current internal speed when the bus becomes inactive. Detection
uses TinyUSB bus connection/suspend state and does not require an open serial
monitor; it does not detect a power-only cable or a suspended host.

The upper-left Settings button appears only when the trolley connection is ready
and opens a panel with an upper-right X close button. Disconnecting closes the panel.
Its sliders send commands while dragged. Minimum and maximum are constrained in
both the app and firmware, with at least a one-percentage-point gap. Changing
limits immediately recalculates the motor target from the existing signed speed,
using the normal ramp without changing Auto or replaying start/stop bells.
Frequency changes briefly clear both direction outputs, reconfigure both LEDC
channels at 10-bit resolution, and restore the current duty. A failed change
restores the previous frequency and reports status 7 without saving the new value.
The Default Speed slider ranges from 5% to 50% and changes only the speed used by
future button presses. It is a control-scale percentage, independent of the
minimum/maximum PWM duty percentages.

Result is four bytes: `[version=1, sequence, command, status]`.

| Status | Meaning |
| --- | --- |
| 0 | Applied |
| 1 | Unsupported protocol version |
| 2 | Unknown command |
| 3 | Incorrect length |
| 4 | Value out of range |
| 5 | Theme unavailable |
| 6 | Busy; command not queued |
| 7 | Motor PWM reconfiguration failed |
| 255 | No command result yet (initial readable value only) |

Invalid commands leave state unchanged. Writes shorter than the three-byte
header cannot receive a correlated Result. BLE callbacks copy writes to a bounded
queue; validation and all effects run on the Arduino loop. Commands from a lost
connection are discarded before execution.

The app waits for both the ATT write acknowledgement and a matching Result, then
reads State and Motor settings before sending the next command (State alone on
older firmware). Result may arrive before the write
acknowledgement; State notifications may arrive before either. While a command is
in flight, slider drags and theme choices retain only the latest unsent value per
setting. Dependent limit commands are reordered to expand the range before
shrinking it, preserving minimum < maximum even after rapid edits are coalesced.
Speed and Auto supersede each other's unsent commands. Sliders remain
usable during confirmation and retain local drag positions. Rejections clear
queued values and read state; a timeout clears queued values and disconnects.
Commands are never automatically retried after an uncertain outcome.

## State

State is six bytes, initially readable and notified whenever it changes:

| Offset | Type | Meaning |
| --- | --- | --- |
| 0 | uint8 | Version, 1 |
| 1 | uint8 | Current theme ID |
| 2 | uint8 | Auto enabled, 0 or 1 |
| 3 | int8 | Signed target speed, −100…100 |
| 4 | uint8 | Lighting, 0…100 |
| 5 | uint8 | Volume, 0…100 |

Speed reports the requested target, not measured motion. Automatic departures
and stops update it too. Example: `01 04 00 CE 32 64` means Party, manual mode,
−50% speed, 50% Lighting, 100% Volume. Speed −100 is encoded as `9C`, zero as
`00`, and +100 as `64`.

## Motor settings

This characteristic is five bytes, initially readable and notified when changed:

| Offset | Type | Meaning |
| --- | --- | --- |
| 0 | uint8 | Version, 1 |
| 1 | uint8 | Minimum PWM duty percentage, 0…99 |
| 2 | uint8 | Maximum PWM duty percentage, 1…100; strictly greater than minimum |
| 3 | uint8 | PWM frequency index, 0…5 |
| 4 | uint8 | Default Speed for the iOS Rev/Fwd buttons, 5…50 |

For example, `01 1E 4B 02 05` means 30% minimum, 75% maximum, 500 Hz, and Default Speed 5%.
The app uses queued values while commands are pending and adopts firmware values
after readback or reconnect. Motor settings never restore motion at boot.
Earlier four-byte motor settings are also accepted, using a fixed 5% button speed
with Default Speed adjustment disabled until the firmware is updated.

## Validation

Run `python3 tests/check_protocol.py` for host C++/Swift validation and shared
wire fixtures. Run `python3 tests/check_motor_settings.py` for the actual firmware
handlers with PWM/NVS doubles, including live changes, rejected limits, PWM
rollback, save timing, restore, and write retries. Run `python3 tests/check_bluetooth.py` for host integration checks
of reconnects, failed writes/connections, radio recovery, command clearing, and
message replacement/expiry, motor readbacks, and rapid limit edits using the real
Swift client and a transport double.
Build firmware with `pio run -e release` and `pio run -e debug`.
Build the iOS target in `TrolleyApp/TrolleyApp.xcodeproj` or use:

```sh
xcodebuild -project TrolleyApp/TrolleyApp.xcodeproj -scheme TrolleyApp \
  -configuration Debug -sdk iphoneos -destination 'generic/platform=iOS' \
  CODE_SIGNING_ALLOWED=NO build
```

On physical hardware, verify discovery/reconnect, each theme read from the
catalog, Auto departure/lap/stop cycles, signed speed and center snap, true
Lighting blackout and Volume mute, and reconnect while Auto is running.
Also verify the six PWM frequencies, live motor calibration in both directions,
and saved motor limits/frequency after a power cycle.
Verify the USB motor interlock with an active computer connection and no serial
monitor, including connection at a steady speed, reversal, PWM-frequency changes,
disconnect, host suspend/resume, and continued LEDs/audio/Auto/BLE behavior.
The iOS Simulator does not provide real BLE communication.

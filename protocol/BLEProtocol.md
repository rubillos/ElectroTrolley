# ElectroTrolley Bluetooth protocol

Version 1 follows RGBWings' command/result/state/catalog structure, using a
separate service so the apps cannot accidentally control each other's devices.
The firmware uses NimBLE-Arduino 2.5.1; `TrolleyApp` uses CoreBluetooth and SwiftUI.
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

The app discovers all four characteristics, subscribes to Result and State,
and reads State and the complete Theme catalog before enabling controls.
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
never replays motion commands. Theme, Lighting, and Volume are saved to NVS after
one second without a settings change. On reboot, Auto is off and speed is zero;
the first-boot defaults are Basic, Lighting 50%, and Volume 100%.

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

Motor speed maps into the original 30–75% PWM range and ramps gradually. The app
snaps within ±4% to zero and holds zero until dragging beyond ±8%. Entering zero
produces selection haptics. A Stop button sends Speed 0 and disables Auto.
The onboard status LED is independent of the Lighting slider.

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
| 255 | No command result yet (initial readable value only) |

Invalid commands leave state unchanged. Writes shorter than the three-byte
header cannot receive a correlated Result. BLE callbacks copy writes to a bounded
queue; validation and all effects run on the Arduino loop. Commands from a lost
connection are discarded before execution.

The app waits for both the ATT write acknowledgement and a matching Result, then
reads State before sending the next command. Result may arrive before the write
acknowledgement; State notifications may arrive before either. While a command is
in flight, slider drags and theme choices retain only the latest unsent value per
setting. Speed and Auto supersede each other's unsent commands. Sliders remain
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

## Validation

Run `python3 tests/check_protocol.py` for host C++/Swift validation and shared
wire fixtures. Run `python3 tests/check_bluetooth.py` for host integration checks
of reconnects, failed writes/connections, radio recovery, command clearing, and
message replacement/expiry using the real Swift client and a transport double.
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
The iOS Simulator does not provide real BLE communication.

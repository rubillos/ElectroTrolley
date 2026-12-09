# TrolleySim

Open `TrolleySim.xcodeproj` and run the **TrolleySim** scheme on **My Mac**, an iPhone/iPad simulator, or an iOS 18+ device. macOS 15+ is supported. No trolley or Bluetooth connection is needed; the controls drive a local simulation.

The original `graphics/trolley.png` appears on black. Scaled window masks put the 16 upper LEDs behind the cupola glass and the 24 interior LEDs behind the passenger and door windows. The photo's frames and passenger texture remain visible. Front and rear lamps show direction. Lighting zero blacks out all simulated lamps.

Each strip LED casts an individual soft-edged cone, upward into the cupola or downward into the passenger windows. Cones widen away from broad, blurred emitter bases and fade with distance. A diffuse halo around each LED overlaps its neighbors near the strip, filling the dark wedges between cone tips. Overlapping light adds in linear color space, allowing adjacent colors to blend while retaining the individual sources and the window frames.

The body is shown at 64% opacity against black, halfway between the original full brightness and the earlier 28% night treatment. LED rendering uses boosted exposure and two glow layers so the lights stand out strongly against the dim body; this display treatment leaves the simulator's underlying LED values and Lighting slider unchanged. The night-themed app icon is in `TrolleySim/Assets.xcassets/AppIcon.appiconset/`, with iOS and macOS sizes. Its built-in imagegen prompt is saved at `graphics/trolley-sim-app-icon-prompt.txt`.

Passenger lighting and its glow are reduced by 20% after display exposure. The simulated W channel is separate from RGB through mixing and gamma correction, then displayed as warm white. Interior lighting, leading direction lamps, and W-based sparkles use that warm emitter; RGB effects keep their original colors, and RGB+W flashes combine both sources.

The controls follow TrolleyApp: eleven themes in alphabetical order, Auto, backward-play/stop/forward-play symbol buttons, signed Speed with the same sticky zero detent, Lighting, and Volume. The project compiles the existing `TrolleyApp/TrolleyApp/TrolleyProtocol.swift` directly, sharing its control identifiers and detent implementation. Theme, Lighting, and Volume are saved after a second without changes; Speed and Auto start at zero/off each launch. The direction buttons request −50%, 0%, and +50% speed and turn off Auto. They retain Reverse, Stop, and Forward accessibility labels and show tooltips on macOS.

Motor output ramps at 50 PWM percentage points per second toward the firmware's 30–75% operating range. The white dot below the artwork shows position on a virtual loop; cyan marks the magnet. A full lap takes eight seconds at 75% PWM. Manual mode continues through magnet passes. Auto stops first, waits for boarding and a random 1–4 second delay, then runs in a random direction at 40–79% control speed for 2–4 magnet passes before slowing down. Dark interior pixels show boarding after a stop, with smooth 0.2-second opacity fades at the beginning and end, matching the firmware.

Bundled audio is copied from `data/`: start/stop/pass bells, theme music, short circuit, and thunder. Music loops while moving, changes with the theme, and fades during stops. Storm rain uses 20% music gain. Volume uses the firmware's logarithmic gain curve. Festive, Party, Winter Bells, Sugar Plum, and Northern Lights analyze source PCM before volume is applied, so muting does not freeze their effects.

Winter Bells plays `CarolBells.mp3`. Four groups of four upper LEDs ring icy white over deep blue in response to audio attacks, with longer overlapping trails as the music builds. Strong accents send gold ripples outward from the center. The interior glows with warm candlelight and occasional icy sparkles. The effects soften during a commanded stop and settle to blue above and warm white inside; direction lights and passenger boarding retain their normal behavior. Pulses respond to audio energy rather than a recording-specific cue timeline.

Sugar Plum plays `sugarplum.mp3`, ringing small pink and gold clusters over a plum-purple upper strip with soft lavender interior twinkles. Northern Lights plays `wizards.mp3`, with flowing emerald/teal/violet curtains and overlapping white ripples across both strips on musical accents. Both respond to source audio while muted, fade their musical accents during stopping, and keep normal direction lights and passenger boarding. Sugar Plum settles to purple/lavender; Northern Lights keeps a slow aurora above a warm white interior.

This is a visual/audio preview of the behavior in `src/main.cpp`, not an emulator of ESP32 timing, motor dynamics, or track hardware. Random effects, lightning paths, the spectrum analyzer, and the screen's normalized LED intensity approximate the hardware. Space keeps its currently implemented red-and-white lighting without inventing the inactive warp sequence.

Run the model checks from the repository root:

```sh
python3 tests/check_simulator.py
```

The checks exercise actual simulator control logic, ramping, reversals, repeated automatic trips, passenger fades in C++ and Swift, mute, blackout, persistence, and theme/resource agreement with the firmware. Winter Bells, Sugar Plum, and Northern Lights also compare all RGBW strip pixels against the compiled C++ animations across musical attacks, crescendos, stopping, and restart. The existing protocol and Bluetooth checks remain separate.

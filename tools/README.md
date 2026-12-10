# Filesystem builds

`platformio.ini` loads `platformio_spiffs.py` for both debug and release. It replaces the SPIFFS packing action with `spiffs_image.py`, which runs Espressif's Python generator in PlatformIO's own Python process. The installed `mkspiffs` package contains Intel-only macOS binaries, so it cannot run on an Apple Silicon Mac without Rosetta.

The standard tasks work as usual:

```sh
pio run -e debug -t buildfs
pio run -e debug -t uploadfs
```

Use `-e release` for the release environment. PlatformIO supplies the partition size and upload offset; its upload transport and port detection are unchanged. The image uses the pinned Arduino SDK's SPIFFS layout: 256-byte pages, 4096-byte blocks, 32-byte object names, four metadata bytes, and magic numbers that include the partition length. Files are sorted for repeatable builds, and hidden files such as `.DS_Store` are excluded.

The unmodified [spiffsgen.py](vendor/spiffsgen.py) comes from [Espressif ESP-IDF v5.5](https://github.com/espressif/esp-idf/blob/v5.5/components/spiffs/spiffsgen.py) and is distributed under the [Apache 2.0 license](vendor/LICENSE.spiffsgen). It is bundled so filesystem builds require no additional downloads or Python packages.

Run `python3 tests/check_filesystem.py` to validate packing and read every project audio file back through the image's SPIFFS page indexes.

Space uses the supplied `data/warp.wav`, `data/warp-ambience.mp3`, `data/warp-out.wav`, and `data/warp-flip.wav`, with matching copies in `TrolleySim/TrolleySim/Audio/`. The former generated Space clips and `generate_space_audio.py` have been removed. All four replacements are mono at 11025 Hz, matching the bells because the mixer does not resample; WAVs use 16-bit PCM. Startup ramps to 30% of the final motor target before jumping to full speed at its 2.6-second flash/ambience cue. The stop ramp lasts 3 seconds while the complete approximately 4.06-second warp-out clip is allowed to finish. Reversal plays warp-flip over continuing ambience and uses the normal motor ramp through zero. After replacing audio, build and upload the SPIFFS image as well as the firmware.

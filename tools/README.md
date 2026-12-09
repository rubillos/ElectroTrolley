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

Space's original warp effects are generated without external recordings or Python packages:

```sh
python3 tools/generate_space_audio.py
python3 tools/generate_space_audio.py --check
```

The generator writes matching copies into `data/` and `TrolleySim/TrolleySim/Audio/`: a 1.2-second departure (0.8-second rising whine plus 0.4-second whoosh), a 0.4-second reversal whoosh, and a 0.6-second descending arrival. All are mono 16-bit PCM at 11025 Hz, matching the bells because the firmware mixer does not resample simultaneous inputs. The effects have short fades at their boundaries and peak at 65% full scale to leave headroom for bells. After adding or regenerating audio, build and upload the SPIFFS image as well as the firmware.

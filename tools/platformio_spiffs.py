"""Replace only PlatformIO's SPIFFS packing action; retain its upload targets."""
import importlib.util
from pathlib import Path

from SCons.Script import COMMAND_LINE_TARGETS

Import("env")


def build_spiffs(target, source, env):
    script = Path(env.subst("$PROJECT_DIR")) / "tools" / "spiffs_image.py"
    spec = importlib.util.spec_from_file_location("trolley_spiffs_image", script)
    builder = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(builder)
    count = builder.build_image(
        source[0].get_abspath(), target[0].get_abspath(),
        int(env.subst("$FS_SIZE"), 0),
        int(env.subst("$FS_PAGE"), 0), int(env.subst("$FS_BLOCK"), 0),
    )
    print(f"SPIFFS: packed {count} files into the {int(env.subst('$FS_SIZE'), 0):,}-byte partition")
    return 0


if (env.BoardConfig().get("build.filesystem") == "spiffs"
        and {"buildfs", "uploadfs", "uploadfsota"}.intersection(COMMAND_LINE_TARGETS)
        and "nobuild" not in COMMAND_LINE_TARGETS):
    image = env.File(env.subst("$BUILD_DIR/${ESP32_FS_IMAGE_NAME}.bin"))
    # The platform has already created this node and its uploader dependency.
    # Change its executor action rather than creating another build/upload target.
    image.get_executor().set_action_list(env.VerboseAction(
        build_spiffs, "Building SPIFFS image with Espressif's Python generator: $TARGET",
    ))
    env.Depends(image, [
        env.File("$PROJECT_DIR/tools/platformio_spiffs.py"),
        env.File("$PROJECT_DIR/tools/spiffs_image.py"),
        env.File("$PROJECT_DIR/tools/vendor/spiffsgen.py"),
    ])

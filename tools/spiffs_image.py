"""Build the trolley's SPIFFS image with Espressif's portable Python generator."""
import importlib.util
from pathlib import Path
import tempfile


def build_image(data_dir, output, image_size, page_size=256, block_size=4096):
    data_dir, output = Path(data_dir), Path(output)
    if not data_dir.is_dir():
        raise FileNotFoundError(f"Missing filesystem data directory: {data_dir}")

    source = Path(__file__).parent / "vendor" / "spiffsgen.py"
    spec = importlib.util.spec_from_file_location("trolley_spiffsgen", source)
    generator = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(generator)

    # Match the pinned Arduino ESP32-S3 SDK: 32-byte names, four metadata
    # bytes, little endian, magic + magic length, unaligned index tables.
    config = generator.SpiffsBuildConfig(
        page_size, generator.SPIFFS_PAGE_IX_LEN,
        block_size, generator.SPIFFS_BLOCK_IX_LEN, 4, 32,
        generator.SPIFFS_OBJ_ID_LEN, generator.SPIFFS_SPAN_IX_LEN,
        True, True, "little", True, True, False,
    )
    filesystem = generator.SpiffsFS(image_size, config)
    files = sorted(
        path for path in data_dir.rglob("*")
        if path.is_file() and not any(part.startswith(".") for part in path.relative_to(data_dir).parts)
    )
    try:
        for path in files:
            name = "/" + path.relative_to(data_dir).as_posix()
            if len(name.encode("utf-8")) >= config.obj_name_len:
                raise ValueError(f"SPIFFS filename must fit in 31 bytes including '/': {name}")
            filesystem.create_file(name, str(path))
    except generator.SpiffsFullError as error:
        raise ValueError(f"Files in {data_dir} exceed the {image_size:,}-byte SPIFFS partition") from error

    image = filesystem.to_binary()
    if len(image) != image_size:
        raise ValueError(f"SPIFFS image is {len(image)} bytes; expected {image_size}")
    output.parent.mkdir(parents=True, exist_ok=True)
    # Replace the previous image only after all input files fit and serialize.
    temporary_path = None
    try:
        with tempfile.NamedTemporaryFile(dir=output.parent, prefix=output.name + ".", delete=False) as temporary:
            temporary_path = Path(temporary.name)
            temporary.write(image)
        temporary_path.replace(output)
    finally:
        if temporary_path is not None:
            temporary_path.unlink(missing_ok=True)
    return len(files)

"""Compare the partial-render LVGL flush with an independent Pillow reference."""

import argparse
import hashlib
import io
from pathlib import Path
import struct
import subprocess

from PIL import Image, ImageDraw, ImageOps


SIZE = (320, 240)


def marked_image(path, size):
    width, height = size
    image = Image.new("RGB", size, (96, 128, 160))
    draw = ImageDraw.Draw(image)
    for x in range(8, width, 16):
        draw.line((x, 0, x, height), fill=(160, 180, 190), width=1)
    for y in range(8, height, 16):
        draw.line((0, y, width, y), fill=(160, 180, 190), width=1)
    draw.rectangle((0, 0, width - 1, 7), fill=(245, 60, 80))
    draw.rectangle((0, height - 8, width - 1, height - 1), fill=(220, 170, 30))
    draw.rectangle((0, 0, 7, height - 1), fill=(45, 205, 100))
    draw.rectangle((width - 8, 0, width - 1, height - 1), fill=(55, 65, 240))
    draw.ellipse((width//2-24, height//2-24, width//2+24, height//2+24),
                 outline=(248, 248, 245), width=5)
    draw.rectangle((width//2-28, height//2-22, width//2-22, height//2-16),
                   fill=(245, 85, 35))
    image.save(path, quality=98, subsampling=0)


def flush(path):
    return struct.unpack("<76800H", path.read_bytes())


def rgb_frame(pixels):
    return Image.frombytes("RGB", SIZE, bytes(c for p in pixels for c in (
        (p >> 11) * 255 // 31, (p >> 5 & 63) * 255 // 63, (p & 31) * 255 // 31)))


def asset_hash(name):
    value = 1469598103934665603
    for byte in name.encode("ascii"):
        value = ((value ^ byte) * 1099511628211) & ((1 << 64) - 1)
    return value


def extract_images(data):
    def uint32(offset):
        return struct.unpack_from("<I", data, offset)[0]

    def table(offset, count, size):
        start = struct.unpack_from("<Q", data, offset)[0]
        return [start + size * i for i in range(uint32(count))]

    assets = [(struct.unpack_from("<Q", data, pos)[0], uint32(pos + 8))
              for pos in table(144, 48, 40)]
    files = table(152, 52, 32)
    groups = table(160, 56, 16)
    variants = table(168, 60, 24)
    title_assets = {h: i for h, i in assets}
    titles = [title_assets[asset_hash(f"ui.title.bg{index}")] for index in range(1, 4)]

    def file_bytes(file_index):
        offset, size = struct.unpack_from("<QI", data, files[file_index])
        return data[offset:offset + size]

    def variant_file(group, delta):
        first = uint32(groups[group] + 8)
        return assets[uint32(variants[first + delta]) - 1][1]

    frame_zero = table(104, 28, 24)[0]
    reader_asset = struct.unpack_from("<H", data, frame_zero + 14)[0] - 1
    return {
        "reader": file_bytes(assets[reader_asset][1]),
        "title-initial": file_bytes(titles[0]),
        "title-extra-focus": file_bytes(titles[0]),
        "title-return": file_bytes(titles[0]),
        "title-after-start": file_bytes(titles[1]),
        "title-after-next": file_bytes(titles[2]),
        "gallery-ev002": file_bytes(variant_file(0, 0)),
        "gallery-ev004a": file_bytes(variant_file(3, 0)),
        "gallery-ev004b": file_bytes(variant_file(3, 1)),
    }


def compare(output, name, source_bytes):
    content = flush(output / f"{name}-art-flush.rgb565")
    background = flush(output / f"{name}-bg-flush.rgb565")
    source = Image.open(io.BytesIO(source_bytes)).convert("RGB")
    viewport = (320, 180) if name == "reader" else SIZE
    if name.startswith("title"):
        assert source.width * 240 == source.height * 320, "title needs width-fit reference"
        reference = source.resize(SIZE, Image.Resampling.BILINEAR)
    else:
        reference = ImageOps.fit(source, viewport, Image.Resampling.BILINEAR)

    actual = rgb_frame(content)
    actual.save(output / f"{name}-art-flush.png")
    reference.save(output / f"{name}-reference.png")
    rgb_frame(flush(output / f"{name}-flush.rgb565")).save(output / f"{name}-flush.png")
    count = viewport[0] * viewport[1]
    mask = [a != b for a, b in zip(content[:count], background[:count])]
    edges = [sum(not mask[i] for i in indices) for indices in (
        range(0, count, 320), range(319, count, 320), range(320), range(count - 320, count))]
    abs_errors = [abs(a - b) for a, b in zip(actual.tobytes()[:count * 3], reference.tobytes())]
    mae = sum(abs_errors) / len(abs_errors)
    print(f"{name}: input={source.size} sha={hashlib.sha256(source_bytes).hexdigest()} "
          f"art_pixels={sum(mask)}/{count} blank_edges_LRTB={edges} mean_abs_error_RGB={mae:.2f}",
          flush=True)
    assert edges == [0, 0, 0, 0], f"{name} has an uncovered edge"
    assert sum(mask) == count, f"{name} has uncovered interior pixels"
    assert mae < 12.0, f"{name} exceeds the pixel-error bound"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("exe", type=Path)
    parser.add_argument("pack", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    wide = output / "marked-wide.jpg"
    portrait = output / "marked-portrait.jpg"
    marked_image(wide, (256, 144))
    marked_image(portrait, (160, 256))
    with (output / "host-gallery.log").open("wb") as log:
        subprocess.run([args.exe.resolve(), args.pack.resolve(), "--gallery-regression", wide, portrait],
                       cwd=output, stdout=log, stderr=subprocess.STDOUT, timeout=40, check=True)
    sources = {"marked-wide": wide.read_bytes(), "marked-portrait": portrait.read_bytes()}
    sources.update(extract_images(args.pack.read_bytes()))
    for name, source in sources.items():
        compare(output, name, source)
    assert (output / "gallery-ev004a-art-flush.rgb565").read_bytes() != (
        output / "gallery-ev004b-art-flush.rgb565").read_bytes(), "stale difference image"
    assert (output / "title-initial-art-flush.rgb565").read_bytes() == (
        output / "title-return-art-flush.rgb565").read_bytes(), "title changed on return"


if __name__ == "__main__":
    main()

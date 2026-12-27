#!/usr/bin/env python3
"""Render the real HAndglass drawing code on ESPHome's native host target."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / ".render-build"
WIDTH, HEIGHT, FPS = 320, 240, 24


def call(*args, **kwargs):
    subprocess.run(args, check=True, **kwargs)


def build_capture():
    # Use exactly the firmware's ESPHome font declarations and code generation.
    hardware = (ROOT / "cores3-hardware.yaml").read_text()
    fonts = hardware.split("\nfont:\n", 1)[1].split("\ndisplay:\n", 1)[0]
    includes = ["capture.h", *(path.name for path in sorted(ROOT.glob("*.h")))]
    BUILD.mkdir(exist_ok=True)
    for name in includes:
        source = Path(__file__).with_name(name) if name == "capture.h" else ROOT / name
        destination = BUILD / name
        if not destination.exists() or destination.read_bytes() != source.read_bytes():
            shutil.copyfile(source, destination)
    config = BUILD / "capture.yaml"
    config.write_text(f"""esphome:
  name: handglass-capture
  build_path: native-build
  includes: [{', '.join(includes)}]
  on_boot:
    then:
      - lambda: |-
          static handglass_capture::Capture capture{{{{}}, id(regular), id(large), id(xcel_dots), id(terminal_text), id(terminal_braille)}};
          const char *selection = std::getenv("HANDGLASS_SELECTION");
          capture.run(std::getenv("HANDGLASS_FRAMES"), selection ? selection : "");
          std::exit(0);
host:
display: []
font:
{fonts}""")
    call("esphome", "compile", str(config), cwd=BUILD)
    program = BUILD / ".esphome/native-build/.pioenvs/handglass-capture/program"
    if not program.is_file():
        raise SystemExit(f"ESPHome host executable not found: {program}")
    return program


def convert(source, output):
    size = source.stat().st_size
    frame_size = WIDTH * HEIGHT * 3
    if not size or size % frame_size:
        raise ValueError(f"Incomplete capture: {source}")
    input_args = ("ffmpeg", "-loglevel", "error", "-y", "-f", "rawvideo", "-pixel_format", "rgb24",
                  "-video_size", f"{WIDTH}x{HEIGHT}", "-framerate", str(FPS), "-i", str(source))
    scale = "scale=iw*2:ih*2:flags=neighbor"
    if size == frame_size:
        target = output / "screens" / f"{source.stem}.png"
        target.parent.mkdir(parents=True, exist_ok=True)
        call(*input_args, "-vf", scale, "-frames:v", "1", "-update", "1", str(target))
    elif source.stem == "showcase":
        from soundtrack import write_score

        audio = source.with_suffix(".wav")
        write_score(audio, size // frame_size / FPS)
        output.mkdir(parents=True, exist_ok=True)
        call(*input_args, "-i", str(audio), "-vf", scale, "-c:v", "libx264", "-crf", "17",
             "-pix_fmt", "yuv420p", "-c:a", "aac", "-b:a", "160k", "-movflags", "+faststart",
             "-shortest", str(output / "showcase.mp4"))
    elif source.stem == "teaser":
        gif(output / "showcase.gif", input_args, f"{scale},fps=16")
    else:
        gif(output / "effects" / f"{source.stem}.gif", input_args, f"{scale},fps=16")


def gif(target, input_args, filters):
    target.parent.mkdir(parents=True, exist_ok=True)
    palette = f"{filters},split[pixels][colors];[colors]palettegen=stats_mode=diff[palette];"
    apply_palette = "[pixels][palette]paletteuse=dither=bayer:bayer_scale=4:diff_mode=rectangle"
    call(*input_args, "-filter_complex", palette + apply_palette, "-loop", "0", str(target))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--only", help="One output stem, e.g. terminal-amber-home or graphic-flame-effect")
    parser.add_argument("--output", type=Path, default=ROOT / "media")
    args = parser.parse_args()
    program = build_capture()
    with tempfile.TemporaryDirectory(prefix="frames-", dir=BUILD) as work:
        call(str(program), cwd=work, env={**os.environ, "HANDGLASS_FRAMES": work,
                                         "HANDGLASS_SELECTION": args.only or ""})
        files = sorted(Path(work).glob("*.rgb"))
        if not files:
            parser.error(f"no capture named {args.only!r}")
        for source in files:
            convert(source, args.output.resolve())


if __name__ == "__main__":
    main()

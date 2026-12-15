"""Create a silent Satchel MJPEG stream from a local video using ffmpeg."""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile

def convert(source, output):
    with tempfile.TemporaryDirectory() as tmp:
        pattern = Path(tmp) / "%09d.jpg"
        subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-i", str(source.resolve()),
                        "-an", "-vf", "fps=10,scale=160:120:force_original_aspect_ratio=decrease,pad=160:120:(ow-iw)/2:(oh-ih)/2",
                        "-pix_fmt", "yuvj420p", "-q:v", "5", str(pattern)], check=True)
        frames = sorted(Path(tmp).glob("*.jpg"))
        if not frames:
            raise ValueError("No frames")
        with output.open("xb") as dst:
            try:
                for frame in frames:
                    data = frame.read_bytes()
                    if not 0 < len(data) <= 65535:
                        raise ValueError("Invalid frame length")
                    dst.write(struct.pack("<I", len(data)))
                    dst.write(data)
            except BaseException:
                output.unlink(missing_ok=True)
                raise

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    convert(args.source, args.output)

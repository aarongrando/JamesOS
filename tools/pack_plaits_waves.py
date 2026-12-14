#!/usr/bin/env python3
"""Use the wave packer that ships with the selected Plaits decoder."""

from pathlib import Path
import runpy


if __name__ == "__main__":
    package = Path(__file__).resolve().parents[1] / "firmware" / "plaits"
    runpy.run_path(str(package / "tools" / "pack_plaits_waves.py"), run_name="__main__")

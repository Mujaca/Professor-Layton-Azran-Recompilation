"""Modkit des Core (core/tools/modkit.py) mit den Pfaden dieses Repos.

  python tools/modkit.py --help      # Befehle, siehe docs/TOOLS.md
"""
import sys
from pathlib import Path

import corepath

modkit = corepath.core_module("modkit")
modkit.ROOT = Path(corepath.ROOT)
modkit.IMAGE = modkit.ROOT / "out" / "romfs_image.bin"

if __name__ == "__main__":
    sys.exit(modkit.main())

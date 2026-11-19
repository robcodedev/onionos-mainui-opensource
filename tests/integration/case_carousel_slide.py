# SPDX-License-Identifier: GPL-3.0-only
"""With game counts shown, the first Right after boot read the next
console's count from the SD card after the slide's clock had started: a
slow read used up much or all of its 180 ms, and the slide seemed skipped.
It now starts once the consoles are ready."""
from pathlib import Path
import subprocess
import tempfile
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory(prefix="carousel-slide-", dir=BUILD) as directory:
    subprocess.run([str(BUILD / "fixture-carousel_slide"), str(ONION_THEME), directory],
                   cwd=ROOT, check=True, timeout=30)

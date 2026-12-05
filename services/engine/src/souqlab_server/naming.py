"""File names given to downloads."""
from __future__ import annotations

import re
from pathlib import PurePosixPath

BRAND = "souqsoundlab"
_PREFIX = re.compile(rf"^\s*{BRAND}\s*[-_–]\s*", re.IGNORECASE)


def download_name(stored_name: str, role: str) -> str:
    """Processed files (renders, masters, exports) are named "souqsoundlab - <song file name>".

    Uploads keep their own name: they are the user's file, untouched.
    """
    name = PurePosixPath(stored_name.replace("\\", "/")).name or "audio"
    if role not in ("render", "master", "export"):
        return name[:255]
    name = _PREFIX.sub("", name)  # never "souqsoundlab - souqsoundlab - ..."
    return f"{BRAND} - {name}"[:255]

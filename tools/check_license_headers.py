#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors
"""Check that every JetSked source file carries the SPDX and copyright lines.

Usage: tools/check_license_headers.py [ROOT]   (exit 1 lists offending files)

Both lines must appear within the first 5 lines (a shebang may come first).
"""

import pathlib
import sys

SPDX = "SPDX-License-Identifier: GPL-3.0-only"
COPYRIGHT = "Copyright (C) 2026 The JetSked contributors"

CHECKED_SUFFIXES = {".cpp", ".h", ".hpp", ".in", ".cmake", ".py", ".sh"}
CHECKED_NAMES = {"CMakeLists.txt", ".clang-format", ".clang-tidy"}
SKIPPED_DIRS = {"AirScout", ".git", "build", "out", "jetsked-work", "jetsked-out", "__pycache__"}


def wanted(path: pathlib.Path, root: pathlib.Path) -> bool:
    rel = path.relative_to(root)
    if any(part in SKIPPED_DIRS or part.startswith("build-") for part in rel.parts[:-1]):
        return False
    return path.name in CHECKED_NAMES or path.suffix in CHECKED_SUFFIXES


def main() -> int:
    root = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ".").resolve()
    bad = []
    checked = 0
    for path in sorted(root.rglob("*")):
        if not path.is_file() or not wanted(path, root):
            continue
        checked += 1
        head = "\n".join(path.read_text(encoding="utf-8", errors="replace").splitlines()[:5])
        missing = [s for s in (SPDX, COPYRIGHT) if s not in head]
        if missing:
            bad.append(f"{path.relative_to(root)}: missing {' and '.join(missing)}")
    for line in bad:
        print(line)
    print(f"{checked} files checked, {len(bad)} without the licence header")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())

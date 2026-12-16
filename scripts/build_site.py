#!/usr/bin/env python3
"""Assemble the case-study site into site-dist/ and verify local links.

    python3 scripts/build_site.py

Copies site/index.html plus the referenced patches/, tests/ and docs/
trees into site-dist/, then walks every local href/src in the emitted
HTML and fails if any target is missing or root-absolute.
"""

import os
import re
import shutil
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SITE = os.path.join(ROOT, "site")
OUT = os.path.join(ROOT, "site-dist")
COPY_DIRS = ["patches", "tests", "docs"]

ATTR_RE = re.compile(r'\b(?:href|src)\s*=\s*"(.*?)"')
SKIP_PREFIXES = ("http://", "https://", "mailto:", "data:", "#")


def main():
    shutil.rmtree(OUT, ignore_errors=True)
    os.makedirs(OUT, exist_ok=True)

    shutil.copy2(os.path.join(SITE, "index.html"),
                 os.path.join(OUT, "index.html"))
    for name in COPY_DIRS:
        src = os.path.join(ROOT, name)
        if os.path.isdir(src):
            shutil.copytree(src, os.path.join(OUT, name))
    site_icons = os.path.join(SITE, "icons")
    if os.path.isdir(site_icons):
        shutil.copytree(site_icons, os.path.join(OUT, "icons"))

    # Verify every local link target exists and nothing is root-absolute.
    text = open(os.path.join(OUT, "index.html"), encoding="utf-8").read()
    checked = 0
    failures = []
    for m in ATTR_RE.finditer(text):
        url = m.group(1).strip()
        if not url or url.startswith(SKIP_PREFIXES):
            continue
        if url.startswith("/"):
            failures.append(f"root-absolute path: {url}")
            continue
        target = url.split("#", 1)[0].split("?", 1)[0]
        if not target:
            continue
        checked += 1
        if not os.path.exists(os.path.normpath(os.path.join(OUT, target))):
            failures.append(f"missing target: {url}")

    for f in failures:
        print(f"FAIL  {f}")
    print(f"site-dist assembled: {checked} local links checked, "
          f"{len(failures)} broken")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())

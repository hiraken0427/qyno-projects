"""Refuse a compact release before signed ZIP clients have shipped."""
import json
import os
from pathlib import Path
import re
import sys

prev=json.loads(Path(sys.argv[1]).read_text())
tag=prev["tag_name"]
assets={e["name"] for e in prev["assets"]}
if not re.fullmatch(r"v\d+\.\d+\.\d+",tag) or prev["draft"] or prev["prerelease"]:
    raise SystemExit("Expected a stable release")
if tuple(map(int,tag[1:].split(".")))<(0,36,1) or not {"qyc-linux-x64.zip","qyc-windows-x64.zip"} <= assets:
    raise SystemExit("Publish a stable ZIP-capable bridge first")
target = tuple(map(int, os.environ["BASE_VERSION"].split(".")))
previous = tuple(map(int, tag[1:].split(".")))
if target < (0, 37, 15) or previous >= target:
    raise SystemExit("Expected a newer stable version at or after 0.37.15")
legacy = {"manifest.json", "manifest.sig", "qyc-windows-x64.exe", "qyc-linux-x64"}
if legacy & assets:
    if not legacy <= assets or "<!-- qyno-zip-bridge -->" not in (prev["body"] or ""):
        raise SystemExit("Previous stable release is not a complete ZIP bridge")
elif previous < (0, 37, 15):
    raise SystemExit("Expected a marked ZIP bridge before 0.37.15")

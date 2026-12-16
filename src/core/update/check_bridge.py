"""Refuse a compact release before signed ZIP clients have shipped."""
from datetime import datetime, timezone, timedelta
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
if "manifest.json" in assets:
    published=datetime.fromisoformat(prev["published_at"].replace("Z","+00:00"))
    if "<!-- qyno-zip-bridge -->" not in prev["body"] or datetime.now(timezone.utc)-published<timedelta(days=30):
        raise SystemExit("Keep the bridge for at least 30 days")

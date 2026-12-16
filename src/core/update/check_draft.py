"""Check the newly created draft against the exact local upload list."""
from pathlib import Path
import json
import hashlib
import os
import subprocess

draft=json.loads(Path("draft.json").read_text())
assets={a["name"]:a for a in draft["assets"]}
expected=[Path(s) for s in Path("assets.txt").read_text().splitlines()]
if (draft["name"]!=os.environ["RELEASE_TITLE"] or len(assets)!=len(draft["assets"]) or not draft["draft"] or draft["tag_name"]!=os.environ["TAG"] or
    draft["target_commitish"]!=os.environ["SOURCE_SHA"] or
    draft["prerelease"]!=(os.environ["CHANNEL"]=="dev") or
    set(assets)!={p.name for p in expected} or len(assets)!=len(expected) or
    draft["body"].replace("\r\n","\n").strip()!=Path("notes.md").read_text().strip()):
    raise SystemExit("Unexpected release draft")
for p in expected:
    a=assets[p.name]
    h=hashlib.sha256(p.read_bytes()).hexdigest()
    if a["size"]!=p.stat().st_size or a["state"]!="uploaded":
        raise SystemExit(f"Incomplete upload {p.name}")
    if a.get("digest"):
        if a["digest"]!="sha256:"+h:
            raise SystemExit(f"Digest mismatch {p.name}")
    else:
        raw=subprocess.check_output(["gh","api",f'repos/{os.environ["GITHUB_REPOSITORY"]}/releases/assets/{int(a["id"])}',"-H","Accept: application/octet-stream"])
        if hashlib.sha256(raw).hexdigest()!=h:
            raise SystemExit(f"Upload mismatch {p.name}")

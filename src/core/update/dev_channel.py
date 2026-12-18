"""Mirror the signed metadata of a published QYC dev build for --update --dev."""
from datetime import datetime, timedelta, timezone
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PublicKey

REPO = "hiraken0427/qyno-projects"
CHANNEL = "dev-channel"
TAG = re.compile(r"v([0-9]+)\.([0-9]+)\.([0-9]+)-dev\.([1-9][0-9]*)")
FILES = ("manifest.json", "manifest.sig")
MARKER = "<!-- qyc-dev-channel -->"


def gh(*args, data=None):
    return subprocess.check_output(["gh", *args], input=data)


def api(path, method="GET", **fields):
    args = ["api", f"repos/{REPO}/{path}", "--method", method]
    if fields:
        args += ["--input", "-"]
    output = gh(*args, data=json.dumps(fields).encode() if fields else None)
    return json.loads(output) if output else None


def version(tag):
    return tuple(map(int, TAG.fullmatch(tag).groups()))


def select(releases):
    # Recompute after approval so an older queued event cannot roll back the channel.
    builds = [r for r in releases if not r["draft"] and r["prerelease"]
              and r["published_at"] and TAG.fullmatch(r["tag_name"])]
    if not builds:
        raise SystemExit("No published QYC dev build")
    latest = max(builds, key=lambda r: version(r["tag_name"]))
    seq = version(latest["tag_name"])[3]
    if any(version(r["tag_name"])[3] >= seq for r in builds if r is not latest):
        raise SystemExit("Dev build versions and sequences disagree")
    channels = [r for r in releases if r["tag_name"] == CHANNEL]
    if len(channels) > 1:
        raise SystemExit("Multiple dev-channel releases")
    return latest, channels[0] if channels else None


def assets(release):
    return {asset["name"]: asset for asset in release["assets"]}


def read_asset(asset):
    return gh("api", f"repos/{REPO}/releases/assets/{asset['id']}",
              "-H", "Accept: application/octet-stream")


def metadata(release):
    files = assets(release)
    if not all(name in files and files[name]["state"] == "uploaded" for name in FILES):
        raise SystemExit("Missing signed dev metadata")
    if not 0 < files[FILES[0]]["size"] <= 65536 or files[FILES[1]]["size"] != 64:
        raise SystemExit("Invalid manifest or signature size")
    return {name: read_asset(files[name]) for name in FILES}


def verify(pair, key):
    raw = pair["manifest.json"]
    key.verify(pair["manifest.sig"], raw)
    doc = json.loads(raw)
    tag = doc["tag"]
    if (doc["schema"] != 1 or doc["channel"] != "dev" or not TAG.fullmatch(tag)
            or tag != "v" + doc["version"] or version(tag)[3] != doc["sequence"]
            or not re.fullmatch("[0-9a-f]{40}", doc["commit"])):
        raise SystemExit("Invalid dev manifest")
    return doc


def candidate(release, key):
    pair = metadata(release)
    doc = verify(pair, key)
    tag = release["tag_name"]
    issued = datetime.fromisoformat(doc["issued"].replace("Z", "+00:00"))
    expires = datetime.fromisoformat(doc["expires"].replace("Z", "+00:00"))
    now = datetime.now(timezone.utc)
    if not issued <= now < expires or expires - issued > timedelta(days=90):
        raise SystemExit("Dev manifest is not current")
    if doc["tag"] != tag or doc["commit"] != release["target_commitish"]:
        raise SystemExit("Dev release does not match signed metadata")
    ref = api("git/ref/tags/" + tag)["object"]
    if ref["type"] != "commit" or ref["sha"] != doc["commit"]:
        raise SystemExit("Dev tag does not match signed commit")
    files = assets(release)
    for platform, name in (("windows-x64", "qyc-windows-x64.exe"), ("linux-x64", "qyc-linux-x64")):
        target = doc["targets"][platform]
        asset = files[name]
        if (target["asset"] != name or asset["state"] != "uploaded" or
                target["size"] != asset["size"] or asset["digest"] != "sha256:" + target["sha256"]):
            raise SystemExit(f"Unexpected dev binary: {name}")
    return pair


def upload(pair, suffix=""):
    with tempfile.TemporaryDirectory() as temp:
        paths = []
        for name, data in pair.items():
            path = Path(temp) / (name + suffix)
            path.write_bytes(data)
            paths.append(str(path))
        gh("release", "upload", CHANNEL, "--repo", REPO, "--clobber", *paths)


def replace(release, pair, previous):
    # Stage both files before changing either public URL. Keep the verified old
    # pair in memory until the published bytes have been checked.
    path = f"releases/{release['id']}"
    upload(pair, ".next")
    files = assets(api(path))
    for name in FILES:
        if read_asset(files[name + ".next"]) != pair[name]:
            raise SystemExit("Staged dev metadata mismatch")
    try:
        for name in FILES:
            if name in files:
                api(f"releases/assets/{files[name]['id']}", "DELETE")
            api(f"releases/assets/{files[name + '.next']['id']}", "PATCH", name=name)
        if metadata(api(path)) != pair:
            raise RuntimeError("Published dev metadata mismatch")
    except (Exception, SystemExit):
        if previous:
            upload(previous)
        raise


def sync(releases, key):
    source, channel = select(releases)
    pair = candidate(source, key)
    tag = source["tag_name"]
    notes = (f"{MARKER}\nSigned update metadata for `qyc --update --dev`. "
             f"Download [QYNO {tag[1:]}](https://github.com/{REPO}/releases/tag/{tag}) "
             "for the compiler and VS Code extension.")
    previous = None
    if channel:
        if (not channel["prerelease"] or channel.get("immutable")
                or not (channel["body"] or "").startswith(MARKER)):
            raise SystemExit("Refusing to overwrite an unmanaged or immutable release")
        if not channel["draft"]:
            previous = metadata(channel)
            old = verify(previous, key)
            if previous != pair and (version(old["tag"]) >= version(tag)
                                     or old["sequence"] >= version(tag)[3]):
                raise SystemExit("Refusing to replace an equal or newer dev build")
            if previous == pair and channel["body"] == notes:
                print(f"{CHANNEL} already points to {tag}")
                return
    else:
        channel = api("releases", "POST", tag_name=CHANNEL, name="QYNO dev channel",
                      target_commitish=source["target_commitish"], body=notes,
                      draft=True, prerelease=True, make_latest="false")

    if previous != pair:
        replace(channel, pair, previous)
    result = api(f"releases/{channel['id']}", "PATCH", body=notes, draft=False,
                 prerelease=True, make_latest="false")
    if result["draft"] or not result["prerelease"] or metadata(result) != pair:
        raise SystemExit("Unexpected dev channel state")
    print(f"{CHANNEL} now points to {tag}")


if __name__ == "__main__":
    public = Ed25519PublicKey.from_public_bytes(bytes.fromhex(os.environ["DEV_PUBLIC_KEY"]))
    rows = gh("api", "--paginate", f"repos/{REPO}/releases?per_page=100", "--jq", ".[] | @json")
    sync([json.loads(row) for row in rows.splitlines()], public)

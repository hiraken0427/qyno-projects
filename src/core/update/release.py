"""Create public build settings, or sign already-tested QYC release assets."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import tarfile
import zipfile
from datetime import datetime, timedelta, timezone

ASSETS = {"linux-x64": "qyc-linux-x64", "windows-x64": "qyc-windows-x64.exe"}


def fail(message):
    raise SystemExit(message)


def key(name):
    text = os.environ.get(name, "")
    if not re.fullmatch("[0-9a-f]{64}", text):
        fail("Expected 32 bytes in lower-case hex for " + name)
    return text


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def config():
    base = os.environ["BASE_VERSION"]
    dev = os.environ["CHANNEL"] == "dev"
    sequence = os.environ["SEQUENCE"]
    if os.environ["CHANNEL"] not in ("stable", "dev"):
        fail("Unknown channel")
    if not re.fullmatch(r"(0|[1-9][0-9]*)(\.(0|[1-9][0-9]*)){2}", base) or max(map(int,base.split("."))) > 2147483647:
        fail("Invalid version")
    if not re.fullmatch("[1-9][0-9]{0,18}",sequence) or int(sequence) > (2147483647 if dev else 2**63-1):
        fail("Invalid sequence")
    commit = os.environ["SOURCE_SHA"]
    if not re.fullmatch("[0-9a-f]{40}",commit):
        fail("Expected full commit SHA")
    stable_key, dev_key = key("STABLE_PUBLIC_KEY"), key("DEV_PUBLIC_KEY")
    if stable_key == dev_key:
        fail("The two channels must have independent keys")
    return dict(STABLE_PUBLIC_KEY=stable_key, DEV_PUBLIC_KEY=dev_key,
                QYC_RELEASE_VERSION=base+("-dev."+sequence if dev else ""),
                QYC_SEQUENCE=int(sequence), QYC_CHANNEL_DEV=int(dev), QYC_COMMIT=commit,
                RELEASE_REPO="hiraken0427/qyno-projects")


def sign(folder, cfg):
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
    from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat
    channel = os.environ["CHANNEL"]
    signer = Ed25519PrivateKey.from_private_bytes(bytes.fromhex(key("SIGNING_SEED")))
    if signer.public_key().public_bytes(Encoding.Raw, PublicFormat.Raw).hex() != cfg[channel.upper()+"_PUBLIC_KEY"]:
        fail("Signing key does not match this channel")
    now = datetime.now(timezone.utc).replace(microsecond=0)
    stamp = "%Y-%m-%dT%H:%M:%SZ"
    targets = {}
    for os_name, asset in ASSETS.items():
        path = folder / asset
        if path.is_symlink() or not 1 <= path.stat().st_size <= 134217728:
            fail("Invalid binary")
        targets[os_name] = dict(asset=asset,size=path.stat().st_size,sha256=digest(path))
    version = cfg["QYC_RELEASE_VERSION"]
    for record in ("linux-test.txt", "windows-test.txt"):
        if not (folder / record).read_text(encoding="utf-8-sig").startswith(f"QYNO version {version} (PROTOTYPE)"):
            fail("Unexpected release version in " + record)
    meta = dict(schema=1, channel=channel, version=version, sequence=cfg["QYC_SEQUENCE"],
                tag="v"+version, commit=cfg["QYC_COMMIT"], issued=now.strftime(stamp),
                expires=(now+timedelta(days=89)).strftime(stamp), targets=targets)
    raw = json.dumps(meta, separators=(",", ":"), sort_keys=True).encode("ascii")
    (folder / "manifest.json").write_bytes(raw)
    (folder / "manifest.sig").write_bytes(signer.sign(raw))
    for os_name, asset in ASSETS.items():
        windows = os_name.startswith("windows")
        members = {asset:"qyc.exe" if windows else "qyc"}
        for name in ["manifest.json","manifest.sig","LICENSE","libsodium-LICENSE"]:
            members[name] = name
        if windows:
            with zipfile.ZipFile(folder/"qyc-windows-x64.zip","w",zipfile.ZIP_DEFLATED) as archive:
                for src, dest in members.items():
                    archive.write(folder/src,dest)
        else:
            with tarfile.open(folder/"qyc-linux-x64.tar.gz","w:gz") as archive:
                for src, dest in members.items():
                    info = archive.gettarinfo(str(folder/src),arcname=dest)
                    info.mode = 0o755 if dest=="qyc" else 0o644
                    info.uid=info.gid=0
                    info.uname=info.gname=""
                    with (folder/src).open("rb") as f:
                        archive.addfile(info,f)
    checks = "".join(f"{digest(p)}  {p.name}\n" for p in sorted(folder.iterdir())
                     if p.name != "SHA256SUMS" and p.is_file())
    (folder/"SHA256SUMS").write_text(checks,encoding="ascii")
    print(meta["tag"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("action", choices=["config","sign","keys"])
    parser.add_argument("dest",type=Path)
    args = parser.parse_args()
    if args.action == "keys":
        from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
        from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat
        args.dest.mkdir(mode=0o700, exist_ok=False)
        for ch in ("stable","dev"):
            seed = os.urandom(32)
            public = Ed25519PrivateKey.from_private_bytes(seed).public_key()
            (args.dest/(ch+".seed")).write_text(seed.hex(),encoding="ascii")
            (args.dest/(ch+".seed")).chmod(0o600)
            print(ch.upper()+"_PUBLIC_KEY="+public.public_bytes(Encoding.Raw,PublicFormat.Raw).hex())
    elif args.action == "config":
        args.dest.write_text("".join(f"#define {k} {json.dumps(v)}\n" for k,v in config().items()),encoding="ascii")
    else:
        sign(args.dest,config())

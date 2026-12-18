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


def signer_for(cfg):
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
    from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat
    channel = os.environ["CHANNEL"]
    signer = Ed25519PrivateKey.from_private_bytes(bytes.fromhex(key("SIGNING_SEED")))
    if signer.public_key().public_bytes(Encoding.Raw, PublicFormat.Raw).hex() != cfg[channel.upper()+"_PUBLIC_KEY"]:
        fail("Signing key does not match this channel")
    return signer


def package_mode(cfg):
    # Development updates use the separate dev-channel manifest endpoint.
    base = cfg["QYC_RELEASE_VERSION"].split("-")[0]
    if cfg["QYC_CHANNEL_DEV"] or tuple(map(int, base.split("."))) < (0, 37, 15):
        return "bridge"
    return "compact"


def portable(cfg):
    return tuple(map(int, cfg["QYC_RELEASE_VERSION"].split("-")[0].split("."))) >= (0,36,0)


def portable_files(windows, asset):
    return {"manifest.json":"manifest.json", "manifest.sig":"manifest.sig",
            ("qyc.exe" if windows else "qyc"):asset, "LICENSE":"LICENSE",
            "libsodium-LICENSE":"libsodium-LICENSE"}


def sign(folder, cfg):
    signer = signer_for(cfg)
    channel = os.environ["CHANNEL"]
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
        if portable(cfg):
            with zipfile.ZipFile(folder/(f"qyc-{os_name}.zip"),"w",allowZip64=False) as z:
                for dest,src in portable_files(windows,asset).items():
                    header=zipfile.ZipInfo(dest)
                    header.create_system=3
                    header.external_attr=(0o100755 if src==asset else 0o100644)<<16
                    z.writestr(header,(folder/src).read_bytes())
        elif windows:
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
    print(sign_checks(folder,cfg,signer,not needs_setup(cfg)))


def needs_setup(cfg):
    return not cfg["QYC_CHANNEL_DEV"] and tuple(map(int, cfg["QYC_RELEASE_VERSION"].split("."))) >= (0, 34, 11)


def validate_assets(folder, cfg, final):
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PublicKey
    version = cfg["QYC_RELEASE_VERSION"]
    base = version.split("-")[0]
    permitted = set(ASSETS.values()) | {
        "linux-test.txt", "windows-test.txt", "LICENSE", "libsodium-LICENSE",
        "manifest.json", "manifest.sig", ("qyc-linux-x64.zip" if portable(cfg) else "qyc-linux-x64.tar.gz"), "qyc-windows-x64.zip",
        "QYNO-" + base + ".vsix"}
    if final and needs_setup(cfg):
        permitted.add("QYNO-" + base + "-x64-setup.exe")
        if portable(cfg):
            permitted.add("QYNO-"+base+"-linux-x64-setup.run")
    files = set()
    for path in folder.iterdir():
        maximum = 256 if path.name.endswith(("-setup.run","-setup.exe")) else 129 if path.suffix==".zip" else 128
        if path.is_symlink() or not path.is_file() or not 0 < path.stat().st_size <= maximum*1048576:
            fail("Invalid release file")
        if path.name not in ("SHA256SUMS", "SHA256SUMS.sig", "public.sig"):
            files.add(path.name)
    if files != permitted:
        fail("Unexpected or missing asset: " + repr(files ^ permitted))
    channel = "dev" if cfg["QYC_CHANNEL_DEV"] else "stable"
    public = Ed25519PublicKey.from_public_bytes(bytes.fromhex(cfg[channel.upper()+"_PUBLIC_KEY"]))
    raw = (folder/"manifest.json").read_bytes()
    public.verify((folder/"manifest.sig").read_bytes(), raw)
    meta = json.loads(raw)
    tag = "v" + version
    if (meta["schema"], meta["channel"], meta["version"], meta["sequence"], meta["tag"], meta["commit"]) != (
            1, channel, version, cfg["QYC_SEQUENCE"], tag, cfg["QYC_COMMIT"]):
        fail("Unexpected release metadata")
    if set(meta["targets"]) != set(ASSETS):
        fail("Unexpected release targets")
    for target, name in ASSETS.items():
        path = folder/name
        if meta["targets"][target] != dict(asset=name, size=path.stat().st_size, sha256=digest(path)):
            fail("Compiler does not match the signed manifest")
        contents = {k:k for k in ("manifest.json","manifest.sig","LICENSE","libsodium-LICENSE")}
        if portable(cfg):
            contents=portable_files(target=="windows-x64",name)
            with zipfile.ZipFile(folder/f"qyc-{target}.zip") as archive:
                if archive.namelist()!=list(contents) or archive.comment:
                    fail("Unexpected portable package")
                offset=0
                for entry in archive.infolist():
                    source=contents[entry.filename]
                    mode=0o100755 if source==name else 0o100644
                    if (entry.create_system!=3 or entry.date_time!=(1980,1,1,0,0,0) or entry.compress_type or entry.flag_bits or entry.extra or entry.comment or
                        entry.header_offset!=offset or entry.external_attr>>16!=mode or
                        entry.file_size!=(folder/source).stat().st_size or
                        archive.read(entry)!=(folder/source).read_bytes()):
                        fail("Invalid portable member")
                    offset+=30+len(entry.filename)+entry.file_size
        elif target == "windows-x64":
            contents["qyc.exe"] = name
            with zipfile.ZipFile(folder/"qyc-windows-x64.zip") as archive:
                if sorted(archive.namelist()) != sorted(contents):
                    fail("Unexpected ZIP members")
                for member, source in contents.items():
                    info = archive.getinfo(member)
                    if (info.external_attr >> 16) & 0o170000 not in (0, 0o100000) or info.file_size != (folder/source).stat().st_size or archive.read(member) != (folder/source).read_bytes():
                        fail("Invalid ZIP member")
        else:
            contents["qyc"] = name
            with tarfile.open(folder/"qyc-linux-x64.tar.gz","r:gz") as archive:
                if sorted(archive.getnames()) != sorted(contents):
                    fail("Unexpected tar members")
                for member, source in contents.items():
                    info = archive.getmember(member)
                    if not info.isfile() or info.size != (folder/source).stat().st_size or archive.extractfile(info).read() != (folder/source).read_bytes():
                        fail("Invalid tar member")
    with zipfile.ZipFile(folder/f"QYNO-{base}.vsix") as vsix:
        package = json.loads(vsix.read("extension/package.json"))
        if (package["version"],package["publisher"],package["name"]) != (base,"hiraken0427","qyno-vscode"):
            fail("Unexpected extension metadata")
    return public, tag, "".join(f"{digest(folder/name)}  {name}\n" for name in sorted(files)).encode("ascii")


def proof(tag, data):
    return b"QYNO-SHA256SUMS-v1\n" + tag.encode("ascii") + b"\n" + data


def verify(folder, cfg, final=True):
    public, tag, checks = validate_assets(folder, cfg, final)
    data = (folder/"SHA256SUMS").read_bytes()
    public.verify((folder/"SHA256SUMS.sig").read_bytes(), proof(tag, data))
    if data != checks or os.getenv("TAG",tag) != tag:
        fail("Unexpected checksums or tag")
    return tag


def sign_checks(folder, cfg, signer, final):
    _, tag, checks = validate_assets(folder, cfg, final)
    (folder/"SHA256SUMS").write_bytes(checks)
    (folder/"SHA256SUMS.sig").write_bytes(signer.sign(proof(tag, checks)))
    return verify(folder,cfg,final)


def add_setup(folder, cfg, setup):
    if not needs_setup(cfg) or setup.name != "QYNO-"+cfg["QYC_RELEASE_VERSION"]+"-x64-setup.exe":
        fail("Unexpected installer")
    # The installer job has no signing key. Authenticate all inputs again.
    verify(folder,cfg,False)
    if setup.is_symlink() or not setup.is_file() or digest(setup) != os.environ["SETUP_HASH"]:
        fail("Untested installer")
    with (folder/setup.name).open("xb") as f:
        f.write(setup.read_bytes())
    if portable(cfg):
        linux=setup.parent/("QYNO-"+cfg["QYC_RELEASE_VERSION"]+"-linux-x64-setup.run")
        if linux.is_symlink() or not linux.is_file() or digest(linux)!=os.environ["LINUX_SETUP_HASH"]:
            fail("Untested Linux installer")
        with (folder/linux.name).open("xb") as f:
            f.write(linux.read_bytes())
    signer=signer_for(cfg)
    tag=sign_checks(folder,cfg,signer,True)
    if portable(cfg):
        (folder/"public.sig").write_bytes(signer.sign(proof(tag,public_checks(folder,cfg))))
    print(tag)


def public_files(cfg):
    v=cfg["QYC_RELEASE_VERSION"].split("-")[0]
    return sorted(["qyc-linux-x64.zip","qyc-windows-x64.zip",f"QYNO-{v}.vsix",
                   f"QYNO-{v}-x64-setup.exe",f"QYNO-{v}-linux-x64-setup.run"])


def public_checks(folder,cfg):
    return "".join(f"{digest(folder/name)}  {name}\n" for name in public_files(cfg)).encode()


def publish_list(folder,cfg):
    import base64
    tag=verify(folder,cfg)
    if not portable(cfg):
        names=sorted(p.name for p in folder.iterdir() if p.name!="public.sig")
    else:
        names=["qyc-linux-x64.zip","qyc-windows-x64.zip","QYNO-"+cfg["QYC_RELEASE_VERSION"].split("-")[0]+".vsix"]
        if not cfg["QYC_CHANNEL_DEV"]:
            from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PublicKey
            names=public_files(cfg)
            sums=public_checks(folder,cfg)
            sig=(folder/"public.sig").read_bytes()
            Ed25519PublicKey.from_public_bytes(bytes.fromhex(cfg["STABLE_PUBLIC_KEY"])).verify(sig,proof(tag,sums))
            with Path("notes.md").open("a") as notes:
                notes.write("\n<details><summary>Verify downloads</summary>\n\n```text\n"+sums.decode()+"```\n\nEd25519 signature (Base64)\n\n```text\n"+base64.b64encode(sig).decode()+"\n```\n</details>\n")
        if package_mode(cfg) == "bridge":
            names+=["manifest.json","manifest.sig",*ASSETS.values()]
    for name in names:
        print(folder/name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("action", choices=["package-mode","publish-list","config","sign","keys","checksums","verify","verify-inputs","installer"])
    parser.add_argument("dest",type=Path)
    parser.add_argument("--setup",type=Path)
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
    elif args.action == "package-mode":
        print(package_mode(config()))
    elif args.action == "publish-list":
        publish_list(args.dest,config())
    elif args.action == "config":
        args.dest.write_text("".join(f"#define {k} {json.dumps(v)}\n" for k,v in config().items()),encoding="ascii")
    elif args.action == "installer":
        print("true" if needs_setup(config()) else "false")
    elif args.action == "checksums":
        if not args.setup:
            fail("Expected --setup")
        add_setup(args.dest,config(),args.setup)
    elif args.action.startswith("verify"):
        print(verify(args.dest,config(),args.action=="verify"))
    else:
        sign(args.dest,config())

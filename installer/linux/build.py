"""Package and smoke-test a per-user offline Linux installer without signing keys."""
from pathlib import Path
import hashlib
import json
import os
import subprocess
import tempfile
import zipfile

here = Path(__file__).resolve().parent
assets = Path("signed")
version = os.environ["BASE_VERSION"]
output = Path("setup") / f"QYNO-{version}-linux-x64-setup.run"
output.parent.mkdir(exist_ok=True)
subprocess.run(["gcc", "-O2", "-Wall", "-Wextra", str(here/"launcher.c"), "-o", output], check=True)
names = {"qyc": "qyc-linux-x64", "extension.vsix": f"QYNO-{version}.vsix"}
for name in ("manifest.json", "manifest.sig", "LICENSE", "libsodium-LICENSE"):
    names[name] = name
with zipfile.ZipFile(output, "a", allowZip64=False) as z:
    hashes = {}
    for name, src in names.items():
        data = (assets/src).read_bytes()
        z.writestr(name, data)
        hashes[name] = hashlib.sha256(data).hexdigest()
    z.writestr("__main__.py", (here/"setup.py").read_bytes())
    z.writestr("bundle.json", json.dumps(dict(version=version, commit=os.environ["SOURCE_SHA"],
               hashes=hashes, public=os.environ["STABLE_PUBLIC_KEY"])))
output.chmod(0o755)
with tempfile.TemporaryDirectory() as tmp:
    home = Path(tmp)/"QYNO test 日本語"
    home.mkdir()
    env = dict(HOME=str(home), PATH="/usr/bin:/bin", LANG="C.UTF-8")
    root = home/".local/share/qyc"
    link = home/".local/bin/qyc"
    for mode in ([], ["--no-path"]):
        for _ in range(2):
            subprocess.run([output, "--yes", *mode], env=env, check=True)
        if link.is_symlink() != (not mode):
            raise ValueError("Unexpected PATH registration")
        if (root/"qyc").read_bytes() != (assets/"qyc-linux-x64").read_bytes():
            raise ValueError("Installed compiler mismatch")
        subprocess.run([root/"qyc-setup","uninstall","--yes"], env=env, check=True)
        if link.is_symlink() or root.exists():
            raise ValueError("Uninstall failed")
print("hash="+hashlib.sha256(output.read_bytes()).hexdigest())

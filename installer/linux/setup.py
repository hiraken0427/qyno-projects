"""Per-user QYNO setup and maintenance. The executable is also a ZIP application."""
import argparse
import datetime as dt
import fcntl
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import stat
import subprocess
import sys
import tempfile
import zipfile

setup = Path(sys.argv[0])
home = Path.home()
jp = any(s.lower() in ("--jp","--japanese") for s in sys.argv)
def msg(en, ja):
    return ja if jp else en

def stop(code, reason):
    print(reason, file=sys.stderr)
    raise SystemExit(code)

def base(key, default):
    path = Path(os.getenv(key, ""))
    return path if path.is_absolute() else home/default

data = base("XDG_DATA_HOME",".local/share")
conf = base("XDG_CONFIG_HOME",".config")
root = data/"qyc"
link = home/".local/bin/qyc"
record = root/"install.json"
state = root/".qyc-update"
units = conf/"systemd/user"
holder = []
def secure(path, directory=False):
    st = path.lstat()
    if (st.st_uid != os.getuid() or st.st_mode & 0o022 or
            not (stat.S_ISDIR(st.st_mode) if directory else stat.S_ISREG(st.st_mode) and st.st_nlink==1)):
        stop(4, msg("Unsafe file or directory","所有者または権限を確認してください")+" "+str(path))

def directory(path):
    if not path.is_absolute() or '..' in path.parts or any(ord(c)<32 for c in str(path)):
        stop(4, "Invalid installation path")
    for p in [*reversed(path.parents),path]:
        if p.is_symlink():
            stop(4, f"Unexpected symbolic link {p}")
        if not p.exists():
            p.mkdir(mode=0o700)
        st=p.stat()
        if not p.is_dir() or (st.st_uid not in (0,Path("/").stat().st_uid,os.getuid())) or (
                st.st_mode & 0o022 and not (st.st_uid in (0,Path("/").stat().st_uid) and st.st_mode & stat.S_ISVTX)):
            stop(4, f"Unsafe directory {p}")
    secure(path,True)

def lock(path):
    fd=os.open(path,os.O_RDONLY|os.O_NOFOLLOW) if path.is_dir() else os.open(
        path,os.O_CREAT|os.O_RDWR|os.O_NOFOLLOW,0o600)
    holder.append(fd)
    fcntl.flock(fd,fcntl.LOCK_EX|fcntl.LOCK_NB)

def put(path, blob, mode=0o600):
    directory(path.parent)
    if os.path.lexists(path):
        secure(path)
    fd,tmp=tempfile.mkstemp(dir=path.parent)
    try:
        with os.fdopen(fd,"wb") as f:
            f.write(blob)
            os.fchmod(f.fileno(),mode)
            f.flush()
            os.fsync(f.fileno())
        os.replace(tmp,path)
    finally:
        Path(tmp).unlink(missing_ok=True)

def digest(blob):
    return hashlib.sha256(blob).hexdigest()

def save():
    put(record,json.dumps(info,ensure_ascii=False).encode())

def owned(path, blob):
    if os.path.lexists(path):
        secure(path)
        if digest(path.read_bytes())!=info["files"].get(str(path)):
            stop(4, f"Existing file {path}")
    put(path,blob)
    info["files"][str(path)]=digest(blob)
    save()

def systemctl(*args):
    subprocess.run(["/usr/bin/systemctl","--user",*args],check=True,timeout=30)

def timer(enable):
    if enable:
        path=str(root/"qyc-setup").replace("\\","\\\\").replace('"','\\"').replace("%","%%").replace("$","$$")
        owned(units/"qyc-update.service",(
            '[Unit]\nDescription=Update QYNO stable compiler\n[Service]\nType=oneshot\n'
            'NoNewPrivileges=true\nUMask=0077\nTimeoutStartSec=8min\n'
            f'ExecStart="{path}" scheduled-update\n').encode())
        owned(units/"qyc-update.timer",b'[Unit]\nDescription=Check QYNO daily\n[Timer]\nOnCalendar=daily\nPersistent=true\nRandomizedDelaySec=30m\n[Install]\nWantedBy=timers.target\n')
        systemctl("daemon-reload")
        systemctl("enable","--now","qyc-update.timer")
        (state/"auto-hold").unlink(missing_ok=True)
    elif info["auto"]:
        systemctl("disable","--now","qyc-update.timer")
    info["auto"]=enable
    save()

def register():
    directory(link.parent)
    if not os.path.lexists(link):
        link.symlink_to(root/"qyc")
        info["link"]=True
        save()
    if not link.is_symlink() or link.readlink()!=root/"qyc":
        stop(4,f"A different qyc already exists at {link}")
    if str(link.parent) in os.get_exec_path():
        return
    shell=Path(os.getenv("SHELL","sh")).name
    if shell=="fish":
        owned(conf/"fish/conf.d/qyc.fish",b'fish_add_path --path "$HOME/.local/bin"\n')
        return
    if shell=="zsh":
        profiles=[Path(os.getenv("ZDOTDIR",str(home)))/n for n in (".zprofile",".zshrc")]
    elif shell in ("bash","sh","dash"):
        profiles=[next((home/n for n in (".bash_profile",".bash_login") if (home/n).is_file()),home/".profile")]
        if shell=="bash":
            profiles.append(home/".bashrc")
    else:
        print('Add ~/.local/bin to PATH for this shell.')
        return
    for p in profiles:
        if os.path.lexists(p):
            secure(p)
        old=p.read_bytes() if p.exists() else b""
        if b"# QYNO PATH begin" in old:
            continue
        block=b'\n# QYNO PATH begin\ncase ":$PATH:" in *":$HOME/.local/bin:"*) ;; *) export PATH="$HOME/.local/bin:$PATH" ;; esac\n# QYNO PATH end\n'
        if b"\r\n" in old:
            block=block.replace(b"\n",b"\r\n")
        info["profiles"][str(p)]=[block.decode(),p.exists()]
        save()
        put(p,old+block,p.stat().st_mode & 0o777 if p.exists() else 0o600)

def associate():
    if not all(shutil.which(t) for t in ("xdg-mime","update-mime-database","update-desktop-database")):
        stop(6,"xdg-mime is required")
    name="text/x-qyno"
    xml=data/"mime/packages/qyno.xml"
    owned(xml,b'<mime-info xmlns="http://www.freedesktop.org/standards/shared-mime-info"><mime-type type="text/x-qyno"><glob pattern="*.qy"/></mime-type></mime-info>')
    subprocess.run(["update-mime-database",data/"mime"],check=True)
    if not subprocess.check_output(["xdg-mime","query","default",name]).strip():
        desktop=next((d for d in ["code.desktop","code-oss.desktop"] if any(
           (p/"applications"/d).exists() for p in (data,Path("/usr/share"),Path("/usr/local/share")))),None)
        if desktop:
            # Add a fallback application without replacing user defaults.
            path=data/"applications/qyno-code.desktop"
            owned(path,b'[Desktop Entry]\nType=Application\nName=QYNO (Visual Studio Code)\nNoDisplay=true\nExec=code %f\nMimeType=text/x-qyno;\n')
            subprocess.run(["update-desktop-database",data/"applications"],check=True)

def recognize_update():
    # Only remove an updated compiler if its signed record still matches it.
    meta=state/"installed"
    binary=root/"qyc"
    if not meta.exists() or not binary.exists():
        return
    secure(meta)
    secure(binary)
    proof=meta.read_bytes()
    if not 64<len(proof)<=65600:
        return
    with zipfile.ZipFile(setup) as z:
        public=json.loads(z.read("bundle.json"))["public"]
    if not authentic(public,proof[:64],proof[64:]):
        return
    m=json.loads(proof[64:])
    expected=m["targets"]["linux-x64"]
    if m["channel"]=="stable" and expected["size"]==binary.stat().st_size:
        info["files"][str(binary)]=expected["sha256"]


def remove():
    recognize_update()
    if info["auto"]:
        timer(False)
    for filename,(block,existed) in info["profiles"].items():
        p=Path(filename)
        if not p.exists():
            continue
        secure(p)
        old=p.read_bytes()
        if old.count(block.encode())==1:
            new=old.replace(block.encode(),b"",1)
            if new or existed:
                put(p,new,p.stat().st_mode & 0o777)
            else:
                p.unlink()
    if info["link"] and link.is_symlink() and link.readlink()==root/"qyc":
        link.unlink()
    for filename,checksum in info["files"].items():
        p=Path(filename)
        if p.is_file() and not p.is_symlink() and digest(p.read_bytes())==checksum:
            p.unlink()
    for folder,cmd in [(data/"mime","update-mime-database"),(data/"applications","update-desktop-database")]:
        if any(Path(p).parent in (folder,folder/"packages") for p in info["files"]) and shutil.which(cmd):
            subprocess.run([cmd,folder])
    if state.is_dir():
        for name in ("lock","installed","previous","previous.bin","result","auto-hold","stable","dev","highest-stable","highest-dev"):
            p=state/name
            if p.is_file() and not p.is_symlink():
                p.unlink()
        if not any(state.iterdir()):
            state.rmdir()
    record.unlink()
    if not any(root.iterdir()):
        root.rmdir()
    else:
        print("Kept unrecognized or modified files in",root)

def authentic(public,signature,raw):
    with tempfile.TemporaryDirectory() as tmp:
        tmp=Path(tmp)
        (tmp/"public").write_bytes(bytes.fromhex("302a300506032b6570032100"+public))
        (tmp/"signature").write_bytes(signature)
        (tmp/"data").write_bytes(raw)
        return subprocess.run(["/usr/bin/openssl","pkeyutl","-verify","-pubin","-keyform","DER",
                "-inkey",tmp/"public","-rawin","-in",tmp/"data","-sigfile",tmp/"signature"],
                stdout=subprocess.DEVNULL).returncode==0

def verify(z):
    spec=json.loads(z.read("bundle.json"))
    for name,h in spec["hashes"].items():
        if digest(z.read(name))!=h:
            stop(3,"Invalid setup package")
    if not authentic(spec["public"],z.read("manifest.sig"),z.read("manifest.json")):
        stop(3,"Invalid release signature")
    m=json.loads(z.read("manifest.json"))
    t=m["targets"]["linux-x64"]
    now=dt.datetime.now(dt.timezone.utc)
    parse=lambda k:dt.datetime.strptime(m[k],"%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=dt.timezone.utc)
    if (m["channel"]!="stable" or m["schema"]!=1 or m["version"]!=spec["version"]
        or m["commit"]!=spec["commit"] or t["sha256"]!=spec["hashes"]["qyc"]
        or t["size"]!=len(z.read("qyc")) or not z.read("qyc").startswith(b"\x7fELF\x02\x01")
        or parse("issued")>now+dt.timedelta(minutes=5) or parse("expires")<=now):
        stop(3,"Invalid or expired release")
    return spec

def main():
    global info
    os.umask(0o077)
    ap=argparse.ArgumentParser(description=msg("QYNO Linux setup","QYNO Linux セットアップ"))
    ap.add_argument("action",choices=("install","status","auto-update","scheduled-update","uninstall"),nargs="?",default="install")
    ap.add_argument("mode",choices=("on","off"),nargs="?")
    ap.add_argument("--yes",action="store_true")
    for key in ("path","vscode","associate","auto-update"):
        g=ap.add_mutually_exclusive_group()
        g.add_argument("--"+key,action="store_true",default=None)
        g.add_argument("--no-"+key,dest=key.replace("-","_"),action="store_false",default=None)
    args=ap.parse_args([s for s in sys.argv[1:] if s.lower() not in ("--jp","--japanese")])
    if os.getuid()==0 or os.getuid()!=os.geteuid() or platform.machine()!="x86_64":
        stop(2,msg("Use a non-root Linux x64 account.","Linux x64の一般ユーザーで実行してください。"))
    directory(data)
    lock(data)
    info={"files":{},"profiles":{},"link":False,"auto":False}
    if os.path.lexists(root):
        directory(root)
        if not record.is_file():
            stop(4,f"Unmanaged directory {root}")
        secure(record)
        info=json.loads(record.read_text())
        if state.exists():
            directory(state)
        if args.action=="status":
            print(root,"automatic updates",info["auto"],"paused",(state/"auto-hold").exists())
            return
        if args.action=="scheduled-update":
            if info["auto"] and not (state/"auto-hold").exists():
                secure(root/"qyc")
                r=subprocess.run([root/"qyc","--scheduled-update"],stdout=subprocess.PIPE)
                if r.returncode:
                    raise SystemExit(r.returncode)
            return
        directory(state)
        lock(state/"lock")
        if (state/"pending").exists():
            stop(4,"Recover the pending update first")
        if args.action=="auto-update" and args.mode:
            timer(args.mode=="on")
            return
        if args.action=="uninstall":
            if args.yes or (sys.stdin.isatty() and input("Uninstall QYNO? [y/N] ").lower()=="y"):
                remove()
            return
    if args.action!="install" or args.mode:
        stop(1,"Invalid action or missing installation")
    if not args.yes and not sys.stdin.isatty():
        stop(1,"Use --yes for non-interactive setup")
    print(msg("Install QYNO in","インストール先"),root)
    code=shutil.which("code")
    def choose(value,en,ja,default):
        if value is not None:
            return value
        if args.yes:
            return default
        answer=input(msg(en,ja)+(" [Y/n] " if default else " [y/N] ")).strip().lower()
        return answer=="y" or (not answer and default)
    path=choose(args.path,"Register qyc in PATH?","PATHに登録しますか？",True)
    auto=choose(args.auto_update,"Apply stable updates daily?","安定版を毎日自動適用しますか？",info["auto"])
    vscode=choose(args.vscode,"Install the VS Code extension?","VS Code拡張を導入しますか？",bool(code) and not args.yes)
    assoc=choose(args.associate,"Register .qy files?","拡張子.qyを登録しますか？",bool(code and shutil.which("xdg-mime")) and not args.yes)
    if not choose(None,"Continue?","続行しますか？",True):
        return
    if path and os.path.lexists(link) and (not link.is_symlink() or link.readlink()!=root/"qyc"):
        stop(4,f"A different qyc already exists at {link}")
    with zipfile.ZipFile(setup) as z:
        spec=verify(z)
        if not root.exists():
            with tempfile.TemporaryDirectory(dir=data) as tmp:
                stage=Path(tmp)/"qyc"
                stage.mkdir()
                for name in ("qyc","manifest.json","manifest.sig","LICENSE","libsodium-LICENSE","qyc-setup"):
                    blob=setup.read_bytes() if name=="qyc-setup" else z.read(name)
                    put(stage/name,blob,0o755 if name in ("qyc","qyc-setup") else 0o644)
                    info["files"][str(root/name)]=digest(blob)
                if not subprocess.check_output([stage/"qyc","--version"],timeout=10).startswith(
                        ("QYNO version "+spec["version"]+" (PROTOTYPE)").encode()):
                    stop(3,"Compiler probe failed")
                put(stage/"install.json",json.dumps(info).encode())
                stage.rename(root)
        else:
            binary=root/"qyc"
            secure(binary)
            if digest(binary.read_bytes())!=spec["hashes"]["qyc"]:
                meta=z.read("manifest.json")
                payload=len(meta).to_bytes(4,"little")+z.read("manifest.sig")+meta+z.read("qyc")
                # The child takes the same update lock itself. The setup lock
                # on the data directory stays held throughout the upgrade.
                fcntl.flock(holder[-1],fcntl.LOCK_UN)
                try:
                    result=subprocess.run([binary,"--install-bundle"],input=payload,timeout=120)
                finally:
                    lock(state/"lock")
                if result.returncode or digest(binary.read_bytes())!=spec["hashes"]["qyc"]:
                    stop(4,msg("Cannot apply this update. Check qyc --update.",
                               "この版を適用できません。qyc --update を確認してください。"))
                info["files"][str(binary)]=spec["hashes"]["qyc"]
                save()
        if path:
            register()
        if auto!=info["auto"]:
            timer(auto)
        if vscode:
            if not code:
                stop(6,"VS Code not found")
            versions=subprocess.check_output([code,"--list-extensions","--show-versions"],text=True)
            installed=[line.split("@",1)[1] for line in versions.splitlines()
                       if line.lower().startswith("hiraken0427.qyno-vscode@")]
            if any(tuple(map(int,v.split(".")))>=tuple(map(int,spec["version"].split("."))) for v in installed):
                vscode=False
        if vscode:
            with tempfile.TemporaryDirectory() as tmp:
                vsix=Path(tmp)/"qyno.vsix"
                vsix.write_bytes(z.read("extension.vsix"))
                subprocess.run([code,"--install-extension",vsix],check=True)
        if assoc:
            associate()
    print(msg("QYNO installed. Open a new terminal.","導入が完了しました。端末を開き直してください。"))

try:
    main()
except (OSError, ValueError, KeyError, subprocess.SubprocessError, zipfile.BadZipFile) as exc:
    stop(5,str(exc))

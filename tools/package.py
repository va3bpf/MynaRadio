#!/usr/bin/env python3
"""The package for users: python tools/package.py VERSION makes build/release/Myna-VERSION.zip, with the firmware that tools/radio.py
build made last, the programming software, languages, how to install, and the licences. It stops at a path or a name that is not
for others."""
import hashlib, io, os, re, subprocess, sys, zipfile
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); sys.path.insert(0, os.path.join(ROOT, "tools"))
version = sys.argv[1]; top = f"Myna-{version}/"; at = lambda *p: os.path.join(ROOT, *p)
if subprocess.run(["git", "status", "--porcelain", "src", "cps", "languages"], cwd=ROOT, capture_output=True, text=True, check=True).stdout.strip(): sys.exit("src, cps or languages: not all is committed")
btf = open(at("build", "bt9000.btf"), "rb").read(); head = subprocess.run(["git", "rev-parse", "--short", "HEAD"], cwd=ROOT, capture_output=True, text=True, check=True).stdout.strip()
if head.encode() not in btf: sys.exit(f"the firmware is not of {head}: python tools/radio.py build")
files = {f"firmware/Myna-{version}.btf": btf, "INSTALL.txt": open(at("docs", "install.en.md"), "rb").read(), "安装说明.txt": open(at("docs", "install.md"), "rb").read()}
for f in subprocess.run(["git", "ls-files", "cps", "languages", "licenses", "LICENSE", "NOTICE"], cwd=ROOT, capture_output=True, text=True, check=True).stdout.split("\n"):
    if f: files[f] = open(at(*f.split("/")), "rb").read()
for name, data in files.items():
    if m := re.search(rb"[A-Z]:[/\\](?:exam|Users)[ -~]*|@gmail[ -~]*", data): sys.exit(f"{name}: {m.group().decode()}")
os.makedirs(at("build", "release"), exist_ok=True); path = at("build", "release", f"Myna-{version}.zip")
with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for name, data in sorted(files.items()): z.writestr(top + name, data)
data = open(path, "rb").read(); print(f"{path}\n{len(files)} files, {len(data)} bytes, firmware of {head}\nsha256 {hashlib.sha256(data).hexdigest()}")

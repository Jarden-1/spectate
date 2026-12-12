"""Validate a signed arm64 preview locally. Supply --host to publish the exact APK."""
import argparse
import base64
import hashlib
import http.client
import os
from pathlib import Path
import re
import subprocess
import zipfile

SITE = "bazaar.zhanghaoyang.cn"
CERT = "de6175cdee07bbf28fe067acb87a7683b6818fb25db5146958987c12c827f3a6"
REMOTE = r"""
import fcntl, hashlib, os, sys, tempfile
from pathlib import Path
root = Path("/var/www/bazzar-spectate/android-preview")
root.mkdir(exist_ok=True, mode=0o755)
mode, code, name, size, digest = sys.argv[1:]
line = f"{code} {name} {size} {digest}\n"
latest = root / "latest.txt"
target = root / (digest + ".apk")
with (root / ".publish.lock").open("a") as lock:
    fcntl.flock(lock, fcntl.LOCK_EX)
    if latest.exists():
        old = latest.read_text()
        if old != line and int(old.split()[0]) >= int(code):
            sys.exit("Refusing downgrade or changed release at same code")
    if mode == "stage" and not target.exists():
        with tempfile.NamedTemporaryFile(dir=root, delete=False) as temp:
            path = Path(temp.name)
            try:
                for chunk in iter(lambda: sys.stdin.buffer.read(262144), b""):
                    temp.write(chunk)
                temp.flush()
                if path.stat().st_size != int(size) or hashlib.sha256(path.read_bytes()).hexdigest() != digest:
                    sys.exit("Upload incomplete")
                path.chmod(0o644)
                path.replace(target)
            finally:
                path.unlink(missing_ok=True)
    if hashlib.sha256(target.read_bytes()).hexdigest() != digest:
        sys.exit("Unexpected APK")
    if mode == "publish":
        with tempfile.NamedTemporaryFile(dir=root, delete=False) as temp:
            temp.write(line.encode())
            temp.flush()
            os.fchmod(temp.fileno(), 0o644)
            os.fsync(temp.fileno())
        Path(temp.name).replace(latest)
"""


def metadata(apk, key):
    sdk = Path(os.environ["ANDROID_HOME"]) / "build-tools/36.0.0"
    signer = sdk / ("apksigner.bat" if os.name == "nt" else "apksigner")
    cert = subprocess.check_output([signer, "verify", "--print-certs", apk]).decode(errors="replace")
    if re.findall(r"certificate SHA-256 digest: ([0-9a-f]+)", cert) != [CERT]:
        raise ValueError("Wrong signing certificate")
    subprocess.run([sdk / "zipalign", "-c", "-P", "16", "4", apk], check=True)
    info = subprocess.check_output([sdk / "aapt2", "dump", "badging", apk]).decode(errors="replace")
    match = re.search(r"package: name='cn\.zhanghaoyang\.spectate\.mobile' versionCode='([1-9]\d*)' "
                      r"versionName='(\d{1,4}\.\d{1,4}\.\d{1,4})'", info)
    if not match or "native-code: 'arm64-v8a'" not in info or "android.permission.REQUEST_INSTALL_PACKAGES" not in info:
        raise ValueError("Unexpected Android build")
    with zipfile.ZipFile(apk) as package:
        if not any(key.encode() in package.read(n) for n in package.namelist() if n.endswith(".dex")):
            raise ValueError("Update channel mismatch")
    code, name = match.groups()
    size = apk.stat().st_size
    if size > 256 * 1024 * 1024 or int(code) > 2100000000:
        raise ValueError("Unsupported update")
    return code, name, str(size), hashlib.sha256(apk.read_bytes()).hexdigest()


def fetch(key, file, expected_size):
    conn = http.client.HTTPSConnection(SITE, timeout=30)
    try:
        conn.request("GET", "/android-preview/" + file, headers={"X-Spectate-Preview": key})
        reply = conn.getresponse()
        if reply.status != 200 or reply.length != expected_size:
            raise ValueError(f"Unexpected response {reply.status}, size {reply.length}")
        return reply.read()
    finally:
        conn.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("apk", type=Path)
    parser.add_argument("key_file", type=Path)
    parser.add_argument("--host")
    parser.add_argument("--stage-only", action="store_true")
    args = parser.parse_args()
    key = args.key_file.read_text().strip()
    if not re.fullmatch("[0-9a-f]{64}", key):
        parser.error("Invalid key")
    fields = metadata(args.apk, key)
    line = (" ".join(fields) + "\n").encode()
    print(line.decode(), flush=True)
    if not args.host:
        return
    if not re.fullmatch("[a-zA-Z0-9][a-zA-Z0-9_.@-]*", args.host):
        parser.error("Invalid SSH host")
    encoded = base64.b64encode(REMOTE.encode()).decode()
    command = ["ssh", "-o", "BatchMode=yes", "-o", "ConnectTimeout=15", args.host,
               f"""python3 -c "import base64;exec(base64.b64decode('{encoded}'))" """]
    with args.apk.open("rb") as apk:
        subprocess.run([*command, "stage", *fields], stdin=apk, check=True, timeout=900)
    print("Staged object, checking HTTPS", flush=True)
    body = fetch(key, fields[3] + ".apk", int(fields[2]))
    if hashlib.sha256(body).hexdigest() != fields[3]:
        raise ValueError("Published object hash mismatch")
    if not args.stage_only:
        subprocess.run([*command, "publish", *fields], stdin=subprocess.DEVNULL, check=True, timeout=60)
        if fetch(key, "latest.txt", len(line)) != line:
            raise ValueError("Published manifest mismatch")
        print("Verified public HTTPS response with preview credentials")


if __name__ == "__main__":
    main()

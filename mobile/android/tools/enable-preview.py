"""Run once on the preview host with a 32-byte hex key on stdin."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

SITE = Path("/etc/nginx/sites-available/bazzar.zhanghaoyang.cn")
RULE = Path("/etc/nginx/snippets/spectate-android-preview.conf")
INCLUDE = f"    include {RULE};\n"
ANCHOR = "    location = /download { try_files /index.html =404; }\n"


def replace(path, content, mode):
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as stream:
        stream.write(content.encode())
        os.fchmod(stream.fileno(), mode)
    os.replace(stream.name, path)


def reload_site():
    subprocess.run(["nginx", "-t"], check=True)
    subprocess.run(["systemctl", "reload", "nginx"], check=True)


def main():
    key = sys.stdin.read().strip()
    if not re.fullmatch("[0-9a-f]{64}", key):
        sys.exit("Invalid preview key")
    rule = r"""    location ~ "^/android-preview/(latest\.txt|[0-9a-f]{64}\.apk)$" {
        if ($http_x_spectate_preview != "KEY") { return 403; }
        try_files $uri =404;
        default_type application/octet-stream;
        add_header Cache-Control "private, no-store" always;
    }
""".replace("KEY", key)
    original = SITE.read_text()
    if INCLUDE in original and RULE.read_text() == rule:
        return
    if original.count(ANCHOR) != 1 or RULE.exists() or INCLUDE in original or "android-preview" in original:
        sys.exit("Review current site before enabling the preview route")
    backup = SITE.with_name(SITE.name + ".before-android-preview")
    with backup.open("x") as saved:
        saved.write(original)
    mode = SITE.stat().st_mode & 0o777
    replace(RULE, rule, 0o600)
    if SITE.read_text() != original:
        sys.exit("Site changed during setup")
    replace(SITE, original.replace(ANCHOR, ANCHOR + INCLUDE), mode)
    try:
        reload_site()
    except Exception:
        replace(SITE, original, mode)
        reload_site()
        raise


if __name__ == "__main__":
    main()

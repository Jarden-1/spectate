"""Report new broken relative Markdown links and links orphaned by a move."""

import argparse
import posixpath
import re
import subprocess
from pathlib import Path
from urllib.parse import unquote


ROOT = Path(__file__).resolve().parents[2]
INLINE_LINK = re.compile(r"\]\((<[^>]+>|[^()\s]+)")
FENCE = re.compile(r"^ {0,3}(`{3,}|~{3,})")


def git(*args):
    return subprocess.check_output(("git", *args), cwd=ROOT).decode("utf-8")


def files_at(revision):
    return set(git("ls-tree", "-r", "-z", "--name-only", revision).rstrip("\0").split("\0")) - {""}


def paths_and_directories(files):
    paths = {"."}
    for file in files:
        while file not in paths:
            paths.add(file)
            file = posixpath.dirname(file) or "."
    return paths


def local_links(document, filename):
    fence = None
    for number, line in enumerate(document.splitlines(), 1):
        marker = FENCE.match(line)
        if marker:
            if fence is None:
                fence = marker[1]
            elif marker[1].startswith(fence) and not line[marker.end():].strip():
                fence = None
            continue
        if fence:
            continue
        for match in INLINE_LINK.finditer(line):
            href = match[1].removeprefix("<").removesuffix(">").split("#", 1)[0]
            if not href or href.startswith("/") or re.match(r"^[a-zA-Z][a-zA-Z0-9+.-]*:", href):
                continue
            target = posixpath.normpath(posixpath.join(posixpath.dirname(filename), unquote(href)))
            if not target.startswith("../") and target != "..":
                yield number, href, target


def main():
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("base", help="Git revision to compare with HEAD")
    base = git("rev-parse", "--verify", "--end-of-options", args.parse_args().base + "^{commit}").strip()
    old = files_at(base)
    current = files_at("HEAD")
    available = paths_and_directories(current)
    removed = paths_and_directories(old) - available
    modified = set(git("diff", "--name-only", "-z", base, "HEAD", "--", "*.md").split("\0"))
    failed = False

    for filename in sorted(name for name in current if name.endswith(".md")):
        links = local_links(git("show", "HEAD:" + filename), filename)
        previous = None
        for line, href, target in links:
            if target in available:
                continue
            if target not in removed:
                if filename not in modified:
                    continue
                if previous is None:
                    document = git("show", base + ":" + filename) if filename in old else ""
                    previous = {dest for _, _, dest in local_links(document, filename)}
                if target in previous:
                    continue
            print(f"{filename}:{line}: broken relative link: {href}")
            failed = True

    if not failed:
        print("No new or orphaned relative Markdown links.")
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())

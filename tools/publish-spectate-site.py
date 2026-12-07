"""Publish the files produced by release-spectate.ps1 on the download server."""

import fcntl
import hashlib
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import struct
import sys
import zipfile

SITE = Path("/var/www/bazzar-spectate")
ARCHIVE = "Bazaar-spectate-Windows-x64.zip"
INSTALLER = "Bazaar-Spectate-Setup-x64.exe"
MEDIA_URL = re.compile(r'(?:src|poster)="/media/(spectate-demo-([0-9a-f]{16})\.(mp4|webp))"')


def version_tuple(text):
    match = re.fullmatch(r"(\d+)\.(\d+)\.(\d+)-dev\.(\d+)", text)
    if not match:
        raise ValueError(f"Invalid release version {text!r}")
    return tuple(map(int, match.groups()))


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def prepare_installer(path, stub, package, expected_hash):
    with path.open("wb") as executable, package.open("rb") as payload:
        executable.write(stub)
        shutil.copyfileobj(payload, executable)
        executable.write(struct.pack("<4sq", b"SPZ1", package.stat().st_size))
    if digest(path) != expected_hash:
        raise ValueError("Unexpected installer hash")


def staging_directory(site, stage):
    site, stage = site.resolve(strict=True), stage.resolve(strict=True)
    if stage.parent != site or not re.fullmatch(r"\.publish\.[A-Za-z0-9]{10}", stage.name):
        raise ValueError("Unexpected publication staging path")
    return site, stage


def page_files(site, stage, version):
    page = stage / "index.html"
    html = page.read_text(encoding="utf-8")
    if f'<span class="version">{version}</span>' not in html or f'href="/files/{INSTALLER}"' not in html:
        raise ValueError("Download page version disagrees with the manifest")
    media = MEDIA_URL.findall(html)
    if html.count('"/media/') != len(media) or (media and sorted(ext for _, _, ext in media) != ["mp4", "webp"]):
        raise ValueError("Expected one video and one poster with hashed filenames")
    files = []
    for name, prefix, _ in media:
        staged, live = stage / name, site / "media" / name
        staged_hash = digest(staged)
        if not staged_hash.startswith(prefix):
            raise ValueError(f"Download media hash mismatch: {name}")
        if live.exists() and digest(live) != staged_hash:
            raise ValueError(f"Cannot replace cached media: {name}")
        files.append((staged, live))
    return files + [(page, site / page.name)]


def replace_files(files):
    for source, target in files:
        target.parent.mkdir(parents=True, exist_ok=True)
        source.chmod(0o644)
        os.replace(source, target)


def publish_page(site, stage):
    site, stage = staging_directory(site, stage)
    with (site / ".publish.lock").open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        version = (site / "test-update" / "manifest.txt").read_text(encoding="utf-8").splitlines()[0]
        version_tuple(version)
        replace_files(page_files(site, stage, version))
    print(f"Published download page for {version}")


def publish(site, stage, expected_zip_hash, source_commit, installer_hash):
    site, stage = staging_directory(site, stage)
    package = stage / ARCHIVE
    if digest(package) != expected_zip_hash:
        raise ValueError("Unexpected ZIP hash")
    if not re.fullmatch(r"[0-9a-f]{40}", source_commit):
        raise ValueError("Invalid source commit")
    manifest = stage / "manifest.txt"
    version, *lines = manifest.read_text(encoding="utf-8").splitlines()
    offered = version_tuple(version)

    channel = site / "test-update"
    objects = channel / "objects"
    live_manifest = channel / manifest.name
    live_archive = site / "files" / ARCHIVE
    with (site / ".publish.lock").open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if live_manifest.exists():
            old_version = version_tuple(live_manifest.read_text(encoding="utf-8").splitlines()[0])
            if offered < old_version or (offered == old_version and manifest.read_bytes() != live_manifest.read_bytes()):
                raise ValueError("The proposed version would replace an equal or newer build")
        download_page = page_files(site, stage, version)
        verified = []
        with zipfile.ZipFile(package) as archive:
            entries = {entry.filename.replace("\\", "/"): entry for entry in archive.infolist()}
            if "Install Bazaar Spectate.exe" not in entries or len(entries) != len(archive.infolist()):
                raise ValueError("Missing installer or duplicate ZIP entries")
            prepare_installer(stage / INSTALLER, archive.read(entries["Install Bazaar Spectate.exe"]),
                              package, installer_hash)
            if archive.read(entries["source-commit.txt"]).decode("ascii").strip() != source_commit:
                raise ValueError("The package source commit disagrees with the release candidate")
            if archive.read(entries["package-manifest.txt"]) != manifest.read_bytes():
                raise ValueError("The package and channel manifests disagree")
            if archive.read(entries["BazzarSpectate/test-version.txt"]).decode().strip() != version:
                raise ValueError("The package version disagrees with the manifest")
            for line in lines:
                expected, relative = line.split("\t", 1)
                path = PurePosixPath(relative)
                if not re.fullmatch("[a-f0-9]{64}", expected) or path.is_absolute() or ".." in path.parts:
                    raise ValueError(f"Invalid manifest row {relative!r}")
                with archive.open(entries["BazzarSpectate/" + relative]) as stream:
                    if hashlib.file_digest(stream, "sha256").hexdigest() != expected:
                        raise ValueError(f"Package hash mismatch for {relative}")
                target = objects / expected
                if not target.is_file() or digest(target) != expected:
                    prepared = stage / expected
                    if not prepared.exists():
                        with archive.open(entries["BazzarSpectate/" + relative]) as stream, prepared.open("wb") as output:
                            shutil.copyfileobj(stream, output)
                        verified.append((prepared, target))

        published = [(package, live_archive), (stage / INSTALLER, live_archive.parent / INSTALLER)]
        replace_files(verified + published + download_page + [(manifest, live_manifest)])
    print(f"Published {version} with {len(lines)} verified plugin files")


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--page-only":
        publish_page(SITE, Path(sys.argv[2]))
    else:
        publish(SITE, Path(sys.argv[1]), sys.argv[2], sys.argv[3], sys.argv[4])

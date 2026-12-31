# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

"""Verify the msi4nt 1.1.2 package in a checkout and optionally in a ZIP."""

import argparse
from datetime import datetime
from hashlib import sha256
from io import BytesIO
import os
from pathlib import Path
import subprocess
from zipfile import BadZipFile, ZipFile


ROOT = Path(__file__).resolve().parents[2]
VERSION = "1.1.2"
# The date of the package: in readme.txt, and every entry's in the ZIP. Not the
# tag's, so that the ZIP can be made, and its checksum recorded, before the tag.
RELEASED = "2026-12-31T22:00:00+08:00"
TAG = f"refs/tags/v{VERSION}"
RELEASE = f"releases/{VERSION}"
ARCHIVE = f"msi4nt-{VERSION}.zip"
ARCHIVE_CHECKSUM = f"releases/{ARCHIVE}.sha256"
FILES = {
    "LICENSE", "LICENSE-docs.md", "SHA256.TXT", "msi4nt.h", "readme.txt",
    "sample/M4NMON.EXE", "sample/msgclean.cmd", "sample/msgdemo.inf",
    "sample/msgdemo.sys",
}
DIRECTORIES = {"sample/"}


def git(*args, env=None):
    return subprocess.check_output(["git", *args], cwd=ROOT, env=env)


def require(condition, message):
    if not condition:
        raise ValueError(message)


def verify_tree():
    commit = git("rev-parse", "--verify", f"{TAG}^{{commit}}").decode("ascii").strip()
    released = datetime.fromisoformat(RELEASED)

    folder = ROOT / RELEASE
    paths = {path.relative_to(folder).as_posix() + ("/" if path.is_dir() else "")
             for path in folder.rglob("*")}
    require(paths == FILES | DIRECTORIES, f"Unexpected inventory in {RELEASE}")
    tree = f"{commit}:{RELEASE}"
    committed = git("ls-tree", "-r", "--name-only", "-z", tree).decode("ascii")
    require(set(committed.rstrip("\0").split("\0")) == FILES,
            f"Unexpected inventory in tagged {RELEASE}")

    files = {}
    manifest = []
    for name in sorted(FILES):
        data = (folder / name).read_bytes()
        require(data == git("cat-file", "blob", f"{tree}/{name}"),
                f"{name} differs from its tagged blob")
        files[name] = data
        if name != "SHA256.TXT":
            manifest.append(f"{sha256(data).hexdigest()} *{name}")
        if not name.lower().endswith((".exe", ".sys")):
            require(data.isascii(), f"{name} contains non-ASCII text")
    require(files["SHA256.TXT"].decode("ascii").splitlines() == manifest,
            "SHA256.TXT differs from the payload hashes")

    for name, source in (("msi4nt.h", "src/include/msi4nt.h"),
                         ("LICENSE", "LICENSE"), ("LICENSE-docs.md", "LICENSE-docs.md")):
        require(files[name] == git("cat-file", "blob", f"{commit}:{source}"),
                f"{name} differs from {source} at the release tag")

    template = git("cat-file", "blob", f"{commit}:releases/readme-template.txt")
    date = released.date().isoformat()
    readme = template.replace(b"@VERSION@", VERSION.encode("ascii"))
    readme = readme.replace(b"@DATE@", date.encode("ascii"))
    readme = readme.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
    source_line = f"This release was built from tag v{VERSION} ({date}).\r\n"
    require(source_line.encode("ascii") in readme, "Readme template lacks the release tag line")
    require(readme == files["readme.txt"], "readme.txt differs from the rendered template")
    require(b"DriverVer=11/23/2026,1.0.0.0" in files["sample/msgdemo.inf"].splitlines(),
            "Unexpected sample INF DriverVer")
    require(b"msi4nt 1 (c) 2026 Yeo Kheng Meng" in files["sample/msgdemo.sys"],
            "Sample driver signature is missing")
    require(b"RDC MSI4NT Monitor 1.1.2" in files["sample/M4NMON.EXE"],
            "Sample Monitor title is missing")
    checksum = (ROOT / ARCHIVE_CHECKSUM).read_bytes()
    require(checksum == git("cat-file", "blob", f"{commit}:{ARCHIVE_CHECKSUM}"),
            f"{ARCHIVE_CHECKSUM} differs from its tagged blob")
    return files, released, tree, checksum


def build_zip(tree, released):
    # Git stores both local DOS time and the UTC epoch in the ZIP.
    # POSIX TZ uses the opposite sign from the numeric UTC offset.
    offset = released.strftime("%z")
    sign = "-" if offset[0] == "+" else "+"
    env = dict(os.environ, TZ=f"XXX{sign}{offset[1:3]}:{offset[3:]}")
    return git("-c", "core.autocrlf=false", "archive", "--format=zip",
               f"--prefix=msi4nt-{VERSION}/", f"--mtime={released.isoformat()}", tree,
               env=env)


def verify_zip(data, filename, files, released, checksum):
    prefix = f"msi4nt-{VERSION}/"
    entries = {prefix} | {prefix + name for name in FILES | DIRECTORIES}
    stamp = released.timetuple()[:6]
    with ZipFile(BytesIO(data)) as archive:
        names = archive.namelist()
        require(len(names) == len(entries) and set(names) == entries,
                "ZIP inventory differs from the release inventory")
        for entry in archive.infolist():
            require(entry.date_time == stamp, f"Unexpected ZIP timestamp for {entry.filename}")
        for name, payload in files.items():
            require(archive.read(prefix + name) == payload, f"ZIP payload differs for {name}")
    digest = sha256(data).hexdigest()
    require(checksum.decode("ascii").splitlines() == [f"{digest} *{ARCHIVE}"],
            f"ZIP SHA-256 differs from {ARCHIVE_CHECKSUM} (got {digest})")
    print(f"{digest} *{filename}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group()
    source.add_argument("archive", nargs="?", type=Path, help="release ZIP to verify as well")
    source.add_argument("--rebuild", action="store_true", help="build and verify the tagged ZIP")
    args = parser.parse_args()
    try:
        files, released, tree, checksum = verify_tree()
        if args.archive is not None:
            verify_zip(args.archive.read_bytes(), args.archive.name, files, released, checksum)
        elif args.rebuild:
            verify_zip(build_zip(tree, released), ARCHIVE, files, released, checksum)
    except (OSError, ValueError, BadZipFile, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Release check failed: {error}\n")
    print(f"Release {VERSION} verified ({'tree and ZIP' if args.archive or args.rebuild else 'tree'}).")


if __name__ == "__main__":
    main()

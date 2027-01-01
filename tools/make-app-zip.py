#!/usr/bin/env python3
"""Archive the app without local ownership, timestamps, or extended attributes."""

import argparse
from pathlib import Path
import shutil
import stat
import zipfile


FIXED_DATE = (1980, 1, 1, 0, 0, 0)


def bundle_entries(bundle):
    """Yield ordinary bundle members in name order, without following symlinks."""
    for path in sorted((bundle, *bundle.rglob("*"))):
        mode = path.lstat().st_mode
        name = path.relative_to(bundle.parent).as_posix()
        if path.name == ".DS_Store" or path.name.startswith("._"):
            raise ValueError(f"Remove Finder metadata before archiving: {name}")
        if stat.S_ISDIR(mode):
            yield path, zip_info(name + "/", stat.S_IFDIR | 0o755, True)
        elif stat.S_ISREG(mode):
            permissions = 0o755 if mode & 0o111 else 0o644
            yield path, zip_info(name, stat.S_IFREG | permissions, False)
        else:
            raise ValueError(f"Only regular files and directories are supported: {name}")


def zip_info(name, mode, directory):
    entry = zipfile.ZipInfo(name, FIXED_DATE)
    entry.create_system = 3  # Unix mode bits for permissions, not user or group IDs.
    entry.external_attr = (mode << 16) | (0x10 if directory else 0)
    entry.compress_type = zipfile.ZIP_STORED if directory else zipfile.ZIP_DEFLATED
    return entry


def make_archive(app, destination):
    if app.is_symlink() or not app.is_dir() or app.suffix != ".app":
        raise ValueError("APP must be a real .app directory")
    app = app.resolve()
    destination = destination.absolute()
    parent = destination.parent.resolve()
    if parent == app or app in parent.parents:
        raise ValueError("The archive cannot be created inside the app bundle")

    entries = list(bundle_entries(app))
    out = destination.open("xb")
    try:
        with out, zipfile.ZipFile(out, "w") as archive:
            for path, entry in entries:
                if entry.is_dir():
                    archive.writestr(entry, b"")
                else:
                    with path.open("rb") as source, archive.open(entry, "w") as member:
                        shutil.copyfileobj(source, member)
    except BaseException:
        destination.unlink(missing_ok=True)
        raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app", type=Path)
    parser.add_argument("zip", type=Path)
    args = parser.parse_args()
    try:
        make_archive(args.app, args.zip)
    except (OSError, ValueError) as error:
        parser.exit(1, f"make-app-zip: {error}\n")
    print(f"Privacy-clean app archive: {args.zip}")


if __name__ == "__main__":
    main()

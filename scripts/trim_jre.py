#!/usr/bin/env python3
"""Trims the bundled OpenJDK 8 JRE for the headless FreeJ2ME host.

Usage: python scripts/trim_jre.py SRC_JRE DEST_DIR

Keeps everything the host can reach (full rt.jar/resources.jar/charsets, the
HotSpot JVM, headless AWT for BufferedImage/Graphics2D, ImageIO, security) and
drops what a MIDlet player never loads: docs, splash/looks images, debugging
(jdwp/hprof/instrument), JMX/JFR/management, the JS engine (Nashorn + jjs),
applet/plugin support, the Sound native libraries (the host does its own audio)
and the X11 (xawt) toolkit.

Headless AWT natives MUST stay: libawt.so, libawt_headless.so,
libfontmanager.so, libfreetype.so, liblcms.so and libjpeg.so.  FreeJ2ME's
Graphics2D path reaches java.awt.image.ColorModel, whose static initialiser
calls System.loadLibrary("awt"); dropping libawt.so crashed every MIDlet with
UnsatisfiedLinkError (the toast showed "游戏已退出: Exception in thread main
java.lang.UnsatisfiedLinkError ... at java.awt.image.ColorModel$1.run").

scripts/dev.py uses this by default; set EASYJ2ME_FULL_JRE=1 to bundle the
untrimmed JRE instead.
"""
from __future__ import annotations

import shutil
import sys
from pathlib import Path

# Files/directories removed relative to the JRE root.
DROP_DIRS = [
    "man",
    "lib/fonts",
    "lib/images",
    "lib/applet",
    "lib/management",
    "lib/jfr",
]

DROP_FILES = [
    # Java modules a MIDlet player never uses
    "lib/jfr.jar",
    "lib/management.jar",
    "lib/mgmt.jar",
    "lib/plugin.jar",
    "lib/deploy.jar",
    "lib/javaws.jar",
    "lib/mgmtrmi.jar",
    "lib/xerces.jar",
    "lib/xmlparser.jar",
    "lib/javafx.properties",
    "lib/jfxrt.jar",
    "lib/ext/nashorn.jar",
    "lib/ext/cldrdata.jar",
    "lib/ext/jfxrt.jar",
    "lib/ext/jaccess.jar",
    # tools and launchers: only bin/java is used
    "bin/jfr",
    "bin/jjs",
    "bin/keytool",
    "bin/orbd",
    "bin/pack200",
    "bin/policytool",
    "bin/rmid",
    "bin/rmiregistry",
    "bin/servertool",
    "bin/tnameserv",
    "bin/unpack200",
    "bin/javaw",
    "bin/jcontrol",
    "Welcome.html",
    "readme.txt",
    "DISCLAIMER",
    # native libraries: debugging, splash, sound, JavaFX, AWT/windowing
    "lib/aarch64/libjdwp.so",
    "lib/aarch64/libdt_socket.so",
    "lib/aarch64/libhprof.so",
    "lib/aarch64/libinstrument.so",
    "lib/aarch64/libjava_crw_demo.so",
    "lib/aarch64/libsplashscreen.so",
    "lib/aarch64/libjsound.so",
    "lib/aarch64/libjsoundalsa.so",
    "lib/aarch64/libnpt.so",
    # Headless AWT natives are NOT dropped: FreeJ2ME's Graphics2D path reaches
    # java.awt.image.ColorModel, whose static initialiser calls
    # System.loadLibrary("awt").  Without libawt.so the MIDlet dies with
    # UnsatisfiedLinkError: no awt in java.library.path.
    "lib/aarch64/libawt_xawt.so",   # X11 toolkit only; headless never loads it
]


def _ignored(src: Path):
    drop_files = {rel for rel in DROP_FILES}

    def ignore(directory: str, names: list[str]) -> set[str]:
        rel_dir = Path(directory).relative_to(src).as_posix()
        skip: set[str] = set()
        for name in names:
            rel = name if rel_dir == "." else f"{rel_dir}/{name}"
            if rel in drop_files:
                skip.add(name)
                continue
            for drop_dir in DROP_DIRS:
                if rel == drop_dir or rel.startswith(drop_dir + "/"):
                    skip.add(name)
                    break
        return skip

    return ignore


def trim(src: Path, dest: Path) -> tuple[int, int]:
    if dest.exists():
        shutil.rmtree(dest)
    shutil.copytree(src, dest, ignore=_ignored(src), symlinks=True)
    for rel in DROP_FILES:
        target = dest / rel
        if target.is_file():
            target.unlink()
    count = lambda tree: sum(p.stat().st_size for p in tree.rglob("*") if p.is_file())
    return count(src), count(dest)


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    src = Path(sys.argv[1])
    dest = Path(sys.argv[2])
    if not (src / "bin" / "java").is_file():
        print(f"{src}: not a JRE (bin/java missing)", file=sys.stderr)
        return 1
    before, after = trim(src, dest)
    print(f"trimmed JRE: {before / 1048576:.1f} MiB -> {after / 1048576:.1f} MiB ({dest})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

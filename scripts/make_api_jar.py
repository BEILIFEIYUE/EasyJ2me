#!/usr/bin/env python3
"""Compile the FreeJ2ME CLDC/MIDP API stubs into build/j2me-cli.jar.

The JAR is only a compile-time bootclasspath for the bundled demo MIDlet
(sample/BeanMidlet.java); it is never shipped.  The sources under api/ come
from FreeJ2ME (GPL-3.0), which device-hosted MIDlets link against directly at
run time.
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
API = ROOT / "api"
BUILD = ROOT / "build"
OUT = BUILD / "j2me-cli.jar"


def find_jdk() -> Path | None:
    env = os.environ.get("JAVA_HOME")
    if env and (Path(env) / "bin" / "javac.exe").exists():
        return Path(env)
    tools = ROOT.parent / "EasyMrp" / ".tools"
    for candidate in sorted((tools / "jdk8-x64").glob("zulu*/bin/javac.exe")):
        return candidate.parent.parent
    which = shutil.which("javac")
    return Path(which).parent.parent if which else None


def main() -> int:
    jdk = find_jdk()
    if not jdk:
        print("a JDK 8 is required (set JAVA_HOME)", file=sys.stderr)
        return 1
    javac = jdk / "bin" / ("javac.exe" if os.name == "nt" else "javac")
    classes = BUILD / "cliapi"
    if classes.exists():
        shutil.rmtree(classes)
    classes.mkdir(parents=True)
    sources = sorted(API.rglob("*.java"))
    argfile = BUILD / "cliapi-sources.txt"
    argfile.write_text(
        "\n".join('"' + str(path).replace("\\", "\\\\") + '"' for path in sources) + "\n",
        encoding="utf-8",
    )
    result = subprocess.run(
        [str(javac), "-encoding", "UTF-8", "-nowarn", "-source", "8", "-target", "8",
         "-d", str(classes), f"@{argfile}"],
        capture_output=True,
        text=True,
    )
    if result.returncode != 0:
        print(result.stdout[-4000:], result.stderr[-4000:], file=sys.stderr)
        return result.returncode
    with zipfile.ZipFile(OUT, "w", zipfile.ZIP_DEFLATED) as archive:
        for top in ("javax", "com"):
            base = classes / top
            if not base.exists():
                continue
            for path in sorted(base.rglob("*.class")):
                archive.write(path, path.relative_to(classes).as_posix())
    print(f"API jar: {OUT} ({OUT.stat().st_size} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

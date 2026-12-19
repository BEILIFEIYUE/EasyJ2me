#!/usr/bin/env python3
"""Build the bundled EasyJ2me sample MIDlet "Magic Bean Saga" (豆豆大冒险).

The game source (sample/BeanMidlet.java) is compiled against the tiny
CLDC/MIDP API stubs that ship in this project (api/, built by
scripts/make_api_jar.py) and packed into runtime/demo/MagicBeanSaga.jar,
which every EasyJ2me package carries as a legal, original demo.

Requires a JDK 8 `javac` (see scripts/dev.py for how the toolchain is found).
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SAMPLE = ROOT / "sample" / "BeanSaga.java"
OUT_JAR = ROOT / "runtime" / "demo" / "BeanSaga.jar"
BUILD = ROOT / "build" / "sample"
API_JAR = ROOT / "build" / "j2me-cli.jar"

MANIFEST = """Manifest-Version: 1.0
MIDlet-Name: Bean Saga
MIDlet-Version: 1.0
MIDlet-Vendor: EasyJ2me
MIDlet-Description: An original pixel jumper shipped with EasyJ2me as a demo.
MIDlet-1: Bean Saga, , com.cyjo.BeanSaga
MicroEdition-Configuration: CLDC-1.0
MicroEdition-Profile: MIDP-2.0

"""


def find_jdk(script: Path) -> Path | None:
    env = os.environ.get("JAVA_HOME")
    if env and (Path(env) / "bin" / "javac.exe").exists():
        return Path(env)
    tools = ROOT.parent / "EasyMrp" / ".tools"
    for candidate in sorted((tools / "jdk8-x64").glob("zulu*/bin/javac.exe")):
        return candidate.parent.parent
    which = shutil.which("javac")
    return Path(which).parent.parent if which else None


def main() -> int:
    if not API_JAR.is_file():
        print(f"missing {API_JAR}; run scripts/make_api_jar.py first", file=sys.stderr)
        return 1
    jdk = find_jdk(Path(__file__))
    if not jdk:
        print("a JDK 8 is required (set JAVA_HOME)", file=sys.stderr)
        return 1
    classes = BUILD / "classes"
    if classes.exists():
        shutil.rmtree(classes)
    classes.mkdir(parents=True)
    javac = jdk / "bin" / ("javac.exe" if os.name == "nt" else "javac")
    # The API classes are prepended to the bootclasspath so the JWE jar cannot
    # shadow javax.microedition; the MIDlet itself only uses MIDP/CLDC APIs.
    boot = f"{API_JAR}{os.pathsep}{jdk / 'jre' / 'lib' / 'rt.jar'}"
    result = subprocess.run(
        [str(javac), "-encoding", "UTF-8", "-nowarn", "-source", "8", "-target", "8",
         "-bootclasspath", boot, "-d", str(classes), str(SAMPLE)],
        cwd=str(ROOT),
        capture_output=True,
        text=True,
    )
    if result.returncode != 0:
        print(result.stdout, result.stderr, file=sys.stderr)
        return result.returncode
    OUT_JAR.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(OUT_JAR, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        archive.writestr("META-INF/MANIFEST.MF", MANIFEST)
        for path in sorted(classes.rglob("*.class")):
            archive.write(path, path.relative_to(classes).as_posix())
    print(f"sample JAR: {OUT_JAR} ({OUT_JAR.stat().st_size} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

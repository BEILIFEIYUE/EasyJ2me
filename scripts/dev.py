#!/usr/bin/env python3
"""EasyJ2me build and packaging entry points (Windows workstation + Gizlet OS).

Commands:
  test        Compile and run the pure-C unit tests (settings, layout, logic).
  jars        Rebuild the embedded FreeJ2ME host jar and the J2ME API jar.
  sample      Rebuild the bundled original demo MIDlet (runtime/demo/BeanSaga.jar).
  preview     Build the Windows desktop preview (build/preview/easyj2me.exe).
  package     Build the Gizlet OS aarch64 .gzl into dist/.
  run         Run the Windows preview (extra arguments are forwarded).

Environment overrides:
  ZIG              path to zig 0.13.x (C compiler for aarch64 and x86_64-windows-gnu)
  JAVA_HOME / JAVAC JDK 8 (kept for FreeJ2ME's Java 8 bytecode)
  VERSION          optional version override for packaging (default: gizlet.toml)
"""
from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tomllib
import zipfile

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"
DIST = ROOT / "dist"
TARGET = "aarch64-unknown-linux-gnu"
TIER = "lite"
ENTRY = "bin/easy-j2me"
APP_SOURCES = ["main.c", "host.c", "ui.c", "settings.c", "logic.c", "layout.c", "utf8.c"]
TEST_SOURCES = ["settings.c", "layout.c", "logic.c"]
FREEJ2ME_SRC = ROOT / "freej2me-master" / "src"
OVERRIDE_JAVA = ROOT / "src" / "java"
API_JAVA = ROOT / "api"
JRE_AARCH64 = ROOT / ".tools" / "jre8-aarch64"


def _first_existing(candidates: list[Path | None]) -> Path | None:
    for candidate in candidates:
        if candidate and candidate.exists():
            return candidate
    return None


def find_zig() -> Path:
    env = os.environ.get("ZIG")
    found = _first_existing([
        Path(env) if env else None,
        ROOT / ".tools" / "zig-py" / "ziglang" / "zig.exe",
        ROOT / ".tools" / "zig" / "zig.exe",
        Path(r"D:\R36S\EasyMrp\.tools\zig-py\ziglang\zig.exe"),
    ])
    if not found:
        which = shutil.which("zig")
        found = Path(which) if which else None
    if not found:
        raise SystemExit("zig 0.13.x was not found. Set ZIG=/path/to/zig.")
    return found


def find_jdk() -> Path:
    env = os.environ.get("JAVA_HOME")
    found = _first_existing([
        Path(env) if env else None,
        ROOT / ".tools" / "jdk8-x64",
    ])
    if found and not (found / "bin" / "javac.exe").exists():
        for candidate in sorted(found.glob("zulu*/bin/javac.exe")):
            return candidate.parent.parent
    if not found:
        raise SystemExit("JDK 8 was not found. Set JAVA_HOME to a JDK 8 directory.")
    return found


def find_jre_aarch64() -> Path:
    found = _first_existing([JRE_AARCH64, ROOT / ".tools" / "jre8-aarch64"])
    if found:
        for candidate in sorted(found.glob("zulu*/bin/java")):
            return candidate.parent.parent
    raise SystemExit("The aarch64 JRE 8 was not found under .tools/jre8-aarch64.")


def find_sdl_include() -> Path:
    env = os.environ.get("SDL2_INCLUDE")
    found = _first_existing([
        Path(env) if env else None,
        ROOT / ".tools" / "sdl2-inc",
        Path(r"D:\R36S\EasyMrp\.tools\sdl2-inc"),
    ])
    if not found or not (found / "SDL2" / "SDL.h").is_file():
        raise SystemExit("SDL2 headers were not found. Set SDL2_INCLUDE to a directory containing SDL2/SDL.h.")
    return found


def find_sdl_dll() -> Path:
    env = os.environ.get("SDL2_DLL")
    found = _first_existing([
        Path(env) if env else None,
        ROOT / ".tools" / "sdl2-win" / "sdl2dll" / "dll" / "SDL2.dll",
        Path(r"D:\R36S\EasyMrp\.tools\sdl2-win\sdl2dll\dll\SDL2.dll"),
    ])
    if not found:
        raise SystemExit("SDL2.dll (2.32.x x64) was not found. Set SDL2_DLL.")
    return found


def find_sdl_so() -> Path:
    env = os.environ.get("GIZLET_SDL2_LIB")
    found = _first_existing([
        Path(env) if env else None,
        ROOT / ".tools" / "runtime1" / "lib" / "libSDL2-2.0.so.0",
        Path(r"D:\R36S\EasyMrp\.tools\runtime1\lib\libSDL2-2.0.so.0"),
    ])
    if not found:
        raise SystemExit("Runtime 1's libSDL2-2.0.so.0 was not found. Set GIZLET_SDL2_LIB.")
    return found


def run(command: list[str], *, cwd: Path = ROOT, env: dict | None = None) -> None:
    printable = " ".join(str(part) for part in command)
    print(f"+ {printable}", flush=True)
    result = subprocess.run([str(part) for part in command], cwd=str(cwd), env=env)
    if result.returncode != 0:
        raise SystemExit(result.returncode)


def _javac_args_sources(paths: list[Path], argfile: Path) -> None:
    lines = ['"' + str(path).replace("\\", "\\\\") + '"' for path in paths]
    argfile.parent.mkdir(parents=True, exist_ok=True)
    argfile.write_text("\n".join(lines) + "\n", encoding="utf-8")


def build_host_jar() -> Path:
    """Compiles FreeJ2ME + EasyJ2me overrides into runtime/easyj2me-host.jar."""
    jdk = find_jdk()
    javac = jdk / "bin" / "javac.exe"
    jar = jdk / "bin" / "jar.exe"
    frames = FREEJ2ME_SRC / "org" / "recompile" / "freej2me"
    sources: list[Path] = []
    for path in sorted(FREEJ2ME_SRC.rglob("*.java")):
        rel = path.relative_to(FREEJ2ME_SRC).as_posix()
        if rel.startswith("org/recompile/freej2me/") or rel.startswith("org/recompile/mobile/"):
            continue
        if rel.startswith("com/nokia/mid/ui/Direct"):
            continue
        sources.append(path)
    for path in sorted((FREEJ2ME_SRC / "com" / "nokia" / "mid" / "ui").glob("Direct*.java")):
        sources.append(path)
    # FreeJ2ME's org.recompile.mobile package (patched in api/) must be part of
    # the compilation too: javax.microedition classes in the upstream tree
    # reference Mobile / MobilePlatform.
    for name in ("Mobile.java", "MobilePlatform.java", "PlatformImage.java", "PlatformGraphics.java", "PlatformFont.java", "WavImaAdpcmDecoder.java"):
        sources.append(API_JAVA / "org" / "recompile" / "mobile" / name)
    for name in ("MIDletLoader.java", "PlatformPlayer.java"):
        sources.append(OVERRIDE_JAVA / "org" / "recompile" / "mobile" / name)
    for path in sorted((OVERRIDE_JAVA / "org" / "recompile" / "freej2me").glob("*.java")):
        sources.append(path)
    for path in sorted((OVERRIDE_JAVA / "javafx").rglob("*.java")):
        sources.append(path)
    classes = BUILD / "host-classes"
    if classes.exists():
        shutil.rmtree(classes)
    classes.mkdir(parents=True)
    argfile = BUILD / "host-sources.txt"
    _javac_args_sources(sources, argfile)
    run([str(javac), "-encoding", "UTF-8", "-nowarn", "-source", "8", "-target", "8", "-d", str(classes), f"@{argfile}"])
    out = BUILD / "easyj2me-host.jar"
    if out.exists():
        out.unlink()
    run([str(jar), "cf", str(out), "-C", str(classes), "."])
    print(f"host jar: {out} ({out.stat().st_size} bytes)")
    return out


def build_api_jar() -> Path:
    """Builds the compile-time CLDC/MIDP API jar used by the sample MIDlet.

    Note: the API sources reference org.recompile.mobile classes, so this jar
    is only used for *compiling samples*; at run time the MIDlet links against
    the real FreeJ2ME classes inside easyj2me-host.jar.
    """
    jdk = find_jdk()
    javac = jdk / "bin" / "javac.exe"
    jar = jdk / "bin" / "jar.exe"
    sources: list[Path] = []
    for path in sorted((FREEJ2ME_SRC / "javax").rglob("*.java")):
        if "microui" in path.parts:
            continue
        sources.append(path)
    for path in (FREEJ2ME_SRC / "com" / "nokia" / "mid" / "ui").glob("Direct*.java"):
        sources.append(path)
    for name in ("Mobile.java", "MobilePlatform.java", "PlatformImage.java", "PlatformGraphics.java", "PlatformFont.java", "WavImaAdpcmDecoder.java"):
        sources.append(API_JAVA / "org" / "recompile" / "mobile" / name)
    # Minimal org.recompile.mobile stubs are not needed: the API sources are
    # compiled against the real classes from the host tree in one pass below.
    sources.extend(sorted((API_JAVA / "org" / "objectweb").rglob("*.java")))
    # javax.microedition.media references PlatformPlayer; the real Java 8
    # implementation from the host tree compiles fine without javax.sound.
    sources.append(OVERRIDE_JAVA / "org" / "recompile" / "mobile" / "PlatformPlayer.java")
    sources.append(OVERRIDE_JAVA / "org" / "recompile" / "mobile" / "MIDletLoader.java")
    classes = BUILD / "api-classes"
    if classes.exists():
        shutil.rmtree(classes)
    classes.mkdir(parents=True)
    argfile = BUILD / "api-sources.txt"
    _javac_args_sources(sources, argfile)
    run([str(javac), "-encoding", "UTF-8", "-nowarn", "-source", "8", "-target", "8", "-d", str(classes), f"@{argfile}"])
    out = BUILD / "j2me-cli.jar"
    if out.exists():
        out.unlink()
    run([str(jar), "cf", str(out), "-C", str(classes), "javax"])
    print(f"api jar: {out} ({out.stat().st_size} bytes)")
    return out


def build_sample() -> Path:
    out = ROOT / "runtime" / "demo" / "BeanSaga.jar"
    run([sys.executable, str(ROOT / "scripts" / "make_sample_jar.py")])
    return out


def compile_preview() -> Path:
    zig = find_zig()
    sdl_inc = find_sdl_include()
    sdl_dll = find_sdl_dll()
    out_dir = BUILD / "preview"
    out_dir.mkdir(parents=True, exist_ok=True)
    exe = out_dir / "easyj2me.exe"
    sources = [str(ROOT / "src" / name) for name in APP_SOURCES]
    run([
        str(zig), "cc", "-target", "x86_64-windows-gnu", "-std=c11", "-O2", "-DSDL_MAIN_HANDLED",
        f"-I{ROOT / 'src'}", f"-I{sdl_inc}", *sources, str(sdl_dll), "-o", str(exe),
    ])
    shutil.copy2(sdl_dll, out_dir / "SDL2.dll")
    print(f"preview: {exe}")
    return exe


def compile_aarch64() -> Path:
    zig = find_zig()
    sdl_inc = find_sdl_include()
    sdl_so = find_sdl_so()
    out_dir = BUILD / "aarch64"
    out_dir.mkdir(parents=True, exist_ok=True)
    exe = out_dir / "easy-j2me"
    sources = [str(ROOT / "src" / name) for name in APP_SOURCES]
    run([
        str(zig), "cc", "-target", "aarch64-linux-gnu.2.36", "-std=gnu11", "-D_GNU_SOURCE", "-O2", "-DSDL_MAIN_HANDLED",
        f"-I{ROOT / 'src'}", f"-I{sdl_inc}", *sources, str(sdl_so),
        "-Wl,-rpath,$ORIGIN/../runtime/lib", "-Wl,--allow-shlib-undefined",
        "-lpthread", "-lm", "-ldl", "-o", str(exe),
    ])
    print(f"aarch64 binary: {exe} ({exe.stat().st_size} bytes)")
    return exe


def test_command() -> int:
    zig = find_zig()
    out_dir = BUILD / "tests"
    out_dir.mkdir(parents=True, exist_ok=True)
    exe = out_dir / ("test_core.exe" if sys.platform == "win32" else "test_core")
    command = [str(zig), "cc"]
    if sys.platform == "win32":
        command += ["-target", "x86_64-windows-gnu"]
    command += [
        "-std=c11", "-O2", "-UNDEBUG", "-Wall", "-Wextra", "-Werror",
        f"-I{ROOT / 'src'}",
        str(ROOT / "tests" / "test_core.c"),
        *(str(ROOT / "src" / name) for name in TEST_SOURCES),
        "-o", str(exe),
    ]
    run(command)
    run([str(exe)])
    return 0


def _stage_common(stage: Path) -> None:
    (stage / "bin").mkdir(parents=True, exist_ok=True)
    (stage / "assets" / "fonts").mkdir(parents=True, exist_ok=True)
    (stage / "licenses").mkdir(parents=True, exist_ok=True)


def build_manifest(spec: dict, package: dict, version: str) -> dict:
    """Schema 3 manifest for a runner-backed app (FreeJ2ME inside Java 8)."""
    manifest = {
        "schema": 3,
        "kind": "app",
        "id": spec["id"],
        "name": spec["name"],
        "version": version,
        "runtime": spec["runtime"],
        "target": package["target"],
        "tier": package["tier"],
        "entry": package["entry"],
        "runner": package["runner"],
        "runtimes": package["runtimes"],
        "args": package.get("args", []),
        "payload": package["payload"],
        "icon": "icon.png",
        "platform": spec.get("platform", "native"),
    }
    for key in ("names", "description", "descriptions", "color"):
        if key in spec:
            manifest[key] = spec[key]
    return manifest


def write_checksums(stage: Path) -> None:
    checksums = stage / "CHECKSUMS"
    files = sorted(p for p in stage.rglob("*") if p.is_file() and p != checksums)
    lines = [f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.relative_to(stage).as_posix()}\n" for p in files]
    checksums.write_text("".join(lines), encoding="utf-8", newline="\n")


def _tools_file() -> Path:
    return Path(os.environ["EASYJ2ME_TOOLS"]) if os.environ.get("EASYJ2ME_TOOLS") else ROOT / ".tools"


def find_mksquashfs() -> Path | None:
    """Locates mksquashfs: MKSQUASHFS, PATH, or the static build under .tools/."""
    env = os.environ.get("MKSQUASHFS")
    candidates = [
        Path(env) if env else None,
        _first_existing([_tools_file() / "squashfs-tools" / "mksquashfs"]),
        _first_existing([_tools_file() / "appimage-extract" / "usr" / "bin" / "mksquashfs"]),
    ]
    which = shutil.which("mksquashfs")
    if which:
        candidates.append(Path(which))
    for candidate in candidates:
        if candidate and candidate.is_file():
            return candidate
    return None


def build_payload(payload_dir: Path, payload: Path) -> None:
    """Builds the SquashFS image holding the Java host, Java-free and reproducible.

    Uses mksquashfs when available (PAYLOAD_COMP=mksquashfs); otherwise the
    pure-Python gzip SquashFS 4.0 writer in scripts/squashfs.py.
    """
    mksquashfs = find_mksquashfs()
    if mksquashfs and os.environ.get("EASYJ2ME_PAYLOAD") != "python":
        if payload.exists():
            payload.unlink()
        run([str(mksquashfs), str(payload_dir), str(payload), "-noappend", "-all-root", "-comp", "gzip",
             "-b", "128K", "-no-xattrs", "-no-fragments", "-all-time", "1700000000",
             "-mkfs-time", "1700000000", "-no-progress", "-processors", "1"])
        return
    sys.path.insert(0, str(ROOT / "scripts"))
    import squashfs  # noqa: PLC0415
    image = squashfs.build_image(payload_dir)
    if image[:4] != b"hsqs":
        raise SystemExit("payload writer did not produce a SquashFS image")
    payload.write_bytes(image)
    print(f"payload: {payload.name} ({len(image)} bytes, python squashfs writer)")


def _stage_common(stage: Path) -> None:
    (stage / "bin").mkdir(parents=True, exist_ok=True)
    (stage / "assets" / "fonts").mkdir(parents=True, exist_ok=True)
    (stage / "licenses").mkdir(parents=True, exist_ok=True)


def build_manifest(spec: dict, package: dict, version: str) -> dict:
    """Schema 3 manifest for a runner-backed app (FreeJ2ME inside Java 8)."""
    manifest = {
        "schema": 3,
        "kind": "app",
        "id": spec["id"],
        "name": spec["name"],
        "version": version,
        "runtime": spec["runtime"],
        "target": package["target"],
        "tier": package["tier"],
        "entry": package["entry"],
        "runner": package["runner"],
        "runtimes": package["runtimes"],
        "args": package.get("args", []),
        "payload": package["payload"],
        "icon": "icon.png",
        "platform": spec.get("platform", "native"),
    }
    for key in ("names", "description", "descriptions", "color"):
        if key in spec:
            manifest[key] = spec[key]
    return manifest


def write_checksums(stage: Path) -> None:
    checksums = stage / "CHECKSUMS"
    files = sorted(p for p in stage.rglob("*") if p.is_file() and p != checksums)
    lines = [f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.relative_to(stage).as_posix()}\n" for p in files]
    checksums.write_text("".join(lines), encoding="utf-8", newline="\n")


def package_command(args: list[str]) -> int:
    targets = [a for a in args if not a.startswith("-")]
    if targets and targets != [TARGET]:
        raise SystemExit(f"Only {TARGET} is supported; got: {', '.join(targets)}")
    spec = tomllib.loads((ROOT / "gizlet.toml").read_text(encoding="utf-8"))
    version = os.environ.get("VERSION") or spec["version"]
    packages = [p for p in spec.get("packages", []) if p.get("target") == TARGET]
    if len(packages) != 1:
        raise SystemExit("gizlet.toml must declare exactly one aarch64-unknown-linux-gnu package")
    package = packages[0]
    exe = compile_aarch64()
    host_jar = ROOT / "build" / "easyj2me-host.jar"
    api_jar = ROOT / "build" / "j2me-cli.jar"
    sample_jar = ROOT / "runtime" / "demo" / "BeanSaga.jar"
    for required in (host_jar, api_jar, sample_jar):
        if not required.is_file():
            raise SystemExit(f"missing {required}; run `dev.py jars` and `dev.py sample` first")

    # stage = the .gzl root; payload-tree = the runtime payload tree.
    stage_root = BUILD / "package"
    if stage_root.exists():
        shutil.rmtree(stage_root)
    _stage_common(stage_root)
    shutil.copy2(exe, stage_root / ENTRY)
    shutil.copy2(ROOT / "store" / "icon.png", stage_root / "icon.png")
    for path in sorted((ROOT / "assets" / "fonts").iterdir()):
        if path.is_file() and path.name != "EasyJ2meSans.ttf":
            shutil.copy2(path, stage_root / "assets" / "fonts" / path.name)
    for note in ("FreeJ2ME-GPL-3.0.txt", "Java-Runtime-LICENSE.txt", "Java-Runtime-ASSEMBLY-EXCEPTION.txt",
                 "Fonts-NOTICE.txt", "Atkinson-OFL.txt", "Noto-OFL.txt"):
        src_note = ROOT / "licenses" / note
        if src_note.is_file():
            shutil.copy2(src_note, stage_root / "licenses" / note)
    # The whole app is read-only for the runner, so the J2ME library and the UI
    # font travel with it; the data root is created beside its save folder.
    (stage_root / "apps" / "j2me").mkdir(parents=True, exist_ok=True)
    shutil.copy2(sample_jar, stage_root / "apps" / "j2me" / "BeanSaga.jar")
    shutil.copy2(ROOT / "assets" / "fonts" / "EasyJ2meSans.ttf", stage_root / "assets" / "fonts" / "EasyJ2meSans.ttf")

    payload_dir = BUILD / "payload-tree"
    if payload_dir.exists():
        shutil.rmtree(payload_dir)
    payload_dir.mkdir(parents=True)
    shutil.copy2(host_jar, payload_dir / "easyj2me-host.jar")
    shutil.copy2(api_jar, payload_dir / "j2me-cli.jar")
    payload = stage_root / package["payload"]
    build_payload(payload_dir, payload)

    manifest = build_manifest(spec, package, version)
    (stage_root / "manifest.json").write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8", newline="\n")
    write_checksums(stage_root)

    DIST.mkdir(exist_ok=True)
    output = DIST / f"{spec['id']}-{version}-{TARGET}-{package['tier']}.gzl"
    files = sorted(p for p in stage_root.rglob("*") if p.is_file())
    with zipfile.ZipFile(output, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9, allowZip64=False) as archive:
        for path in files:
            rel = path.relative_to(stage_root).as_posix()
            info = zipfile.ZipInfo(rel, date_time=(1980, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.create_system = 3
            executable = rel == ENTRY
            info.external_attr = (0o100755 if executable else 0o100644) << 16
            info.flag_bits |= 0x800
            archive.writestr(info, path.read_bytes(), compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
    print(f"package: {output} ({output.stat().st_size} bytes)")
    return 0


def main() -> int:
    if len(sys.argv) < 2:
        print("Usage: dev.py test|jars|sample|preview|package|run [args...]", file=sys.stderr)
        return 2
    command = sys.argv[1]
    args = sys.argv[2:]
    if command == "test":
        return test_command()
    if command == "jars":
        build_host_jar()
        build_api_jar()
        return 0
    if command == "sample":
        build_sample()
        return 0
    if command == "preview":
        compile_preview()
        return 0
    if command == "package":
        return package_command(args)
    if command == "run":
        if args and args[0] == "--":
            args = args[1:]
        exe = compile_preview()
        return subprocess.run([str(exe), *args], cwd=str(exe.parent)).returncode
    print(f"unknown command: {command}", file=sys.stderr)
    return 2


if __name__ == "__main__":
    raise SystemExit(main())

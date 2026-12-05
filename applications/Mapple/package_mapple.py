#!/usr/bin/env python3
"""
Package a built Mapple executable with the runtime files needed to run it.

Layouts:
  Linux/Windows (portable directory):
    <output>/
      Mapple(.exe)
      lib/                 (Linux: Easy3D + bundled third-party deps)
      resources/           (fonts/colormaps/textures/icons; shaders for OpenGL)

  macOS (.app bundle):
    <output>.app/          (or <output>/ when --output already ends with .app)
      Contents/
        Info.plist
        MacOS/
          Mapple
          lib/             (Easy3D + bundled third-party deps)
          resources/

System/driver libraries are intentionally not bundled (e.g. glibc/libstdc++,
OpenGL/X11/Wayland/Vulkan loader on Linux; system frameworks on macOS; Windows
system runtimes).

Usage examples:
  python3 /Users/lnan/.copilot/repos/Easy3D/applications/Mapple/package_mapple.py \
	--build-dir /Users/lnan/.copilot/repos/Easy3D/cmake-build-release \
	--resources /Users/lnan/.copilot/repos/Easy3D/resources \
	--output /tmp/Mapple-vk.app --backend vulkan
  python3 /Users/lnan/.copilot/repos/Easy3D/applications/Mapple/package_mapple.py \
	--build-dir /Users/lnan/.copilot/repos/Easy3D/cmake-build-relwithdebinfo \
	--resources /Users/lnan/.copilot/repos/Easy3D/resources \
	--output /tmp/Mapple-gl.app --backend opengl
"""
from __future__ import annotations

import argparse
import os
import platform
import plistlib
import re
import shutil
import subprocess
from pathlib import Path


LINUX_SKIP_PREFIXES = (
    "ld-linux", "libc.so", "libm.so", "libdl.so", "libpthread.so", "librt.so",
    "libstdc++.so", "libgcc_s.so", "libGL.so", "libGLX", "libGLdispatch",
    "libEGL", "libOpenGL", "libdrm", "libX11", "libXau", "libXdmcp", "libXext",
    "libXrandr", "libXinerama", "libXcursor", "libXi", "libXfixes", "libXrender",
    "libxcb", "libxkbcommon", "libwayland", "libdbus", "libsystemd", "libgpg-error",
    "libvulkan",
)
LINUX_SKIP_PATH_PREFIXES = ("/lib/", "/lib64/", "/usr/lib/", "/usr/lib64/")


def run(cmd: list[str], *, check: bool = True) -> subprocess.CompletedProcess[str]:
    return subprocess.run(cmd, text=True, capture_output=True, check=check)


def copy_tree(src: Path, dst: Path) -> None:
    if dst.exists():
        shutil.rmtree(dst)
    shutil.copytree(src, dst)


def copy_file(src: Path, dst: Path) -> None:
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dst)


def linux_bundle(exe: Path, lib_dir: Path) -> None:
    def should_skip(dep: str) -> bool:
        base = os.path.basename(dep)
        return dep.startswith(LINUX_SKIP_PATH_PREFIXES) and base.startswith(LINUX_SKIP_PREFIXES)

    seen: set[str] = set()
    queue: list[Path] = [exe] + sorted(lib_dir.glob("libeasy3d_*.so*"))
    while queue:
        current = queue.pop(0)
        if not current.exists() or not current.is_file():
            continue
        res = run(["ldd", str(current)], check=False)
        for line in res.stdout.splitlines():
            if "=>" not in line:
                continue
            dep = line.split("=>", 1)[1].strip().split(" ", 1)[0].strip()
            if not dep or dep == "not" or not dep.startswith("/"):
                continue
            base = os.path.basename(dep)
            if base in seen or should_skip(dep):
                continue
            seen.add(base)
            target = lib_dir / base
            if not target.exists():
                try:
                    shutil.copy2(dep, target, follow_symlinks=True)
                    target.chmod(target.stat().st_mode | 0o755)
                    queue.append(target)
                except Exception as e:
                    print(f"warning: could not copy {dep}: {e}")
    run(["patchelf", "--set-rpath", "$ORIGIN/lib", str(exe)], check=False)
    for lib in lib_dir.glob("*.so*"):
        if lib.is_file():
            run(["patchelf", "--set-rpath", "$ORIGIN", str(lib)], check=False)


def macos_bundle(exe: Path, lib_dir: Path) -> None:
    def otool_deps(path: Path) -> list[str]:
        res = run(["otool", "-L", str(path)], check=False)
        deps = []
        for line in res.stdout.splitlines()[1:]:
            line = line.strip()
            if not line:
                continue
            dep = line.split(" ", 1)[0].strip()
            if not dep or dep == str(path) or os.path.basename(dep) == path.name:
                continue
            if dep.startswith(("/usr/lib/", "/System/")):
                continue
            if dep.startswith(("@rpath/", "@executable_path/", "@loader_path/")):
                continue
            deps.append(dep)
        return deps

    def install_name_tool(*args: str) -> None:
        run(["install_name_tool", *args], check=False)

    def codesign(path: Path) -> None:
        run(["codesign", "--force", "--sign", "-", str(path)], check=False)

    seen: set[str] = set()
    queue: list[Path] = [exe] + [p for p in lib_dir.glob("libeasy3d_*.dylib") if p.is_file()]
    processed: set[Path] = set()
    while queue:
        current = queue.pop(0)
        if current in processed or not current.is_file():
            continue
        processed.add(current)
        for dep in otool_deps(current):
            base = os.path.basename(dep)
            target = lib_dir / base
            if base not in seen and not target.exists():
                if os.path.isfile(dep):
                    shutil.copy2(dep, target, follow_symlinks=True)
                    target.chmod(target.stat().st_mode | 0o755)
                    install_name_tool("-id", f"@rpath/{base}", str(target))
                    codesign(target)
                    queue.append(target)
                else:
                    print(f"warning: dependency not found: {dep}")
            seen.add(base)
            if target.exists():
                install_name_tool("-change", dep, f"@rpath/{base}", str(current))

    install_name_tool("-add_rpath", "@executable_path/lib", str(exe))
    # Re-sign Mach-O binaries after install_name_tool edits.
    for path in sorted(lib_dir.glob("*.dylib")):
        if path.is_file():
            codesign(path)
    codesign(exe)


def windows_bundle(exe: Path, output_dir: Path, extra_dll_dirs: list[Path]) -> None:
    # Copy DLLs next to the executable (Windows searches exe dir first).
    exe_dir = exe.parent
    for dll in exe_dir.glob("*.dll"):
        copy_file(dll, output_dir / dll.name)
    for d in extra_dll_dirs:
        if not d.is_dir():
            continue
        for dll in d.glob("*.dll"):
            dest = output_dir / dll.name
            if not dest.exists():
                copy_file(dll, dest)


def easy3d_version(repo_root: Path) -> str:
    """Read Easy3D version from CMakeLists.txt (single source of truth)."""
    cmake = repo_root / "CMakeLists.txt"
    if cmake.is_file():
        text = cmake.read_text(encoding="utf-8", errors="ignore")
        major = re.search(r"set\(Easy3D_VERSION_MAJOR\s+(\d+)\)", text)
        minor = re.search(r"set\(Easy3D_VERSION_MINOR\s+(\d+)\)", text)
        patch = re.search(r"set\(Easy3D_VERSION_PATCH\s+(\d+)\)", text)
        if major and minor and patch:
            return f"{major.group(1)}.{minor.group(1)}.{patch.group(1)}"
    # Fallback to version.h if CMakeLists layout changes.
    version_h = repo_root / "easy3d" / "util" / "version.h"
    if version_h.is_file():
        text = version_h.read_text(encoding="utf-8", errors="ignore")
        m = re.search(r"EASY3D_VERSION_NR\s+(\d+)", text)
        if m:
            nr = int(m.group(1))  # 10MMmmPP
            major = (nr // 100000) % 100
            minor = (nr // 1000) % 100
            patch = nr % 1000
            return f"{major}.{minor}.{patch}"
    return "0.0.0"


def write_macos_info_plist(path: Path, *, app_name: str, executable: str, version: str) -> None:
    plist = {
        "CFBundleDevelopmentRegion": "en",
        "CFBundleDisplayName": app_name,
        "CFBundleExecutable": executable,
        "CFBundleIdentifier": f"org.easy3d.{app_name.lower().replace('-', '').replace('_', '')}",
        "CFBundleInfoDictionaryVersion": "6.0",
        "CFBundleName": app_name,
        "CFBundlePackageType": "APPL",
        "CFBundleShortVersionString": version,
        "CFBundleVersion": version,
        "LSMinimumSystemVersion": "13.0",
        "NSHighResolutionCapable": True,
    }
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("wb") as f:
        plistlib.dump(plist, f)


def stage(args: argparse.Namespace) -> Path:
    backend = args.backend.lower()
    if backend not in {"opengl", "vulkan"}:
        raise SystemExit(f"unsupported backend: {args.backend}")

    resources = Path(args.resources).resolve()
    output = Path(args.output).resolve()
    system = platform.system()
    script_dir = Path(__file__).resolve().parent
    repo_root = script_dir.parent.parent
    version = easy3d_version(repo_root)

    # On macOS, produce a .app bundle by default.
    if system == "Darwin" and output.suffix != ".app":
        output = output.with_name(output.name + ".app")

    if output.exists():
        shutil.rmtree(output)

    if args.exe:
        exe_src = Path(args.exe).resolve()
    else:
        build_dir = Path(args.build_dir).resolve()
        if system == "Windows":
            exe_src = build_dir / "bin" / (args.config or "Release") / "Mapple.exe"
        else:
            exe_src = build_dir / "bin" / "Mapple"
    if not exe_src.is_file():
        raise SystemExit(f"Mapple executable not found: {exe_src}")

    if system == "Darwin":
        contents = output / "Contents"
        macos_dir = contents / "MacOS"
        # Place resources next to the executable, where easy3d::resource::directory()
        # looks first (and within the .app bundle). Avoid symlinks so zip artifacts
        # remain runnable.
        resources_dst = macos_dir / "resources"
        lib_dir = macos_dir / "lib"
        macos_dir.mkdir(parents=True, exist_ok=True)
        resources_dst.mkdir(parents=True, exist_ok=True)
        exe_dst = macos_dir / exe_src.name
        copy_file(exe_src, exe_dst)
        write_macos_info_plist(contents / "Info.plist", app_name=output.stem, executable=exe_src.name, version=version)
    else:
        output.mkdir(parents=True, exist_ok=True)
        resources_dst = output / "resources"
        resources_dst.mkdir(parents=True, exist_ok=True)
        exe_dst = output / exe_src.name
        copy_file(exe_src, exe_dst)
        lib_dir = output / "lib"

    exe_dst.chmod(exe_dst.stat().st_mode | 0o755)

    # Resources required by easy3d::resource::initialize()/directory().
    for name in ("fonts", "colormaps", "textures", "icons"):
        src = resources / name
        if not src.is_dir():
            raise SystemExit(f"required resource directory missing: {src}")
        copy_tree(src, resources_dst / name)
    if backend == "opengl":
        shaders = resources / "shaders"
        if not shaders.is_dir():
            raise SystemExit(f"OpenGL backend requires shaders: {shaders}")
        copy_tree(shaders, resources_dst / "shaders")

    if system == "Windows":
        windows_bundle(exe_dst, output, [Path(p) for p in (args.extra_dll_dir or [])])
    elif system == "Darwin":
        lib_dir.mkdir(exist_ok=True)
        easy3d_lib_dir = Path(args.easy3d_lib_dir).resolve() if args.easy3d_lib_dir else exe_src.parent.parent / "lib"
        for lib in sorted(easy3d_lib_dir.glob("libeasy3d_*.dylib")):
            if lib.is_file():
                copy_file(lib, lib_dir / lib.name)
        macos_bundle(exe_dst, lib_dir)
    elif system == "Linux":
        lib_dir.mkdir(exist_ok=True)
        easy3d_lib_dir = Path(args.easy3d_lib_dir).resolve() if args.easy3d_lib_dir else exe_src.parent.parent / "lib"
        for lib in sorted(easy3d_lib_dir.glob("libeasy3d_*.so*")):
            if lib.is_file() or lib.is_symlink():
                dest = lib_dir / lib.name
                shutil.copy2(lib, dest, follow_symlinks=False)
        linux_bundle(exe_dst, lib_dir)
    else:
        raise SystemExit(f"unsupported platform: {system}")

    print(f"Packaged Mapple ({backend}) to: {output}")
    return output


def main() -> None:
    parser = argparse.ArgumentParser(description="Package Mapple with runtime dependencies and resources.")
    parser.add_argument("--build-dir", help="CMake build directory (contains bin/ and lib/).")
    parser.add_argument("--exe", help="Path to the built Mapple executable (overrides --build-dir).")
    parser.add_argument("--easy3d-lib-dir", help="Directory containing built libeasy3d_* libraries.")
    parser.add_argument("--resources", required=True, help="Path to Easy3D resources directory.")
    parser.add_argument("--output", required=True, help="Output directory (.app on macOS by default).")
    parser.add_argument("--backend", required=True, choices=["opengl", "vulkan"], help="Graphics backend.")
    parser.add_argument("--config", default="Release", help="Windows build config (default: Release).")
    parser.add_argument("--extra-dll-dir", action="append", default=[], help="Additional Windows DLL directory (repeatable).")
    args = parser.parse_args()
    if not args.exe and not args.build_dir:
        parser.error("either --exe or --build-dir is required")
    stage(args)


if __name__ == "__main__":
    main()

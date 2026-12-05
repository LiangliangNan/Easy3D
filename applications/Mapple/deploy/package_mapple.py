#!/usr/bin/env python3
"""
Package a built Mapple executable with the runtime files it needs to run.

Layouts:
  Linux/Windows (portable directory):
    <output>/
      Mapple(.exe)
      icons/               (toolbar and menu PNGs drawn by the overlay)
      lib/                 (Linux only: Easy3D + bundled third-party libraries)
      *.dll                (Windows: next to the executable, where Windows looks first)
      resources/           (fonts/colormaps/textures; shaders for OpenGL)

  macOS (.app bundle, plus a .dmg when --dmg is given):
    <output>.app/          (or <output>/ when --output already ends with .app)
      Contents/
        Info.plist
        Resources/
          Mapple.icns       (window icon; Windows gets the same one from the .exe)
          icons/            (toolbar and menu PNGs drawn by the overlay)
        MacOS/
          Mapple
          lib/             (Easy3D + bundled third-party libraries)
          resources/       (fonts/colormaps/textures; shaders for OpenGL)
    <output>.dmg           (volume with the .app and an /Applications link, so the
                            app installs by dragging it onto that link)

Only what Mapple actually loads is bundled. On Windows the PE import graph is
walked from Mapple.exe and the reachable DLLs are taken from the build and
conda directories, so the C runtime redistributables and the real third-party
libraries are copied while OS components (anything resolved from
%SystemRoot%\\System32, e.g. ucrtbase.dll) and the api-ms-win-*/ext-ms-*
API sets are left to Windows. On macOS and Linux the equivalent walk uses
otool/ldd. System and driver libraries are never bundled: glibc/libstdc++,
OpenGL/X11/Wayland/XCB and the Vulkan loader on Linux, system frameworks on
macOS, GPU drivers on Windows.

{examples}
"""
from __future__ import annotations

import argparse
import os
import platform
import plistlib
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path


EXAMPLES = """Usage examples (run from the repository root; the platform is detected
from the host, so each command is only valid on the platform it names):

  # macOS, Vulkan backend: Mapple.app plus a drag-to-install .dmg
  python3 applications/Mapple/deploy/package_mapple.py \\
      --build-dir build-vulkan --resources resources \\
      --output dist/Mapple-vk-macos --backend vulkan --dmg

  # macOS, OpenGL backend: Mapple.app plus a drag-to-install .dmg
  python3 applications/Mapple/deploy/package_mapple.py \\
      --build-dir build-opengl --resources resources \\
      --output dist/Mapple-gl-macos --backend opengl --dmg

  # Linux, Vulkan backend: portable directory with lib/ and resources/
  python3 applications/Mapple/deploy/package_mapple.py \\
      --build-dir build-vulkan --resources resources \\
      --output dist/Mapple-vk-linux --backend vulkan

  # Linux, OpenGL backend: portable directory with lib/ and resources/
  python3 applications/Mapple/deploy/package_mapple.py \\
      --build-dir build-opengl --resources resources \\
      --output dist/Mapple-gl-linux --backend opengl

  # Windows, Vulkan backend: run from a "Developer Command Prompt" (or conda)
  # shell so the third-party DLLs can be found; build-vulkan is a Visual Studio
  # tree, hence --config.
  python applications/Mapple/deploy/package_mapple.py --build-dir build-vulkan --config Release --resources resources --output dist/Mapple-vk-windows --backend vulkan --extra-dll-dir "%CONDA_PREFIX%\\Library\\bin"

  # Windows, OpenGL backend
  python applications/Mapple/deploy/package_mapple.py --build-dir build-opengl --config Release --resources resources --output dist/Mapple-gl-windows --backend opengl --extra-dll-dir "%CONDA_PREFIX%\\Library\\bin"

Notes:
  * --dmg only applies to macOS; elsewhere it is ignored with a warning.
  * --extra-dll-dir may be repeated; on Windows the build output directory is
    always searched first, so the Easy3D DLLs are found without it.
  * --exe packages an already-built Mapple and overrides --build-dir.
"""

# The module docstring and ``--help`` share one copy of the examples.
__doc__ = (__doc__ or "").replace("{examples}", EXAMPLES)


LINUX_SKIP_PREFIXES = (
    "ld-linux", "libc.so", "libm.so", "libdl.so", "libpthread.so", "librt.so",
    "libstdc++.so", "libgcc_s.so", "libGL.so", "libGLX", "libGLdispatch",
    "libEGL", "libOpenGL", "libdrm", "libX11", "libXau", "libXdmcp", "libXext",
    "libXrandr", "libXinerama", "libXcursor", "libXi", "libXfixes", "libXrender",
    "libxcb", "libxkbcommon", "libwayland", "libdbus", "libsystemd", "libgpg-error",
    "libvulkan",
)
LINUX_SKIP_PATH_PREFIXES = ("/lib/", "/lib64/", "/usr/lib/", "/usr/lib64/")

# Windows component DLLs are provided by every supported Windows version, so
# they are never bundled even when a conda/build directory happens to carry a
# copy (conda ships ucrtbase.dll and the api-ms-win-* / ext-ms-* API sets,
# which must not shadow the ones the OS supplies).
WINDOWS_OS_DLL_PREFIXES = ("api-ms-win-", "ext-ms-")
WINDOWS_OS_DLLS = frozenset({
    "advapi32.dll", "bcrypt.dll", "bcryptprimitives.dll", "cfgmgr32.dll",
    "comctl32.dll", "comdlg32.dll", "crypt32.dll", "cryptbase.dll", "d3d11.dll",
    "d3d12.dll", "d3dcompiler_47.dll", "dbghelp.dll", "devobj.dll", "dnsapi.dll",
    "dwmapi.dll", "dwrite.dll", "dxgi.dll", "dxva2.dll", "gdi32.dll", "gdi32full.dll",
    "glu32.dll", "hid.dll", "imm32.dll", "iphlpapi.dll", "kernel32.dll",
    "kernelbase.dll", "mf.dll", "mfplat.dll", "mfreadwrite.dll", "msimg32.dll",
    "msvcrt.dll", "netapi32.dll", "ntdll.dll", "ole32.dll", "oleaut32.dll",
    "opengl32.dll", "powrprof.dll", "propsys.dll", "psapi.dll", "rpcrt4.dll",
    "secur32.dll", "setupapi.dll", "shcore.dll", "shell32.dll", "shlwapi.dll",
    "sspicli.dll", "ucrtbase.dll", "user32.dll", "userenv.dll", "usp10.dll",
    "uxtheme.dll", "version.dll", "vulkan-1.dll", "winhttp.dll", "wininet.dll",
    "winmm.dll", "wldap32.dll", "ws2_32.dll", "wtsapi32.dll",
})


def run(cmd: list[str], *, check: bool = True) -> subprocess.CompletedProcess[str]:
    return subprocess.run(cmd, text=True, capture_output=True, check=check)


def copy_tree(src: Path, dst: Path) -> None:
    if dst.exists():
        shutil.rmtree(dst)
    shutil.copytree(src, dst)


def copy_file(src: Path, dst: Path) -> None:
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dst, follow_symlinks=True)


def human_size(num_bytes: int) -> str:
    return f"{num_bytes / (1024 * 1024):.1f} MiB"


def report_bundle(names: tuple[str, str], files: dict[str, Path], tail: str) -> None:
    """Print how much was bundled; *names* is (singular, plural), *tail* the exclusions."""
    total = sum(path.lstat().st_size for path in files.values())
    print(f"Bundled {len(files)} {names[0] if len(files) == 1 else names[1]} "
          f"({human_size(total)}); {tail}.")


def require_resolved(problems: dict[str, set[str]], *, hint: str = "") -> None:
    """Report missing libraries by name; every dependency is linked in statically."""
    if problems:
        raise SystemExit(
            "missing libraries, the packaged app could not start:\n  "
            + "\n  ".join(
                f"{name} (needed by {', '.join(sorted(importers))})"
                for name, importers in sorted(problems.items())
            )
            + hint
        )


def linux_bundle(exe: Path, lib_dir: Path, search_dirs: list[Path]) -> None:
    """Copy the Easy3D and non-system libraries reachable from *exe* via ldd."""
    # The versioned names are symlinked (.so -> .so.3 -> .so.3.0.0); copying the
    # links as links keeps that chain, and the libraries are walked once.
    for directory in search_dirs:
        easy3d_libs = sorted(directory.glob("libeasy3d_*.so*"))
        if easy3d_libs:
            for lib in easy3d_libs:
                shutil.copy2(lib, lib_dir / lib.name, follow_symlinks=False)
            break

    def should_skip(dep: str) -> bool:
        base = os.path.basename(dep)
        return dep.startswith(LINUX_SKIP_PATH_PREFIXES) and base.startswith(LINUX_SKIP_PREFIXES)

    bundled = {
        lib.name: lib for lib in lib_dir.glob("libeasy3d_*.so*") if not lib.is_symlink()
    }
    seen: set[str] = set(bundled)
    unresolved: dict[str, set[str]] = {}
    queue: list[Path] = [exe] + list(bundled.values())
    while queue:
        current = queue.pop(0)
        if not current.is_file():
            continue
        for line in run(["ldd", str(current)], check=False).stdout.splitlines():
            if "=>" not in line:
                continue
            name, _, fields = line.partition("=>")
            fields = fields.strip()
            if fields.startswith("not found"):
                unresolved.setdefault(name.strip(), set()).add(current.name)
                continue
            dep = fields.split(" ", 1)[0].strip()
            if not dep.startswith("/") or should_skip(dep):
                continue
            base = os.path.basename(dep)
            if base in seen:
                continue
            seen.add(base)
            target = lib_dir / base
            if not target.exists():
                copy_file(Path(dep), target)
                bundled[base] = target
            queue.append(target)

    if shutil.which("patchelf") is None:
        raise SystemExit(
            "patchelf is required to set $ORIGIN rpaths on the executable and the "
            "bundled libraries (install it with `sudo apt-get install patchelf`)."
        )
    rewrites = [("$ORIGIN/lib", exe)] + [
        ("$ORIGIN", lib)
        for lib in sorted(lib_dir.glob("*.so*"))
        if lib.is_file() and not lib.is_symlink()
    ]
    for rpath, target in rewrites:
        res = run(["patchelf", "--set-rpath", rpath, str(target)], check=False)
        if res.returncode != 0:
            raise SystemExit(f"patchelf failed on {target}: {res.stderr.strip()}")

    report_bundle(("library", "libraries"), bundled, "the rest are system libraries")
    require_resolved(unresolved)


def macos_bundle(exe: Path, lib_dir: Path, search_dirs: list[Path]) -> None:
    """Copy the non-system dylibs reachable from *exe* via otool, rewriting paths."""

    def otool_deps(path: Path) -> list[str]:
        deps = []
        for line in run(["otool", "-L", str(path)], check=False).stdout.splitlines()[1:]:
            dep = line.strip().split(" ", 1)[0].strip()
            if not dep or dep == str(path) or os.path.basename(dep) == path.name:
                continue
            if dep.startswith(("/usr/lib/", "/System/")):
                continue
            deps.append(dep)
        return deps

    def resolve(dep: str) -> Path | None:
        """Locate *dep*: @rpath/@loader_path names come from the build tree on first use."""
        if dep.startswith(("@rpath/", "@loader_path/", "@executable_path/")):
            for directory in (lib_dir, *search_dirs):
                candidate = directory / os.path.basename(dep)
                if candidate.exists():
                    return candidate
            return None
        path = Path(dep)
        return path if path.is_file() else None

    def install_name_tool(*args: str) -> None:
        run(["install_name_tool", *args], check=False)

    def codesign(path: Path) -> None:
        """Ad-hoc sign one Mach-O file.

        codesign treats the executable of an .app bundle as the bundle itself and
        refuses to sign it alone ("code object is not signed at all. In
        subcomponent: .../Contents/MacOS/resources/fonts/en_Earth-Normal.ttf")
        because Mapple's Easy3D resources sit in Contents/MacOS, where the app looks
        for them at runtime. Signing an identical copy outside the bundle signs the same bytes
        without sealing a bundle around the resources; the dylibs in
        Contents/MacOS/lib are signed in place.
        """
        with tempfile.TemporaryDirectory(prefix="mapple-codesign-") as tmp:
            target = path
            if path == exe:
                target = Path(tmp) / path.name
                shutil.copy2(path, target)
            res = run(["codesign", "--force", "--sign", "-", str(target)], check=False)
            if res.returncode != 0:
                raise SystemExit(f"failed to ad-hoc sign {path.name}: {res.stderr.strip()}")
            if target != path:
                shutil.copy2(target, path)

    bundled: dict[str, Path] = {}
    unresolved: dict[str, set[str]] = {}
    processed: set[Path] = set()
    queue: list[Path] = [exe]
    while queue:
        current = queue.pop(0)
        if current in processed or not current.is_file():
            continue
        processed.add(current)
        for dep in otool_deps(current):
            base = os.path.basename(dep)
            if base not in bundled:
                source = resolve(dep)
                if source is None:
                    unresolved.setdefault(base, set()).add(current.name)
                    continue
                target = lib_dir / base
                copy_file(source, target)
                target.chmod(target.stat().st_mode | 0o755)
                install_name_tool("-id", f"@rpath/{base}", str(target))
                bundled[base] = target
                queue.append(target)
            if dep != f"@rpath/{base}":
                install_name_tool("-change", dep, f"@rpath/{base}", str(current))

    # Bundled dylibs resolve each other through @rpath: the executable points at
    # Contents/MacOS/lib, and each dylib can also resolve siblings next to itself.
    install_name_tool("-add_rpath", "@executable_path/lib", str(exe))
    for lib in bundled.values():
        install_name_tool("-add_rpath", "@loader_path", str(lib))
    # Re-sign Mach-O binaries after the install_name_tool edits.
    for lib in bundled.values():
        codesign(lib)
    codesign(exe)

    report_bundle(("library", "libraries"), bundled, "the rest are system frameworks")
    require_resolved(unresolved)


def pe_imports(path: Path) -> list[str]:
    """Return the DLL names imported by a PE (Windows) executable or DLL.

    This is a small, dependency-free PE parser so packaging does not require
    dumpbin/objdump to be installed (the script also runs on Linux/macOS when
    inspecting Windows build outputs).
    """
    try:
        data = path.read_bytes()
    except OSError:
        return []
    if len(data) < 0x40 or data[:2] != b"MZ":
        return []
    e_lfanew = struct.unpack_from("<I", data, 0x3C)[0]
    if data[e_lfanew:e_lfanew + 4] != b"PE\0\0":
        return []
    coff = e_lfanew + 4
    number_of_sections = struct.unpack_from("<H", data, coff + 2)[0]
    size_of_optional_header = struct.unpack_from("<H", data, coff + 16)[0]
    optional = coff + 20
    magic = struct.unpack_from("<H", data, optional)[0]
    if magic == 0x20B:      # PE32+
        data_dir_off = optional + 112
        num_dirs_off = optional + 108
    elif magic == 0x10B:    # PE32
        data_dir_off = optional + 96
        num_dirs_off = optional + 92
    else:
        return []
    if struct.unpack_from("<I", data, num_dirs_off)[0] < 2:
        return []
    import_rva, _ = struct.unpack_from("<II", data, data_dir_off + 8)
    if import_rva == 0:
        return []

    sections = []
    sections_off = optional + size_of_optional_header
    for i in range(number_of_sections):
        s = sections_off + i * 40
        vsize, vaddr, rawsize, rawptr = struct.unpack_from("<IIII", data, s + 8)
        sections.append((vaddr, max(vsize, rawsize), rawptr))

    def rva_to_offset(rva: int) -> int | None:
        for vaddr, size, rawptr in sections:
            if vaddr <= rva < vaddr + size:
                return rva - vaddr + rawptr
        return None

    offset = rva_to_offset(import_rva)
    if offset is None:
        return []

    deps = []
    while offset + 20 <= len(data):
        if data[offset:offset + 20] == b"\0" * 20:   # null descriptor terminates the table
            break
        name_rva = struct.unpack_from("<I", data, offset + 12)[0]
        if name_rva:
            name_offset = rva_to_offset(name_rva)
            if name_offset is not None:
                end = data.find(b"\0", name_offset)
                if end != -1:
                    name = data[name_offset:end].decode("ascii", "ignore")
                    if name:
                        deps.append(name)
        offset += 20
    return deps


def windows_bundle(exe: Path, output_dir: Path, search_dirs: list[Path], own_dlls: list[Path]) -> None:
    """Copy only the non-system DLLs reachable from *exe*.

    Copying every DLL from a conda ``Library/bin`` directory ships ~750 MB of
    MKL/ICU/GTK/Boost libraries Mapple never loads. Instead the DLLs that sit
    next to Mapple.exe are taken as they are, and their PE import graph is
    walked: an imported DLL is bundled when it is found in the build or conda
    directories, and left to Windows when it is a known OS component or is only
    found in %SystemRoot%\\System32.
    """
    search_dirs = [d for d in search_dirs if d.is_dir()]
    system32 = Path(os.environ.get("SystemRoot", r"C:\Windows")) / "System32"

    cache: dict[Path, dict[str, Path]] = {}

    def index(directory: Path) -> dict[str, Path]:
        cached = cache.get(directory)
        if cached is None:
            cached = {}
            try:
                for entry in directory.iterdir():
                    if entry.is_file():
                        cached.setdefault(entry.name.lower(), entry)
            except OSError:
                pass
            cache[directory] = cached
        return cached

    def find(name: str) -> Path | None:
        for directory in (*search_dirs, system32):
            found = index(directory).get(name)
            if found is not None:
                return found
        return None

    # The build's own DLLs (Easy3D and friends) live next to Mapple.exe and are
    # needed no matter what the import table says, so they always travel along.
    bundled: dict[str, Path] = {}
    for dll in own_dlls:
        destination = output_dir / dll.name
        if not destination.exists():
            copy_file(dll, destination)
        bundled[dll.name.lower()] = destination

    os_provided: set[str] = set()
    unresolved: dict[str, set[str]] = {}      # dll name -> importers
    queue: list[Path] = [exe] + list(bundled.values())
    processed: set[Path] = set()
    while queue:
        current = queue.pop(0)
        if current in processed or not current.is_file():
            continue
        processed.add(current)
        for dep in pe_imports(current):
            name = dep.lower()
            if name in bundled or name in os_provided or name in unresolved:
                continue
            if name.startswith(WINDOWS_OS_DLL_PREFIXES) or name in WINDOWS_OS_DLLS:
                os_provided.add(name)
                continue
            source = find(name)
            if source is None:
                unresolved.setdefault(name, set()).add(current.name)
                continue
            if source.parent == system32:
                os_provided.add(name)
                continue
            destination = output_dir / source.name
            if not destination.exists():
                copy_file(source, destination)
            bundled[name] = destination
            queue.append(destination)

    report_bundle(("DLL", "DLLs"), bundled, f"{len(os_provided)} were left to Windows")
    require_resolved(
        unresolved,
        hint=(
            "\nsearched: " + ", ".join(str(d) for d in (*search_dirs, system32))
            + "\npass the directory that contains them with --extra-dll-dir."
        ),
    )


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
    # Fallback to version.h if the CMakeLists layout changes.
    version_h = repo_root / "easy3d" / "util" / "version.h"
    if version_h.is_file():
        m = re.search(
            r"EASY3D_VERSION_NR\s+(\d+)",
            version_h.read_text(encoding="utf-8", errors="ignore"),
        )
        if m:
            nr = int(m.group(1))  # 10MMmmPP
            return f"{(nr // 100000) % 100}.{(nr // 1000) % 100}.{nr % 1000}"
    return "0.0.0"


def write_macos_info_plist(path: Path, *, app_name: str, executable: str, version: str) -> None:
    plist = {
        "CFBundleDevelopmentRegion": "en",
        "CFBundleDisplayName": app_name,
        "CFBundleExecutable": executable,
        "CFBundleIconFile": "Mapple.icns",
        "CFBundleIdentifier": f"org.easy3d.{app_name.lower().replace('-', '').replace('_', '')}",
        "CFBundleInfoDictionaryVersion": "6.0",
        "CFBundleName": app_name,
        "CFBundlePackageType": "APPL",
        "CFBundleShortVersionString": version,
        "CFBundleVersion": version,
        "LSMinimumSystemVersion": "13.0",
        "NSHighResolutionCapable": True,
    }
    with path.open("wb") as f:
        plistlib.dump(plist, f)


def create_dmg(app: Path, dmg_path: Path) -> None:
    """Create a compressed .dmg holding *app* and a link to /Applications.

    The link turns the mounted volume into a drag-and-drop installer; without it
    the only copy on the volume is the one inside the read-only image.
    """
    with tempfile.TemporaryDirectory(prefix="mapple-dmg-") as tmp:
        staging = Path(tmp)
        shutil.copytree(app, staging / app.name, symlinks=True)
        (staging / "Applications").symlink_to("/Applications")
        if dmg_path.exists():
            dmg_path.unlink()
        res = run([
            "hdiutil", "create",
            "-volname", app.stem,
            "-srcfolder", str(staging),
            "-ov",
            "-format", "UDZO",
            str(dmg_path),
        ], check=False)
    if res.returncode != 0:
        raise SystemExit(f"failed to create DMG {dmg_path}: {res.stderr.strip()}")
    print(f"Created DMG: {dmg_path} ({human_size(dmg_path.stat().st_size)})")


def build_layout_dirs(exe_src: Path, config: str) -> list[Path]:
    """Directories that hold the libraries of a CMake build tree.

    Single-config generators (Makefiles/Ninja) put everything in bin/ and lib/,
    multi-config generators (Visual Studio) append the configuration name.
    """
    bin_dir = exe_src.parent
    if bin_dir.name == "MacOS" and bin_dir.parent.name == "Contents" and bin_dir.parent.parent.suffix == ".app":
        bin_dir = bin_dir.parent.parent.parent      # .../Mapple.app/Contents/MacOS -> .../bin
    build_root = bin_dir.parent
    candidates = [build_root / "lib" / config, build_root / "lib", bin_dir]
    return [path for path in candidates if path.is_dir()]


def stage(args: argparse.Namespace) -> Path:
    resources = Path(args.resources).resolve()
    output = Path(args.output).resolve()
    system = platform.system()
    app_dir = Path(__file__).resolve().parent.parent   # deploy/ -> applications/Mapple

    # On macOS, produce a .app bundle by default.
    if system == "Darwin" and output.suffix != ".app":
        output = output.with_name(output.name + ".app")
    if output.exists():
        shutil.rmtree(output)

    if args.exe:
        exe_src = Path(args.exe).resolve()
    elif system == "Windows":
        exe_src = Path(args.build_dir).resolve() / "bin" / args.config / "Mapple.exe"
    else:
        bin_dir = Path(args.build_dir).resolve() / "bin"
        exe_src = bin_dir / "Mapple"
        if not exe_src.is_file():
            # A macOS build is an .app bundle (see applications/Mapple/CMakeLists.txt).
            exe_src = bin_dir / "Mapple.app" / "Contents" / "MacOS" / "Mapple"
    if not exe_src.is_file():
        raise SystemExit(f"Mapple executable not found: {exe_src}")

    if system == "Darwin":
        contents = output / "Contents"
        # Resources go next to the executable, where resource::directory() looks
        # first; they stay real directories so a copied .app is still complete.
        exe_dst = contents / "MacOS" / exe_src.name
        resources_dst = contents / "MacOS" / "resources"
        lib_dir = contents / "MacOS" / "lib"
    else:
        exe_dst = output / exe_src.name
        resources_dst = output / "resources"
        lib_dir = output / "lib"          # Linux libraries; Windows DLLs sit next to the exe
    copy_file(exe_src, exe_dst)
    exe_dst.chmod(exe_dst.stat().st_mode | 0o755)
    if system == "Darwin":
        write_macos_info_plist(
            contents / "Info.plist",
            app_name=output.stem,
            executable=exe_src.name,
            version=easy3d_version(app_dir.parent.parent),
        )
        icon = app_dir / "icons" / "Mapple.icns"
        if not icon.is_file():
            raise SystemExit(f"application icon missing: {icon}")
        copy_file(icon, contents / "Resources" / icon.name)

    # Resources required by easy3d::resource::initialize()/directory().
    for name in ("fonts", "colormaps", "textures"):
        src = resources / name
        if not src.is_dir():
            raise SystemExit(f"required resource directory missing: {src}")
        copy_tree(src, resources_dst / name)
    if args.backend == "opengl":
        shaders = resources / "shaders"
        if not shaders.is_dir():
            raise SystemExit(f"OpenGL backend requires shaders: {shaders}")
        copy_tree(shaders, resources_dst / "shaders")

    # Mapple's own icon set: a bundle keeps it in Contents/Resources (the second place
    # ImGuiLayer looks), elsewhere next to the executable (the first place).
    icon_files = sorted((app_dir / "icons").glob("*.png"))
    if not icon_files:
        raise SystemExit(f"application icons missing: {app_dir / 'icons'}")
    icons_dst = output / "Contents" / "Resources" / "icons" if system == "Darwin" else exe_dst.parent / "icons"
    for icon_file in icon_files:
        copy_file(icon_file, icons_dst / icon_file.name)

    if args.easy3d_lib_dir:
        lib_search_dirs = [Path(args.easy3d_lib_dir).resolve()]
    else:
        lib_search_dirs = build_layout_dirs(exe_src, args.config)

    if system == "Windows":
        windows_bundle(
            exe_dst,
            output,
            lib_search_dirs + [Path(p) for p in args.extra_dll_dir],
            sorted(exe_src.parent.glob("*.dll")),
        )
    elif system == "Darwin":
        lib_dir.mkdir(exist_ok=True)
        macos_bundle(exe_dst, lib_dir, lib_search_dirs)
        if args.dmg:
            create_dmg(output, output.with_suffix(".dmg"))
    elif system == "Linux":
        lib_dir.mkdir(exist_ok=True)
        linux_bundle(exe_dst, lib_dir, lib_search_dirs)
    else:
        raise SystemExit(f"unsupported platform: {system}")

    if args.dmg and system != "Darwin":
        print("note: --dmg only applies to macOS; the package is a portable directory here", file=sys.stderr)

    print(f"Packaged Mapple ({args.backend}) to: {output}")
    return output


def main() -> None:
    parser = argparse.ArgumentParser(
        description="Package Mapple with runtime dependencies and resources.",
        epilog=EXAMPLES,
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    parser.add_argument("--build-dir", help="CMake build directory (contains bin/ and lib/).")
    parser.add_argument("--exe", help="Path to the built Mapple executable (overrides --build-dir).")
    parser.add_argument("--easy3d-lib-dir", help="Directory containing built libeasy3d_* libraries.")
    parser.add_argument("--resources", required=True, help="Path to Easy3D resources directory.")
    parser.add_argument("--output", required=True, help="Output directory (.app on macOS by default).")
    parser.add_argument("--backend", required=True, choices=["opengl", "vulkan"], help="Graphics backend.")
    parser.add_argument("--config", default="Release", help="Build configuration (Windows multi-config builds; default: Release).")
    parser.add_argument("--extra-dll-dir", action="append", default=[], help="Additional Windows DLL directory (repeatable).")
    parser.add_argument("--dmg", action="store_true", help="macOS: also create a drag-to-install .dmg containing the .app.")
    args = parser.parse_args()
    if not args.exe and not args.build_dir:
        parser.error("either --exe or --build-dir is required")
    stage(args)


if __name__ == "__main__":
    main()

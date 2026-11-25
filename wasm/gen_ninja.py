#!/usr/bin/env python3
"""
Generate a Ninja build file that compiles toml-f and Lucifer to WebAssembly.

CMakeLists.txt is not used: it is written for gfortran, OpenMP and an installed Bmad.
This script scans the Fortran sources for module dependencies and writes
`wasm/build/build.ninja`. The compiler flags follow CMakeLists.txt.

Usage: `wasm/build.sh`, which calls this and then ninja.
"""

from __future__ import annotations

import argparse
import os
import re
import shlex
import subprocess
from dataclasses import dataclass, field
from pathlib import Path
from typing import Self

ROOT = Path(__file__).resolve().parent.parent
WASM = ROOT / "wasm"

MODULE_RE = re.compile(r"^\s*module\s+(\w+)\s*(?:!.*)?$", re.IGNORECASE | re.MULTILINE)
SUBMODULE_RE = re.compile(
    r"^\s*submodule\s*\(\s*(\w+)(?:\s*:\s*\w+)?\s*\)\s*(\w+)",
    re.IGNORECASE | re.MULTILINE,
)
USE_RE = re.compile(
    r"^\s*(?:!\$\s+)?use\s*(?:,\s*(?:non_)?intrinsic\s*)?(?:::)?\s*(\w+)",
    re.IGNORECASE | re.MULTILINE,
)

# Per-file options, as set_source_files_properties gives them in CMakeLists.txt.
EXTRA_FLAGS = {
    "fel_track_mod.f90": "-O3",
    "fel_field_solve_mod.f90": "-O3 -ffp-contract=off",
}

BMAD_ARCHIVES = ["libbmad.a", "libforest.a", "libsim_utils.a"]
PREFIX_ARCHIVES = [
    "libxrlf03.a",
    "libxrl.a",
    "libfgsl.a",
    "libgsl.a",
    "libgslcblas.a",
    "liblapack95.a",
    "liblapack.a",
    "libblas.a",
    "libfftw3.a",
    "libhdf5_hl_fortran.a",
    "libhdf5_hl_f90cstub.a",
    "libhdf5_fortran.a",
    "libhdf5_f90cstub.a",
    "libhdf5_hl.a",
    "libhdf5.a",
]

LDFLAGS_COMMON = [
    "-sALLOW_MEMORY_GROWTH=1",
    "-sINITIAL_MEMORY=268435456",
    "-sMAXIMUM_MEMORY=4294967296",
    "-sSTACK_SIZE=67108864",
    "-sERROR_ON_UNDEFINED_SYMBOLS=1",
    # Keep function names so that stack traces of a crash are readable.
    "--profiling-funcs",
]
LDFLAGS_NODE = ["-sNODERAWFS=1", "-sENVIRONMENT=node"]
# The WebGPU backend in place of the stub. A wait on the device suspends the WebAssembly
# stack until the browser's promise settles (JSPI), so callMain returns a promise.
LDFLAGS_GPU = ["--use-port=emdawnwebgpu", "-sJSPI=1"]
LDFLAGS_MODULE = [
    "-sMODULARIZE=1",
    "-sEXPORT_ES6=1",
    "-sEXPORT_NAME=createLuciferModule",
    "-sENVIRONMENT=web,worker,node",
    "-sINVOKE_RUN=0",
    "-sEXIT_RUNTIME=0",
    "-sFORCE_FILESYSTEM=1",
    "-sEXPORTED_RUNTIME_METHODS=callMain,FS,HEAPU8,HEAPF64",
]


@dataclass
class Source:
    """
    A source file and what it provides to, and needs from, other Fortran files.

    Attributes
    ----------
    path : Path
        Source file.
    lib : str
        Name of the library the object goes into, or `main` for the program.
    base : Path
        Directory the object's name is taken relative to.
    provides : set[str]
        Modules (lower case) defined by the file.
    uses : set[str]
        Modules (lower case) used by the file, including submodule parents.
    """

    path: Path
    lib: str
    base: Path
    provides: set[str] = field(default_factory=set)
    uses: set[str] = field(default_factory=set)

    @classmethod
    def from_file(cls, path: Path, lib: str) -> Self:
        src = cls(path=path, lib=lib, base=path.parent)
        if path.suffix.lower() != ".f90":
            return src
        text = path.read_text(errors="replace")
        src.provides = {m.group(1).lower() for m in MODULE_RE.finditer(text)}
        src.uses = {m.group(1).lower() for m in USE_RE.finditer(text)}
        for match in SUBMODULE_RE.finditer(text):
            src.uses.add(match.group(1).lower())
        src.uses -= src.provides
        return src

    @property
    def obj(self) -> str:
        rel = self.path.relative_to(self.base).as_posix().replace("/", "__")
        return f"obj/{self.lib}/{rel}.o"


def lucifer_version() -> str:
    """
    The version, as cmake/LuciferVersion.cmake takes it from git.

    Returns
    -------
    str
    """

    def git(*args: str) -> str | None:
        result = subprocess.run(
            ["git", "-C", str(ROOT), *args], capture_output=True, text=True
        )
        return result.stdout.strip() if result.returncode == 0 else None

    described = git("describe", "--tags", "--dirty", "--match", "v[0-9]*")
    if described:
        return described
    described = git("describe", "--always", "--dirty")
    return f"0.0.0-g{described}" if described else "0.0.0-unknown"


def write_version_module(build_dir: Path) -> Path:
    """
    Write the version module from its template, leaving an unchanged one alone.

    Parameters
    ----------
    build_dir : Path
        Directory the Ninja file is written to.

    Returns
    -------
    Path
        The module's source file.
    """
    text = (ROOT / "src" / "fel_version_mod.f90.in").read_text()
    text = text.replace("@LUCIFER_VERSION_STRING@", lucifer_version())
    text = text.replace("@LUCIFER_HOST@", "Emscripten-wasm32")
    path = build_dir / "generated" / "fel_version_mod.f90"
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.read_text() != text:
        path.write_text(text)
    return path


def ninja_escape(path: str | Path) -> str:
    return str(path).replace("$", "$$").replace(" ", "$ ").replace(":", "$:")


def generate(toolchain: Path, bmad_build: Path, tomlf: Path, build_dir: Path) -> str:
    """
    Build the text of the Ninja file.

    Parameters
    ----------
    toolchain : Path
        Directory made by Bmad's `wasm/build_toolchain.sh` and `wasm/build_deps.sh`.
    bmad_build : Path
        Bmad's `wasm/build` directory, holding `lib` and `mod`.
    tomlf : Path
        A toml-f source tree.
    build_dir : Path
        Directory the Ninja file is written to.

    Returns
    -------
    str
    """
    prefix = toolchain / "prefix"
    version_file = write_version_module(build_dir)

    sources = [
        Source.from_file(p, "toml-f") for p in sorted((tomlf / "src").rglob("*.f90"))
    ]
    for src in sources:
        src.base = tomlf / "src"
    sources += [
        Source.from_file(p, "lucifer")
        for p in [
            *sorted((ROOT / "src").glob("*.f90")),
            version_file,
            ROOT / "src" / "fel_sincos.c",
            ROOT / "src" / "device" / "lucifer_device_stub.c",
        ]
    ]
    # An EM_JS function is an import of its object, which an archive member is not
    # pulled in for, so the live record is linked beside the program.
    sources += [
        Source.from_file(ROOT / "programs" / "lucifer.f90", "main"),
        Source.from_file(WASM / "src" / "lucifer_live.c", "main"),
    ]

    provider: dict[str, Source] = {}
    for src in sources:
        for mod in src.provides:
            provider[mod] = src

    includes = f"-Imod -I{bmad_build / 'mod'} -I{prefix / 'include'}"
    out: list[str] = [
        "# Generated by wasm/gen_ninja.py. Do not edit.",
        "ninja_required_version = 1.10",
        f"flang = {toolchain / 'build' / 'bin' / 'flang'}",
        (
            "fflags = --target=wasm32-unknown-emscripten -cpp -DLUCIFER_WASM -O2 "
            f"-module-dir mod {includes}"
        ),
        f"cflags = -O2 -std=gnu99 -I{ROOT / 'src' / 'device'}",
        f"rtlib = {toolchain / 'wasm' / 'lib' / 'libflang_rt.runtime.a'}",
        "",
        "rule fc",
        "  command = $flang $fflags $extra -c $in -o $out",
        "  description = FC $in",
        "rule cc",
        "  command = emcc $cflags -c $in -o $out",
        "  description = CC $in",
        "rule cxx",
        "  command = em++ -O2 -std=c++17 --use-port=emdawnwebgpu "
        f"-I{ROOT / 'src' / 'device'} -c $in -o $out",
        "  description = CXX $in",
        "rule ar",
        "  command = rm -f $out && emar rcs $out $in",
        "  description = AR $out",
        "rule link",
        f"  command = {WASM / 'link.sh'} -O2 $in $libs $rtlib $ldflags -o $out",
        "  description = LINK $out",
        "",
    ]

    objects: dict[str, list[str]] = {"toml-f": [], "lucifer": [], "main": []}
    for src in sources:
        rule = "cc" if src.path.suffix == ".c" else "fc"
        deps = sorted(
            {
                provider[m].obj
                for m in src.uses
                if m in provider and provider[m] is not src
            }
        )
        line = f"build {ninja_escape(src.obj)}: {rule} {ninja_escape(src.path)}"
        if deps:
            line += " | " + " ".join(ninja_escape(d) for d in deps)
        out.append(line)
        if src.path.name in EXTRA_FLAGS:
            out.append(f"  extra = {EXTRA_FLAGS[src.path.name]}")
        objects[src.lib].append(src.obj)

    for lib in ("toml-f", "lucifer"):
        out.append(f"build lib/lib{lib}.a: ar {' '.join(objects[lib])}")

    # Linked ahead of the archive, so its definitions of the seam are the ones taken and
    # the stub in the archive is never pulled in.
    webgpu_obj = "obj/gpu/lucifer_webgpu.cpp.o"
    out.append(
        f"build {webgpu_obj}: cxx {ROOT / 'src' / 'device' / 'lucifer_webgpu.cpp'}"
        f" | {ROOT / 'src' / 'device' / 'lucifer_device.h'}"
    )

    # sim_utils and bmad refer to each other, so Bmad's archives are listed twice.
    libs = [str(bmad_build / "lib" / name) for name in BMAD_ARCHIVES * 2]
    libs += [str(prefix / "lib" / name) for name in PREFIX_ARCHIVES]
    link_inputs = f"{' '.join(objects['main'])} lib/liblucifer.a lib/libtoml-f.a"
    for target, flags, extra in (
        ("lucifer-node.js", LDFLAGS_NODE, ""),
        ("lucifer.mjs", LDFLAGS_MODULE, ""),
        ("lucifer-gpu.mjs", LDFLAGS_MODULE + LDFLAGS_GPU, webgpu_obj + " "),
    ):
        out += [
            "",
            f"build {target} | {Path(target).stem}.wasm: link {extra}{link_inputs}",
            f"  libs = {' '.join(libs)}",
            f"  ldflags = {shlex.join(LDFLAGS_COMMON + flags)}",
        ]
    out += ["", "default lucifer-node.js lucifer.mjs lucifer-gpu.mjs", ""]
    return "\n".join(out)


def main() -> None:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--toolchain", type=Path, required=True)
    parser.add_argument("--bmad-build", type=Path, required=True)
    parser.add_argument("--tomlf", type=Path, required=True)
    parser.add_argument("--build-dir", type=Path, default=WASM / "build")
    args = parser.parse_args()

    args.build_dir.mkdir(parents=True, exist_ok=True)
    (args.build_dir / "mod").mkdir(exist_ok=True)
    (args.build_dir / "build.ninja").write_text(
        generate(
            args.toolchain.resolve(),
            args.bmad_build.resolve(),
            args.tomlf.resolve(),
            args.build_dir,
        )
    )
    print(f"Wrote {os.path.relpath(args.build_dir / 'build.ninja')}")


if __name__ == "__main__":
    main()

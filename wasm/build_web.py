#!/usr/bin/env python3
"""
Assemble the web page in `wasm/build/web`.

The page is `wasm/web`, the module `wasm/build/lucifer.mjs` and `lucifer.wasm`, and
`examples.json`, which holds the input files of the examples the page offers.

Usage: `python3 wasm/build_web.py [example ...]`, then serve `wasm/build/web`.
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
from dataclasses import asdict, dataclass, field
from pathlib import Path
from typing import Self

from gen_ninja import ROOT, WASM, lucifer_version

# The examples whose READMEs put a native run under a minute and that read nothing a
# program outside this tree wrote, the quickest first.
DEFAULT_EXAMPLES = [
    "steady_state",
    "frames",
    "chicane",
    "harmonics",
    "crossed_undulator",
    "unaveraged",
    "mixed_line",
    "taper",
    "coherent_source",
    "spontaneous",
    "space_charge",
    "migration",
    "flash1",
    "sase",
    "sase_wake",
    "bmad_wake",
]
TEXT_SUFFIXES = {".toml", ".bmad", ".wake"}


@dataclass
class Example:
    """
    One example of the page.

    Attributes
    ----------
    title : str
        The heading of the example's README.
    cwd : str
        Directory of the in-memory file system the run starts in.
    input : str
        The input file, in `cwd`.
    files : dict[str, str]
        Text of each file the run reads, by its path in the in-memory file system.
    """

    title: str
    cwd: str
    input: str = "lucifer.toml"
    files: dict[str, str] = field(default_factory=dict)

    @classmethod
    def from_directory(cls, path: Path) -> Self:
        readme = path / "README.md"
        title = readme.read_text().splitlines()[0].lstrip("# ") if readme.exists() else ""
        example = cls(title=title, cwd=f"/examples/{path.name}")
        # The examples name lattices beside them and one directory up.
        for source in [*sorted(path.iterdir()), *sorted(path.parent.glob("*.bmad"))]:
            if source.suffix in TEXT_SUFFIXES:
                target = Path("/examples") / source.relative_to(path.parent)
                example.files[str(target)] = source.read_text()
        return example


def main() -> None:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("examples", nargs="*", default=DEFAULT_EXAMPLES)
    parser.add_argument("--build-dir", type=Path, default=WASM / "build")
    args = parser.parse_args()

    web = args.build_dir / "web"
    web.mkdir(parents=True, exist_ok=True)
    for source in [
        *(WASM / "web").iterdir(),
        args.build_dir / "lucifer.mjs",
        args.build_dir / "lucifer.wasm",
        args.build_dir / "lucifer-gpu.mjs",
        args.build_dir / "lucifer-gpu.wasm",
        ROOT / "LICENSE",
    ]:
        shutil.copy(source, web / source.name)

    # The page names the source it was built from, as a link when the build says where
    # the repository is (LUCIFER_REPO_URL).
    commit = subprocess.run(
        ["git", "-C", str(ROOT), "rev-parse", "HEAD"], capture_output=True, text=True
    ).stdout.strip()
    repo_url = os.environ.get("LUCIFER_REPO_URL", "")
    manifest = {
        "version": lucifer_version(),
        "source": f"{repo_url}/tree/{commit}" if repo_url and commit else "",
        "examples": {
            name: asdict(Example.from_directory(ROOT / "examples" / name))
            for name in args.examples
        },
    }
    (web / "examples.json").write_text(json.dumps(manifest))
    print(f"Wrote {web}")


if __name__ == "__main__":
    main()

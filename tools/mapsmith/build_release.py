"""Builds mapsmith.exe for players: no Visual C++ runtime needed, no paths of this computer inside.

    python tools/mapsmith/build_release.py <folder for mapsmith.exe>
"""
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent


def main(target: Path) -> None:
    home = Path.home()
    cargo_home = Path(os.environ.get("CARGO_HOME", home / ".cargo"))
    cargo = shutil.which("cargo") or str(cargo_home / "bin" / "cargo.exe")
    work = Path(os.environ.get("CARGO_TARGET_DIR", HERE / "target")).resolve()
    # the last matching prefix wins, so the widest one comes first
    names = [(home, "home"), (HERE.parents[1], "source"), (cargo_home, "cargo"), (work, "build")]
    flags = ["-Ctarget-feature=+crt-static", "-Cstrip=symbols", "-Clink-arg=/PDBALTPATH:mapsmith.pdb", "-Clink-arg=/Brepro"]
    flags += [f"--remap-path-prefix={path}={name}" for path, name in names]
    env = {**os.environ, "CARGO_ENCODED_RUSTFLAGS": "\x1f".join(flags), "CARGO_TARGET_DIR": str(work)}
    env.pop("RUSTFLAGS", None)
    subprocess.run([cargo, "build", "--release", "--locked", "--manifest-path", str(HERE / "Cargo.toml")], env=env, check=True)
    data = (work / "release" / "mapsmith.exe").read_bytes()
    for path, _ in names:
        for text in {str(path), path.as_posix()}:
            if text.lower().encode() in data.lower() or text.lower().encode("utf-16-le") in data.lower():
                sys.exit(f"the program contains the path {text}")
    if home.name.lower().encode() in data.lower() or re.search(rb"vcruntime|ucrtbase|api-ms-win-crt", data, re.I):
        sys.exit("the program contains the user name or needs the Visual C++ runtime")
    target.mkdir(parents=True, exist_ok=True)
    (target / "mapsmith.exe").write_bytes(data)
    print(target / "mapsmith.exe", len(data), "bytes")


if __name__ == "__main__":
    main(Path(sys.argv[1]))

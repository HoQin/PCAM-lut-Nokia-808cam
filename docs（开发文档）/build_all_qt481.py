"""Pcam build entry point for Nokia 808."""
from pathlib import Path
from runpy import run_path

if __name__ == "__main__":
    script = Path(__file__).resolve().parents[1] / "scripts（构建脚本）" / "build_all.py"
    run_path(str(script))["main"]("808")

"""Build the Symbian camera from a clean staging tree outside the checkout."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "src（808工作源码）"
FONT_NAMES = ("XiaoMiLanTingPro.ttf", "Vision.ttf", "Vision-Bold.ttf")


def setting(name, *, directory=False):
    raw = os.environ.get(name)
    if not raw:
        raise SystemExit(f"Set {name} first.")
    path = Path(raw).resolve()
    if not (path.is_dir() if directory else path.is_file()):
        raise SystemExit(f"Check {name}.")
    return path


def external_dir(name, default=None):
    value = os.environ.get(name) or default
    if not value:
        raise SystemExit(f"Set {name} to a folder outside the checkout.")
    path = Path(value).resolve()
    if path == ROOT or ROOT in path.parents:
        raise SystemExit(f"{name} must be outside the checkout.")
    path.mkdir(parents=True, exist_ok=True)
    return path


def stage(source, work, builtin):
    app = work / "src" / "app"
    app.mkdir(parents=True)
    for p in source.iterdir():
        if p.suffix.lower() in (".cpp", ".h", ".inc", ".pro", ".qrc") and not p.name.startswith(("moc_", "qrc_")):
            shutil.copyfile(p, app / p.name)
    shutil.copytree(source / "icons", app / "icons")
    assets = work / "assets"
    assets.mkdir()
    shutil.copyfile(SOURCE / "assets" / "Pcam_icon.svg", assets / "Pcam_icon.svg")
    for name in ("图标说明.txt", "Pcam_icon_GOOD.svg"):
        shutil.copyfile(source / name, app / name)
    (app / "fonts").mkdir()
    for name in FONT_NAMES:
        shutil.copyfile(source / "fonts" / name, app / "fonts" / name)
    if builtin:
        luts = sorted((source / "builtin_luts").glob("*.cube"))
        if len(luts) != 36:
            raise SystemExit("Expected 36 LUTs.")
        (app / "builtin_luts").mkdir()
        for p in luts:
            shutil.copyfile(p, app / "builtin_luts" / p.name)
    return app


def patch_makefile(app, sdk, n8, cpp):
    path = app / "Makefile"
    make = path.read_text(encoding="utf-8")
    if cpp:
        make = make.replace("\tcpp -nostdinc -undef ", f"\t{cpp} -nostdinc -undef ")
    if not n8:
        make = make.replace("-DQT_NO_DEBUG", "")
    # The SDK's wrapper can be absent. Use its own elf2e32 and native Windows paths.
    wrapper = re.escape(str(sdk / "bin" / "elf2e32_qtwrapper.exe"))
    make, count = re.subn(wrapper + r" --version [0-9.]+ --sid",
                          lambda _: str(sdk / "epoc32/tools/elf2e32.exe") + " --sid", make, flags=re.I)
    if not count and "elf2e32_qtwrapper.exe" in make.lower():
        raise SystemExit("Unexpected qmake wrapper command. Check PCAM_SDK and PCAM_QT.")
    make = make.replace(r"move .\Pcam .\Pcam.sym", r"move .\Pcam.exe .\Pcam.sym")
    make = make.replace("copy /y ./Pcam.exe ./Pcam", r"copy /y .\Pcam.exe .\Pcam")
    path.write_bytes(make.encode("utf-8"))


def package(app, title, dependency, builtin):
    lines = [
        "&EN", '#{"%s"},(0xE0DC0A03),1,22,0' % title, '%{"ΔOS team"}', ':"ΔOS team"',
        '[0x20022E6D],0,0,0,{"Symbian^3"}', '(0x2001E61C),%s,{"Qt"}' % dependency,
        r'"Pcam.exe"-"!:\sys\bin\Pcam.exe"',
        r'"Pcam.rsc"-"!:\resource\apps\Pcam.rsc"',
        r'"Pcam.mif"-"!:\resource\apps\Pcam.mif"',
        r'"Pcam_reg.rsc"-"!:\private\10003a3f\import\apps\Pcam_reg.rsc"',
        r'"Pcam_icon_GOOD.svg"-"e:\Pcam\icon_backup\Pcam_icon_GOOD.svg"',
        r'"图标说明.txt"-"e:\Pcam\icon_backup\图标说明.txt"',
        r'""-"e:\Pcam\pcam.ini",FN'
    ]
    if builtin:
        for name in sorted(p.name for p in (app / "builtin_luts").glob("*.cube")):
            lines.append(fr'"builtin_luts\{name}"-"e:\Pcam\luts\默认lut\{name}"')
    for name in FONT_NAMES:
        lines.append(fr'"fonts\{name}"-"e:\Pcam\fonts\{name}"')
    (app / "app.pkg").write_bytes(b"\xff\xfe" + ("\n".join(lines) + "\n").encode("utf-16-le"))


def main(device):
    parser = argparse.ArgumentParser(description=f"Build Pcam for Nokia {device}.")
    parser.add_argument("--both", action="store_true", help="produce both LUT configurations")
    opt = parser.parse_args()
    n8 = device == "N8"
    source = ROOT / "N8_port（N8移植版）" / "src" / "app" if n8 else SOURCE / "app"
    title, dependency = ("P cam N8", "4,7,4") if n8 else ("P cam", "4,8,1")
    no_lut = os.environ.get("PCAM_NO_BUILTIN_LUT", "0")
    if no_lut not in ("0", "1"):
        raise SystemExit("PCAM_NO_BUILTIN_LUT must be 0 or 1.")
    modes = (True, False) if opt.both else (no_lut == "0",)
    sdk = setting("PCAM_SDK", directory=True)
    qt = sdk if n8 else setting("PCAM_QT", directory=True)
    gcce = setting("PCAM_GCCE", directory=True)
    cpp = setting("PCAM_HOST_CPP") if os.environ.get("PCAM_HOST_CPP") else None
    cert = setting("PCAM_CERT")
    key = setting("PCAM_KEY")
    out = external_dir("PCAM_OUT")
    scratch = external_dir("PCAM_WORK", tempfile.gettempdir())
    for path in (sdk, gcce, qt, cpp, scratch):
        if path and not re.fullmatch(r"[A-Za-z]:[\\/A-Za-z0-9_.-]+", str(path)):
            raise SystemExit("Use short, ASCII toolchain and staging paths without spaces.")
    tools = sdk / "epoc32/tools"
    paths = [gcce / "bin", gcce / "arm-none-symbianelf/bin", sdk / "bin", tools, sdk / "epoc32/gcc/bin"]
    if not n8:
        paths.insert(0, qt / "bin")
    env = os.environ.copy()
    for var in ("PCAM_KEY", "PCAM_CERT"):
        env.pop(var, None)
    env.update(EPOCROOT=str(sdk) + "\\", QTDIR=str(qt),
               PATH=os.pathsep.join([str(p) for p in paths] + [env.get("PATH", "")]))
    with tempfile.TemporaryDirectory(dir=scratch, prefix="pcam-") as temp:
        env.update(TMP=temp, TEMP=temp)
        app = stage(source, Path(temp), any(modes))

        def run(tool, *args):
            # Never log the signing command line or key location.
            print(tool.name, flush=True)
            signed = tool.name.lower() == "signsis.exe"
            result = subprocess.run([str(tool), *map(str, args)], cwd=app, env=env,
                                    stdout=subprocess.DEVNULL if signed else None,
                                    stderr=subprocess.DEVNULL if signed else None)
            if result.returncode:
                raise SystemExit(f"{tool.name} failed ({result.returncode}).")

        run(qt / "bin/qmake.exe", "-spec", "symbian-gcce", "ICON=../../assets/Pcam_icon.svg",
            "pcam.pro", "-after", "DEPLOYMENT.display_name=" + title)
        patch_makefile(app, sdk, n8, cpp)
        run(tools / "make.exe", "-j2")
        if not (app / "Pcam.exe").is_file():
            raise SystemExit("No ARM executable generated.")
        for builtin in modes:
            package(app, title, dependency, builtin)
            kind = "builtin" if builtin else "nolut"
            unsigned = kind + "-unsigned.sis"
            name = f"Pcam-{device}-{kind}.sis"
            run(tools / "makesis.exe", "app.pkg", unsigned)
            run(tools / "signsis.exe", unsigned, name, cert, key)
            target = out / name
            with tempfile.TemporaryDirectory(dir=out, prefix="sign-") as publish:
                pending = Path(publish) / name
                shutil.copyfile(app / name, pending)
                os.replace(pending, target)
            print(hashlib.sha256(target.read_bytes()).hexdigest(), name)


if __name__ == "__main__":
    main("808")

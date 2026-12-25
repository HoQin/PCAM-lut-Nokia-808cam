# -*- coding: utf-8 -*-
"""Pcam 一键编译 + 打包 + 签名（含 Makefile 补丁）。可复用。"""
import subprocess, os, sys, io, glob

SDK = r"D:\app\symbian-sdk\SymbianSR1Qt474"
QT481 = r"D:\app\qt-4.8.1-symbian"
GCCE = r"D:\app\symbian-sdk\tools\gcce4"
APP = r"C:\Users\ASUS\Documents\deepseek-harness\default-workspace\pcam-beta-r120-lut\pcam-zh-qt481\src\app"
SIGN = r"C:\Users\ASUS\Documents\deepseek-harness\default-workspace\pcam-beta-r120-lut\build\sign"
NOLUT = os.environ.get("PCAM_NO_BUILTIN_LUT", "") == "1"   # v1.22 r120：无内置 LUT 版用同一脚本（=1）
OUT = r"D:\app\Pcam_v1.22-qt481-无内置.sis" if NOLUT else r"D:\app\Pcam_v1.22-qt481-内置lut版.sis"

env = dict(os.environ)
env["EPOCROOT"] = SDK + "\\"
env["QTDIR"] = QT481
env["PATH"] = ";".join([
    QT481 + r"\bin", GCCE + r"\bin", GCCE + r"\arm-none-symbianelf\bin", r"D:\app\QtHost481\Symbian\tools\perl\bin", r"D:\app\QtHost481\Desktop\Qt\4.8.1\mingw\bin", r"D:\app\QtHost481\mingw\bin", SDK + r"\bin",
    SDK + r"\epoc32\tools", SDK + r"\epoc32\gcc\bin", env.get("PATH", "")
])

def run(cmd, cwd=APP):
    print(">>>", cmd[:160], flush=True)
    p = subprocess.Popen(cmd, cwd=cwd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    out, _ = p.communicate()
    txt = out.decode("utf-8", "replace")
    # 打印关键行
    for line in txt.splitlines():
        if any(k in line for k in ("error:", "Error ", "fatal", "undefined", "Build", "Created", "signed", "moved", "cannot", "failed")):
            print("   ", line.strip(), flush=True)
    return p.returncode, txt

# 1) qmake
rc, _ = run([QT481 + r"\bin\qmake.exe", "-spec", "symbian-gcce",
             "ICON=../../assets/Pcam_icon.svg", "pcam.pro", "-after", "DEPLOYMENT.display_name=P cam"])
if rc != 0:
    print("qmake 失败"); sys.exit(1)

# 2) 补丁 Makefile（每条补丁校验命中：qmake 输出变化时及时告警，避免静默失效）
mf = os.path.join(APP, "Makefile")
c = io.open(mf, "r", encoding="utf-8", errors="replace").read()
c = c.replace("-DQT_NO_DEBUG", "")   # QT_NO_DEBUG patch: avoid unresolved QMutex::lockInternal on our Qt481 link
patches = [
    ("move .\\Pcam .\\Pcam.sym", "move .\\Pcam.exe .\\Pcam.sym"),
    (r"D:\app\symbian-sdk\SymbianSR1Qt474\bin\elf2e32_qtwrapper.exe --version . --sid",
     r"D:\app\symbian-sdk\SymbianSR1Qt474\epoc32\tools\elf2e32.exe --sid"),
    # 本机 cmd 对 "./" 前缀的 copy 解析异常（会把 ./Pcam 错解析到其它文件导致 "cannot be copied onto itself"），
    # 统一换成反斜杠路径；elf2e32 的参数带 ./ 不受影响（其自解析参数，实测正常）。
    ("copy /y ./Pcam.exe ./Pcam", "copy /y .\\Pcam.exe .\\Pcam"),
]
for old, new in patches:
    if old not in c:
        print("警告：Makefile 补丁未命中（qmake 输出已变化，需人工检查）：", old[:60], flush=True)
    c = c.replace(old, new)
io.open(mf, "w", encoding="utf-8", newline="").write(c)
print("Makefile 补丁已应用", flush=True)

# 3) make（删除陈旧 Pcam.exe：防 make 失败时误把旧二进制打进去）
stale_exe = os.path.join(APP, "Pcam.exe")
if os.path.exists(stale_exe):
    os.remove(stale_exe)
rc, _ = run([SDK + r"\epoc32\tools\make.exe", "-j2"])
if rc != 0 or not os.path.exists(os.path.join(APP, "Pcam.exe")):
    print("make 失败 rc=", rc); sys.exit(1)
print("Pcam.exe:", os.path.getsize(os.path.join(APP, "Pcam.exe")), "bytes", flush=True)

# 4) 生成 PKG (UTF-16LE + BOM)
pkg = ('&EN\n#{"P cam"},(0xE0DC0A03),1,22,0\n%{"\u0394OS team"}\n:"\u0394OS team"\n'
       '[0x20022E6D],0,0,0,{"Symbian^3"}\n(0x2001E61C),4,8,1,{"Qt"}\n'
       '"Pcam.exe"-"!:\\sys\\bin\\Pcam.exe"\n"Pcam.rsc"-"!:\\resource\\apps\\Pcam.rsc"\n'
       '"Pcam.mif"-"!:\\resource\\apps\\Pcam.mif"\n'
       '"Pcam_reg.rsc"-"!:\\private\\10003a3f\\import\\apps\\Pcam_reg.rsc"\n'
       '"Pcam_icon_GOOD.svg"-"e:\\Pcam\\icon_backup\\Pcam_icon_GOOD.svg"\n'
       '"图标说明.txt"-"e:\\Pcam\\icon_backup\\图标说明.txt"\n'
       '""-"e:\\Pcam\\pcam.ini",FN\n')
# 4b) 内置 LUT（36 个 .cube）→ e:\Pcam\luts\默认lut\
_lutdir = os.path.join(APP, "builtin_luts")
_lutn = 0
if (not NOLUT) and os.path.isdir(_lutdir):
    for _fn in sorted(os.listdir(_lutdir)):
        if _fn.lower().endswith(".cube"):
            pkg += ('"builtin_luts\\' + _fn + '"-"e:\\Pcam\\luts\\默认lut\\' + _fn + '"\n')
            _lutn += 1
print("内置 LUT 条目:", _lutn, flush=True)
if (not NOLUT) and _lutn != 36:
    print("内置 LUT 数量不对:", _lutn); sys.exit(1)

# 4a) 字体：小米兰亭Pro正常（中文，粗体靠 Qt 合成）+ Vision Regular/Bold（英文/数字）
_fontdir = os.path.join(APP, "fonts")
_fontnames = ["XiaoMiLanTingPro.ttf", "Vision.ttf", "Vision-Bold.ttf"]   # 中文只带小米兰亭Pro正常，粗体 Qt 合成
for _fn in _fontnames:
    if not os.path.isfile(os.path.join(_fontdir, _fn)):
        print("缺少字体:", _fn); sys.exit(1)
    pkg += ('"fonts\\' + _fn + '"-"e:\\Pcam\\fonts\\' + _fn + '"\n')
print("字体条目:", len(_fontnames), flush=True)

pkg_path = os.path.join(APP, "app_zh.pkg")
with open(pkg_path, "wb") as f:
    f.write(b'\xff\xfe' + pkg.encode('utf-16-le'))

# 5) makesis + signsis（逐步骤检查返回码；先删陈旧产物，防止旧包造成假成功）
for stale in ("unsigned.sis", "Pcam_v1.22.sis"):
    sp = os.path.join(APP, stale)
    if os.path.exists(sp):
        os.remove(sp)
rc1, _ = run([SDK + r"\epoc32\tools\makesis.exe", "app_zh.pkg", "unsigned.sis"])
if rc1 != 0:
    print("makesis 失败 rc=", rc1); sys.exit(1)
rc2, _ = run([SDK + r"\epoc32\tools\signsis.exe", "unsigned.sis", "Pcam_v1.22.sis",
              os.path.join(SIGN, "pcam.cer"), os.path.join(SIGN, "pcam.key")])
if rc2 != 0:
    print("signsis 失败 rc=", rc2); sys.exit(1)
src = os.path.join(APP, "Pcam_v1.22.sis")
if os.path.exists(src):
    import shutil
    shutil.copyfile(src, OUT)
    print("DONE ->", OUT, os.path.getsize(OUT), "bytes", "NOLUT" if NOLUT else "BUILTIN", flush=True)
else:
    print("打包失败：未生成 SIS"); sys.exit(1)

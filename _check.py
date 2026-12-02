# -*- coding: utf-8 -*-
"""用工程真实编译参数对源文件做 -fsyntax-only 检查。

用法: python _check_main.py <工程目录> <源文件> [--addinc 目录 ...]
"""
import io, os, shlex, subprocess, sys

GCC = "D:/APP/RT-ThreadStudio/repo/Extract/ToolChain_Support_Packages/ARM/GNU_Tools_for_ARM_Embedded_Processors/5.4.1/bin/arm-none-eabi-gcc.exe"
PROJ = os.path.abspath(sys.argv[1])
SRC = os.path.abspath(sys.argv[2])
addincs = []
if "--addinc" in sys.argv:
    i = sys.argv.index("--addinc")
    addincs = [os.path.abspath(x) for x in sys.argv[i + 1:] if not x.startswith("--")]


def load_template(subdir):
    p = os.path.join(PROJ, "Debug", subdir, "subdir.mk")
    if not os.path.exists(p):
        return None
    for line in io.open(p, encoding="utf-8").read().splitlines():
        stripped = line.lstrip()
        if stripped.startswith("arm-none-eabi-gcc"):
            parts = shlex.split(stripped)
            out, skip = [], False
            for tok in parts:
                if skip:
                    skip = False
                    continue
                if tok in ("-MMD", "-MP", "-c"):
                    continue
                if tok in ("-o", "-MF", "-MT"):
                    skip = True
                    continue
                if tok.startswith("-MF") or tok.startswith("-MT") or tok.startswith("-o"):
                    continue
                if tok in ('"$@"', '"$<"', "$@", "$<"):
                    continue
                out.append(tok)
            out[0] = GCC
            return out
    return None


def run(tpl, label):
    cmd = tpl + ["-fsyntax-only", SRC]
    r = subprocess.run(cmd, cwd=os.path.join(PROJ, "Debug"),
                       capture_output=True, text=True, encoding="utf-8", errors="replace")
    print("[%s] exit %d" % (label, r.returncode))
    if r.stderr.strip():
        print(r.stderr.strip())
    return r.returncode


srcdir = os.path.relpath(os.path.dirname(SRC), PROJ).replace("\\", "/")
tpl = load_template(srcdir)
used = srcdir
if tpl is None:
    tpl = load_template(os.path.join("applications", "uart_mgmt"))
    used = "uart_mgmt(fallback)"
    if tpl is None:
        print("NO TEMPLATE")
        sys.exit(1)
print("template:", used)

rc = run(tpl, "as-is")
if rc != 0 and addincs:
    rc = run(tpl + ["-I" + p for p in addincs], "with -I")
sys.exit(rc)

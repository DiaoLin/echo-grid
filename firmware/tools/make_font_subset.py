#!/usr/bin/env python3
"""按界面实际用到的字符，生成 wqy14 中文字体子集并输出 ui_font.cpp。

原理：用 u8g2 官方的 bdfconv 工具，从文泉驿点阵 BDF 中只导出源码里出现过的
字符（另加可打印 ASCII），生成一个约 6-7KB 的字体，替换整份 GB2312 字体
（约 240KB）。

依赖（不入库，放在 tmp/font 下）：
  - BDF： https://github.com/larryli/u8g2_wqy  bdf/wenquanyi_13px.bdf
  - bdfconv 源码： https://github.com/olikraus/u8g2  tools/font/bdfconv/
    （Windows 下可用 MSVC 编译：cl /O2 /I compat main.c bdf_*.c fd.c
     并提供一个空的 compat/unistd.h）

用法：
    python firmware/tools/make_font_subset.py [--bdf PATH] [--bdfconv PATH]
"""
import argparse
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]          # D:\echo-grid
MAIN = ROOT / "firmware" / "main"
OUT = MAIN / "ui_font.cpp"

DEFAULT_BDF = ROOT / "tmp" / "font" / "wenquanyi_13px.bdf"
DEFAULT_BDFCONV = ROOT / "tmp" / "font" / "bdfconv" / "bdfconv.exe"
MAP_FILE = ROOT / "tmp" / "font" / "ui.map"
RAW_OUT = ROOT / "tmp" / "font" / "ui_font.c"
FONT_NAME = "u8g2_font_wqy14_t_ui"


def collect_chars() -> set:
    """源码里出现的所有非 ASCII 字符（不含注释）。"""
    chars = set()
    for path in list(MAIN.glob("*.cpp")) + list(MAIN.glob("*.h")):
        text = path.read_text(encoding="utf-8")
        text = re.sub(r"//[^\n]*", "", text)
        text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
        chars.update(ch for ch in text if ord(ch) > 126)
    return chars


def write_map(chars: set) -> None:
    lines = ["32-126,"]
    lines += ["$%04X," % ord(ch) for ch in sorted(chars, key=ord)]
    # 必须是 LF 换行：bdfconv 不接受 CRLF
    MAP_FILE.write_bytes(("\n".join(lines) + "\n").encode("ascii"))


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--bdf", default=str(DEFAULT_BDF))
    ap.add_argument("--bdfconv", default=str(DEFAULT_BDFCONV))
    args = ap.parse_args()

    bdf = Path(args.bdf)
    bdfconv = Path(args.bdfconv)
    if not bdf.exists() or not bdfconv.exists():
        sys.exit(f"缺少 {bdf} 或 {bdfconv}，请先按脚本开头的说明下载/编译")

    chars = collect_chars()
    write_map(chars)

    subprocess.run(
        [str(bdfconv), str(bdf), "-b", "0", "-f", "1", "-M", str(MAP_FILE),
         "-n", FONT_NAME, "-o", str(RAW_OUT)],
        check=True)

    raw = RAW_OUT.read_text(encoding="utf-8")
    OUT.write_text(
        "// 自动生成：firmware/tools/make_font_subset.py（bdfconv 子集化）\n"
        "// 仅包含界面实际用到的字形，来源 u8g2 wqy14。\n"
        '#include "u8g2.h"\n\n'
        + raw.replace("const uint8_t " + FONT_NAME, "extern const uint8_t " + FONT_NAME),
        encoding="utf-8")
    print(f"已写入 {OUT}（{len(chars)} 个中文字符 + ASCII）")


if __name__ == "__main__":
    main()

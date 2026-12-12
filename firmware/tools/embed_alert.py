#!/usr/bin/env python3
"""把告警提示音 PCM 嵌入固件（生成 main/alert_sound.cpp）。

用法：
    python firmware/tools/embed_alert.py alert.pcm

PCM 要求：16kHz、16-bit、单声道（与 AMP_SAMPLE_RATE 一致）。
音频由后端 TTS 生成，例如：
    curl -X POST https://echogrid.cc.cd/api/tts \
         -H "Content-Type: application/json" \
         -d '{"text":"警告，环境噪声过大，请注意。","format":"pcm","sample_rate":16000}' \
         -o alert.pcm
"""
import struct
import sys
from pathlib import Path

MAIN = Path(__file__).resolve().parents[1] / "main"


def main() -> None:
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    data = Path(sys.argv[1]).read_bytes()
    if len(data) % 2:
        data = data[:-1]
    samples = struct.unpack("<%dh" % (len(data) // 2), data)

    # 有符号十进制，避免 C++ 窄化错误；按完整数值分行，不能从数字中间切断
    lines = []
    current = []
    length = 0
    for value in (str(s) for s in samples):
        if current and length + len(value) + 2 > 96:
            lines.append(", ".join(current))
            current, length = [], 0
        current.append(value)
        length += len(value) + 2
    if current:
        lines.append(", ".join(current))

    (MAIN / "alert_sound.h").write_text(
        "#pragma once\n\n#include <stddef.h>\n#include <stdint.h>\n\n"
        "// 告警提示音：「警告，环境噪声过大，请注意。」16kHz/16-bit/单声道。\n"
        "extern const int16_t alert_pcm[];\n"
        "extern const size_t alert_pcm_samples;\n",
        encoding="utf-8")

    (MAIN / "alert_sound.cpp").write_text(
        "// 自动生成：firmware/tools/embed_alert.py\n"
        "// 告警提示音：「警告，环境噪声过大，请注意。」16kHz/16-bit/单声道。\n"
        '#include "alert_sound.h"\n\n'
        "const int16_t alert_pcm[] = {\n    " + ",\n    ".join(lines) + "\n};\n"
        "const size_t alert_pcm_samples = sizeof(alert_pcm) / sizeof(alert_pcm[0]);\n",
        encoding="utf-8")
    print(f"已写入 {MAIN / 'alert_sound.cpp'}：{len(samples)} 个采样，"
          f"{len(data) / 32000:.2f} 秒")


if __name__ == "__main__":
    main()

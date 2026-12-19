#!/usr/bin/env python3
"""Subset GizletSans-Regular into the app's bundled fallback UI font.

Usage: python scripts/subset_font.py SOURCE_GizletSans-Regular.ttf assets/fonts/EasyJ2meSans.ttf

The subset keeps printable ASCII, the typographic symbols the UI uses, every
non-ASCII character that appears in the C/Java sources, and an extra set of
Chinese characters used in menu labels so small wording changes never render
as blanks when GIZLET_FONT_DIR is unavailable.  On Gizlet OS the full
GizletSans font from Runtime 1 is preferred at run time.
"""
from __future__ import annotations

import sys
from pathlib import Path

EXTRA = (
    "零一二三四五六七八九十百千万亿个共第显示设置方式位置方向帧率自动居中顶部底"
    "按键映射左软右软方向键数字未默认当前确定返回运行游戏菜单我的库目录机型与声"
    "音量手机型号诺基西门子摩托罗拉标准真实简洁正在启动准备载入切换拉请稍候等待"
    "原大小整数倍拉伸缩放兼容默认重置所有恢复排列名称大小收藏添加取消删除文件先"
    "浏览器手柄十字摇杆按下长按短按启用禁用开启关闭智能模式精忠报国掌机程序列表"
    "刷新项选择确认取消退出关于版本运行时内置完整缺失错误状态已完成就绪帮助提示"
    "音量测试冰感静音振动亮屏暗屏省电性能速度帧流畅清晰平滑稳定"
)


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    try:
        from fontTools import subset
    except ImportError:
        print("fontTools is required: python -m pip install fonttools", file=sys.stderr)
        return 1
    root = Path(__file__).resolve().parent.parent
    source = Path(sys.argv[1])
    destination = Path(sys.argv[2])
    if not source.is_file():
        print(f"Source font not found: {source}", file=sys.stderr)
        return 1
    chars = {chr(code) for code in range(0x20, 0x7F)}
    chars.update("×°–—·…‹›→←↑↓≤≥•「」『』（）：；，。！？、")
    chars.update(EXTRA)
    for path in sorted((root / "src").glob("*.c")):
        if path.name == "stb_truetype.h":
            continue
        chars.update(path.read_text(encoding="utf-8"))
    for path in sorted((root / "src" / "java").rglob("*.java")):
        chars.update(path.read_text(encoding="utf-8"))
    chars = {ch for ch in chars if ord(ch) >= 0x20}
    text = "".join(sorted(chars))
    options = subset.Options()
    options.layout_features = []
    options.name_IDs = ["*"]
    options.name_legacy = True
    options.name_languages = ["*"]
    options.notdef_outline = True
    options.recalc_bounds = True
    options.recalc_timestamp = False
    options.hinting = False
    options.desubroutinize = False
    font = subset.load_font(str(source), options)
    subsetter = subset.Subsetter(options=options)
    subsetter.populate(text=text)
    subsetter.subset(font)
    destination.parent.mkdir(parents=True, exist_ok=True)
    subset.save_font(font, str(destination), options)
    print(f"{destination}: {destination.stat().st_size} bytes, {len(chars)} source characters")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

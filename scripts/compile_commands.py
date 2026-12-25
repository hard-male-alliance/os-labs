"""从课程 Makefile 预演的编译命令生成编译数据库，供编辑器定位源码和头文件。

用法为 uv run --locked python scripts/compile_commands.py code。
编译选项和源码列表都来自实际构建规则。
"""

import argparse
import json
from pathlib import Path
import shlex
import shutil
import subprocess


def collect_commands(lab):
    """提取编译命令，保留已有的构建产物。"""
    # -B 让已是最新的文件也列出构建步骤，-n 只预演，V= 让命令行完整显示。
    output = subprocess.check_output(
        ["make", "-B", "-n", "--no-print-directory", "V=", "TARGETS"],
        cwd=lab, text=True,
    )
    commands = []
    # 按命令行的引号规则拆分参数。只收集带输入和输出的 C 或汇编编译步骤，排除链接等命令。
    for line in output.splitlines():
        args = shlex.split(line)
        if not args or "-c" not in args or "-o" not in args:
            continue
        compiler = shutil.which(args[0])
        if not compiler:
            raise RuntimeError(f"Compiler not found: {args[0]}")
        source = args[args.index("-c") + 1]
        if Path(source).suffix not in (".c", ".S"):
            continue
        # 将短命令名换成本机可执行文件的完整路径，这样编辑器也能找到同一套交叉编译工具。
        args[0] = compiler
        commands.append({
            "directory": str(lab), "file": str(lab / source),
            "arguments": args, "output": str(lab / args[args.index("-o") + 1]),
        })
    if not commands:
        raise RuntimeError("No compile commands found; check the lab and toolchain.")
    return commands


def main():
    """把本机的绝对路径写入生成文件，该文件不纳入版本控制。"""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("lab", type=Path, nargs="?", default=Path("code"))
    args = parser.parse_args()
    commands = collect_commands(args.lab.resolve())
    dest = Path(__file__).resolve().parents[1] / "compile_commands.json"
    dest.write_text(json.dumps(commands, indent=2) + "\n")
    print(f"Wrote {len(commands)} compilation commands to {dest}")


if __name__ == "__main__":
    main()

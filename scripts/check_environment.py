"""检查课程工具是否齐全，也可以在 QEMU 中核对内核的启动提示。

用法为 uv run --locked python scripts/check_environment.py code [--smoke]。
脚本只做检测，不安装软件包，也不执行需要特权的命令。
"""

import argparse
from pathlib import Path
import shlex
import shutil
import subprocess
import sys


def make_value(lab, variable):
    """向实验目录的 Makefile 查询实际使用的命令名。"""
    return subprocess.check_output(
        ["make", "--no-print-directory", "-s", f"print-{variable}"],
        cwd=lab, text=True,
    ).strip()


def check_tools(lab):
    """逐项检查编译、链接、模拟和调试工具，列出所有缺失项。"""
    missing = []
    for name in ("cc", "ld", "objcopy", "objdump", "qemu", "gdb"):
        command = make_value(lab, name)
        path = shutil.which(command)
        print(f"{name:8} {path or 'MISSING: ' + command}")
        if not path:
            missing.append(name)
    return missing


def smoke(lab):
    """检查启动提示，只清理本次检测启动的模拟器进程。"""
    emulator = make_value(lab, "qemu")
    # make 的 -n 选项列出将要执行的命令。合并续行，再从中找出模拟器的实际启动参数。
    recipe = subprocess.check_output(
        ["make", "--no-print-directory", "-n", "V=", "qemu"],
        cwd=lab, text=True,
    ).replace("\\\n", " ")
    commands = [shlex.split(line) for line in recipe.splitlines()]
    command = next((args for args in commands if args and args[0] == emulator), None)
    if command is None:
        raise RuntimeError("No QEMU command found in the Makefile's qemu recipe.")
    process = subprocess.Popen(command, cwd=lab, stdin=subprocess.DEVNULL,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    # 有的内核打印完提示后仍会继续运行。等待超时就先请求停止，仍然不退出才强制结束。
    try:
        output, _ = process.communicate(timeout=5)
    except subprocess.TimeoutExpired:
        process.terminate()
        try:
            output, _ = process.communicate(timeout=3)
        except subprocess.TimeoutExpired:
            process.kill()
            output, _ = process.communicate()
    # 保留完整输出方便排查。启动提示只能说明内核开始运行，调度正确性要另看实验测试。
    cache = Path(__file__).resolve().parents[1] / ".cache" / lab.name
    cache.mkdir(parents=True, exist_ok=True)
    log = cache / "boot.log"
    log.write_bytes(output)
    if b"(THU.CST) os is loading ..." not in output:
        raise RuntimeError(f"Kernel boot banner not observed; inspect {log}")
    print(f"PASS: kernel boot banner observed; log: {log}")


def main():
    """分别处理工具缺失和启动失败，以便区分两类问题。"""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("lab", type=Path, nargs="?", default=Path("code"))
    parser.add_argument("--smoke", action="store_true")
    args = parser.parse_args()
    lab = args.lab.resolve()
    missing = check_tools(lab)
    if args.smoke:
        if "qemu" in missing:
            return 1
        smoke(lab)
    return int(bool(missing))


if __name__ == "__main__":
    sys.exit(main())

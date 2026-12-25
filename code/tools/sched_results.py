"""汇总 uCore 实时串口输出，也可用已保存的日志重新计算调度实验表格。"""

import argparse
import re
import sys
from pathlib import Path
from statistics import mean

# 每种工作负载有自己的统计列。下面的正则表达式还会从每次启动末尾提取共用的调度计数。
HEADERS = {
    "schedmix": ("response", "turn", "wait", "max-wait", "late-S"),
    "schedshare": ("w=1", "w=2", "w=3", "w=4", "w=5", "yield", "busy"),
    "schedtree": ("ticks", "ready"),
}
COUNTERS = re.compile(
    r"scheduler: quantum=(\d+) ticks=(\d+) dispatches=(\d+) switches=(\d+) ready=(\d+)"
)


def mixed(log: str) -> list[str]:
    # 以孩子自己记录的完成时间为准。若使用父进程收取退出码的时刻，结果会受等待顺序干扰。
    jobs = re.findall(
        r"^batch [A-E] \d+ \d+ \d+ \d+ (\d+) (\d+) \d+ (-?\d+)$", log, re.MULTILINE
    )
    short = re.search(r"^late S \d+ \d+ \d+ \d+ (\d+) ", log, re.MULTILINE)
    if len(jobs) != 5 or short is None:
        raise ValueError("incomplete batch or late arrival")
    # 每个作业一行，转置后按列计算响应、周转和等待时间的均值，再补充最长等待和晚到短作业的响应。
    response, turn, wait = [list(map(int, column)) for column in zip(*jobs)]
    return [f"{mean(times):.1f}" for times in (response, turn, wait)] + [
        str(max(wait)),
        short[1],
    ]


def shares(log: str) -> list[str]:
    # 权重实验有五个用时，主动让出实验有两个。任一组不完整就不能生成可比较的表格。
    samples = re.findall(r"cpu_ms=([ 0-9]+)$", log, re.MULTILINE)
    if [len(row.split()) for row in samples] != [5, 2]:
        raise ValueError("incomplete CPU service samples")
    return " ".join(samples).split()


def values(workload: str, log: str) -> list[str]:
    stats = COUNTERS.search(log)
    # 即使内核发生严重错误，仍可能通过固件正常关闭模拟器。所以还要检查就绪队列已清空、
    # 测试程序成功退出、内存检查通过，且日志中没有严重错误。
    if (
        stats is None
        or stats[5] != "0"
        or f"{workload} pass" not in log
        or "user program exited with status 0" not in log
        or "init check memory pass." not in log
        or "panic at" in log
    ):
        raise ValueError("guest did not complete and reclaim the workload")
    if workload == "schedmix":
        row = mixed(log)
    elif workload == "schedshare":
        row = shares(log)
    else:
        row = [stats[2], stats[5]]
    return [stats[1], *row, stats[3], stats[4]]


def show(name: str, fields: list[str]) -> None:
    print(f"{name:<9}" + "".join(f"{field:>10}" for field in fields))


def summarize(workload: str, policies: list[str], raw: bool, output: str) -> str:
    # 每次启动都会打印一次调度器名称。用它分隔连续多次启动的串口记录，并核对次数。
    boots = re.split(r"(?m)(?=^sched class: )", output)[1:]
    if len(boots) != len(policies):
        raise ValueError(
            f"{len(boots)} of {len(policies)} policies booted\n{output[-1500:]}"
        )
    if not raw:
        units = "times in ms; " if workload != "schedtree" else ""
        print(
            f"{workload}: {units}quantum in ticks; dispatch and switch cover the whole boot"
        )
        show("policy", ["quantum", *HEADERS[workload], "dispatch", "switch"])
    logs: list[str] = []
    # 按命令行指定顺序核对实际加载的策略。截取到内存检查完成处，排除下一次启动前的无关输出。
    for policy, boot in zip(policies, boots, strict=True):
        before, end, _ = boot.partition("init check memory pass.")
        log = before + end
        if log.splitlines()[0].lower() != f"sched class: {policy}_scheduler":
            raise ValueError(f"expected {policy}, got {boot.splitlines()[0]}")
        try:
            row = values(workload, log)
        except ValueError as exc:
            raise ValueError(f"{policy}: {exc}\n{log}") from exc
        logs.append(log)
        if not raw:
            show(policy, row)
    return "\n".join(logs) + "\n"


# 普通模式打印便于横向比较的表格。--raw 输出测量原文，--save 另外把这份原文保存到文件。
def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--raw", action="store_true", help="print the measured serial sections"
    )
    parser.add_argument(
        "--save", type=Path, help="save the exact samples used for this table"
    )
    parser.add_argument("workload", choices=HEADERS)
    parser.add_argument("policies", nargs="+")
    args = parser.parse_args()
    # 读取标准输入并消除串口常见的回车符，让不同平台上的逐行匹配结果一致。
    try:
        serial = summarize(
            args.workload, args.policies, args.raw, sys.stdin.read().replace("\r", "")
        )
    except ValueError as exc:
        raise SystemExit(f"{args.workload}: {exc}") from exc
    # 可以把生成表格用到的原始样本保存到文件，或直接输出供后续复核。
    if args.save:
        args.save.write_text(serial, encoding="utf-8")
    if args.raw:
        sys.stdout.write(serial)


if __name__ == "__main__":
    main()

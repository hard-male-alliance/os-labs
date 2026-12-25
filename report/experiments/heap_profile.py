"""在临时的 64 位 RISC-V 内核中测量课程初始版和提交版斜堆的开销。

按报告中的命令从标准输入传入初始版头文件。提交版内核仍使用两页栈。
只有加了测量代码的副本会扩大启动栈，让两种实现中栈用量较大的那种也能完成。
"""

import shutil
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[2]

# 启动时中断已关闭。先在当前栈指针下方 128 KiB 写满相同标记，再执行合并。
# 从低地址往回检查，首个被改写的位置反映最深写到了哪里，不能把这个距离当成某一次调用的栈帧大小。
BEGIN = r"""
    uintptr_t sp;
    asm volatile("mv %0,sp" : "=r"(sp) :: "memory");
    volatile uint64_t *low = (volatile uint64_t *)(sp - 131072);
    volatile uint64_t *top = (volatile uint64_t *)sp;
    for (volatile uint64_t *cur = low; cur < top; cur++)
        *cur = 0xdecafbadabad1deaULL;
    uint64_t mark = rdinstret();
    ready(&jobs[COUNT - 1]);
    uint64_t cost = rdinstret() - mark;
    while (low < top && *low == 0xdecafbadabad1deaULL)
        low++;
    cprintf("merge: spine=%u stack_delta_bytes=%llu instret_delta=%llu\n", length, sp - (uintptr_t)low, cost);
"""
# 下面这段 C 代码会放进回放程序。创建 n 个候选进程，运行五万轮选择，用完成指令数的差值衡量开销。
# 将每轮序号乘以获选进程号再求和，用于检查换了堆实现后选人顺序是否仍然一致。
TRIAL = r"""
static void measure(unsigned int n)
{
    struct proc_struct *jobs = kmalloc(n * sizeof(*jobs));
    assert(jobs);
    memset(jobs, 0, n * sizeof(*jobs));
    reset(&stride_sched_class);
    for (unsigned int i = 0; i < n; i++)
    {
        jobs[i].pid = i + 1;
        jobs[i].lab6_priority = i % 5 + 1;
        list_init(&jobs[i].run_link);
        ready(&jobs[i]);
    }
    uint64_t mark = rdinstret();
    uint64_t sum = 0;
    for (unsigned int i = 1; i <= 50000; i++)
        sum += (uint64_t)i * rq_dispatch(&queue, policy)->pid;
    uint64_t cost = rdinstret() - mark;
    cprintf("turns: tasks=%u draws=50000 instret_delta=%llu sum=%llu\n", n, cost, sum);
    reset(&stride_sched_class);
    kfree(jobs);
}
"""


# 每个插入点必须只出现一次。如果源码布局改变，明确报错，避免把测量代码插到不相关的位置。
def insert(path: Path, anchor: str, replacement: str) -> None:
    source = path.read_text()
    if source.count(anchor) != 1:
        raise ValueError(f"{path.name}: expected one occurrence of {anchor!r}")
    path.write_text(source.replace(anchor, replacement))


def instrument(directory: Path, header: bytes) -> None:
    # 每种实现都有一份独立的源码副本，跳过原来的编译产物，再换上要测量的头文件。
    shutil.copytree(
        ROOT / "code", directory, ignore=shutil.ignore_patterns("bin", "obj")
    )
    (directory / "libs/skew_heap.h").write_bytes(header)
    # 只在副本中把启动栈扩大到 256 KiB，随后在长右链测试和回放入口插入测量代码。
    insert(directory / "kern/init/entry.S", ".space KSTACKSIZE", ".space 262144")
    replay = directory / "kern/schedule/replay.c"
    insert(replay, "#include <clock.h>", "#include <clock.h>\n#include <riscv.h>")
    insert(replay, "    ready(&jobs[COUNT - 1]);", BEGIN)
    insert(replay, "void sched_replay(void)", TRIAL + "\nvoid sched_replay(void)")
    insert(
        replay,
        "    long_spine();",
        "    long_spine();\n    measure(5);\n    measure(64);\n    measure(1024);",
    )
    build = subprocess.run(
        ["make", "--no-print-directory", "-j8", "REPLAY=1", "PROGRAM=hello"],
        cwd=directory,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        check=False,
    )
    if build.returncode:
        raise RuntimeError(f"instrumented kernel build failed:\n{build.stdout}")


def measure(directory: Path) -> tuple[str, ...]:
    # 让模拟器根据执行的指令数推进时钟，减小开发机负载差异对重复测量的影响。
    result = subprocess.run(
        [
            "qemu-system-riscv64",
            "-machine",
            "virt",
            "-bios",
            "default",
            "-nographic",
            "-kernel",
            "bin/ucore.img",
            "-icount",
            "shift=3,align=off,sleep=off",
        ],
        cwd=directory,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        timeout=60,
        check=False,
    )
    # 预期有一条合并记录和三条不同规模的调度记录。回放和内存检查也都必须成功。
    lines = tuple(
        s for s in result.stdout.splitlines() if s.startswith(("merge:", "turns:"))
    )
    if (
        result.returncode
        or len(lines) != 4
        or "scheduler replay passed." not in result.stdout
        or "init check memory pass." not in result.stdout
    ):
        raise RuntimeError(f"replay failed in {directory.name}:\n{result.stdout}")
    return lines


def main() -> None:
    starter = sys.stdin.buffer.read()
    submitted = (ROOT / "code/libs/skew_heap.h").read_bytes()
    if b"skew_heap_merge" not in starter or starter == submitted:
        raise SystemExit("Pipe the original Lab 6 skew_heap.h into this measurement.")
    scratch = ROOT / ".temp"
    scratch.mkdir(exist_ok=True)
    checksums: set[tuple[str, ...]] = set()
    # 临时目录用完自动删除。每种实现重复三次检查稳定性，再比较两种实现的调度校验值。
    with TemporaryDirectory(dir=scratch, prefix="heap-profile-") as work:
        for label, header in (("starter", starter), ("submitted", submitted)):
            directory = Path(work) / label
            instrument(directory, header)
            samples = [measure(directory) for _ in range(3)]
            if len(set(samples)) != 1:
                raise RuntimeError(f"unexpected icount variation in {label}: {samples}")
            print(f"{label} (3 identical runs)", *samples[0], sep="\n")
            checksums.add(tuple(line.split("sum=")[1] for line in samples[0][1:]))
    if len(checksums) != 1:
        raise RuntimeError(f"dispatch checksums differ: {checksums}")


if __name__ == "__main__":
    main()

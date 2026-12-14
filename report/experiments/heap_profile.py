"""Profile the starter and submitted skew heaps in disposable RV64 kernels.

Pass the starter header on standard input (see report.md). The submitted
kernel keeps its two-page stack. Only these instrumented copies reserve
extra boot-stack space so the deeper of the two melds can finish.
"""

import shutil
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[2]

# Fill 128 KiB below the call site while boot interrupts are masked. The
# lowest overwritten word measures the write watermark, not a frame size.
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


def insert(path: Path, anchor: str, replacement: str) -> None:
    source = path.read_text()
    if source.count(anchor) != 1:
        raise ValueError(f"{path.name}: expected one occurrence of {anchor!r}")
    path.write_text(source.replace(anchor, replacement))


def instrument(directory: Path, header: bytes) -> None:
    shutil.copytree(
        ROOT / "code", directory, ignore=shutil.ignore_patterns("bin", "obj")
    )
    (directory / "libs/skew_heap.h").write_bytes(header)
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

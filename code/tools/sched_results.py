"""Summarize live uCore serial output or recompute tables from saved logs."""

import argparse
import re
import sys
from pathlib import Path
from statistics import mean

HEADERS = {
    "schedmix": ("response", "turn", "wait", "max-wait", "late-S"),
    "schedshare": ("w=1", "w=2", "w=3", "w=4", "w=5", "yield", "busy"),
    "schedtree": ("ticks", "ready"),
}
COUNTERS = re.compile(
    r"scheduler: quantum=(\d+) ticks=(\d+) dispatches=(\d+) switches=(\d+) ready=(\d+)"
)


def mixed(log: str) -> list[str]:
    # Each child reports its own completion time. Averaging the times at which
    # the parent collected statuses would measure wait order instead of policy.
    jobs = re.findall(
        r"^batch [A-E] \d+ \d+ \d+ \d+ (\d+) (\d+) \d+ (-?\d+)$", log, re.MULTILINE
    )
    short = re.search(r"^late S \d+ \d+ \d+ \d+ (\d+) ", log, re.MULTILINE)
    if len(jobs) != 5 or short is None:
        raise ValueError("incomplete batch or late arrival")
    response, turn, wait = [list(map(int, column)) for column in zip(*jobs)]
    return [f"{mean(times):.1f}" for times in (response, turn, wait)] + [
        str(max(wait)),
        short[1],
    ]


def shares(log: str) -> list[str]:
    samples = re.findall(r"cpu_ms=([ 0-9]+)$", log, re.MULTILINE)
    if [len(row.split()) for row in samples] != [5, 2]:
        raise ValueError("incomplete CPU service samples")
    return " ".join(samples).split()


def values(workload: str, log: str) -> list[str]:
    stats = COUNTERS.search(log)
    # QEMU can report a clean SBI shutdown even on a guest panic. Check the
    # complete journey rather than treating the emulator's exit as a pass.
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
    try:
        serial = summarize(
            args.workload, args.policies, args.raw, sys.stdin.read().replace("\r", "")
        )
    except ValueError as exc:
        raise SystemExit(f"{args.workload}: {exc}") from exc
    if args.save:
        args.save.write_text(serial, encoding="utf-8")
    if args.raw:
        sys.stdout.write(serial)


if __name__ == "__main__":
    main()

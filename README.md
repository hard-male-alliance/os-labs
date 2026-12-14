# OS Labs 2026

This repository separates shared tooling from individual course submissions.
The course delivery requirements are in [docs/course-delivery.md](docs/course-delivery.md).

## Lab 6: process scheduling

[Chinese report](report/report.md) · [Prompt specifications](report/prompt.md) ·
[Printable edition](report/lab6.pdf) · [Measurements](report/evidence/) ·
[Scheduler sources](code/kern/schedule/)

On this branch, `make qemu` runs the course `priority` workload with Stride.
Use `make qemu SCHED=rr` to compare RR and `make grade` to run the course tests.
`make replay` checks the policies against controlled scheduling histories.
`make -j8 compare quantum shares stress` runs the live workload matrices and
saves the serial samples used for each table in `code/obj/*-serial.log`.
See the [run guide](report/report.md#run) for the Docker environment and the
[GDB walkthrough](report/report.md#gdb) for one complete preemption.

## Branch layout

- `main`: shared uv configuration, locked Python dependencies, formatting rules,
  Git conventions, course documentation and development helpers. No lab source
  or report is submitted on this branch.
- `milestone/common-base`: annotated Git tag marking the shared starting point.
- `lab1`, `lab2`, ...: one branch per experiment, each created from the milestone,
  not from the preceding lab branch.

Each experiment branch adds:

```text
code/                 # Course source, Makefile and linker script.
report/
  report.md           # Experiment report following the shared template.
  prompt.md           # Actual prompts used for this experiment.
  images/             # Real test screenshots referenced by the report.
```

Reports may start as explicitly marked drafts. Do not claim exercise completion,
passing grader results, or screenshot evidence that has not been produced.

## Start another experiment

```sh
git fetch origin --tags
git switch -c lab2 milestone/common-base
# Add that experiment's source under code/ and its report under report/.
git add code report
git commit -m "feat(lab2): add experiment source and report"
git push -u origin lab2
```

Do not move the milestone tag after it has been published. Later shared changes
belong on `main`; apply them to active experiment branches deliberately. If a
new common baseline is needed, publish a new milestone tag rather than rewriting
the existing tag or silently changing old experiment bases.

## Development

`main` intentionally has no `code/`, so switch to an experiment branch before
building. On an experiment branch:

```sh
uv sync --locked
make
make doctor
make compdb
make qemu
```

The root Makefile dispatches to `code/`; it does not duplicate the course build.
Python targets use `uv run --locked python`. Generated build products, virtual
environments, caches and personal IDE state are not committed.

See [docs/development.md](docs/development.md) for tooling and debugging details
and [docs/course/SUMMARY.md](docs/course/SUMMARY.md) for the course book.

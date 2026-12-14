# Keep the course Makefiles authoritative; this file is a workspace convenience.
# Each lab branch owns code/ according to the course delivery contract.
LAB ?= code
UV ?= uv
# Use the locked project environment unless the caller explicitly overrides it.
PYTHON ?= $(UV) run --locked python

.DEFAULT_GOAL := all
# Top-level goals can request different images in the same code/bin. Each
# sub-make still inherits the jobserver and compiles that image in parallel.
.NOTPARALLEL:
.PHONY: all clean qemu debug gdb grade replay compare quantum shares stress compdb doctor smoke

all clean qemu debug gdb grade replay compare quantum shares stress:
	$(MAKE) -C $(LAB) $(if $(filter all,$@),TARGETS,$@)

build-% run-nox-%:
	$(MAKE) -C $(LAB) $@

# Generate indexing commands from the real build instead of duplicating flags.
compdb:
	$(PYTHON) scripts/compile_commands.py $(LAB)

doctor:
	$(PYTHON) scripts/check_environment.py $(LAB)

# The lab1 kernel intentionally loops forever; the smoke check stops only its QEMU.
smoke: all
	$(PYTHON) scripts/check_environment.py $(LAB) --smoke

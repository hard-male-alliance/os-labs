PROJ	:= lab6
# A single invocation may request several boot configurations. Finish each
# before letting the next recursive make replace bin/kernel and bin/ucore.img.
ifneq ($(word 2,$(MAKECMDGOALS)),)
.NOTPARALLEL:
endif
EMPTY	:=
SPACE	:= $(EMPTY) $(EMPTY)
SLASH	:= /

V       := @

# Select a policy once at boot. An explicit prefix still takes precedence.
GCCPREFIX ?= $(if $(shell command -v riscv64-unknown-elf-gcc),riscv64-unknown-elf-,riscv64-linux-gnu-)
SCHED ?= stride
POLICIES := rr stride fifo sjf srtf hrrn prio mlfq lottery cfs
ifeq ($(filter $(SCHED),$(POLICIES)),)
$(error SCHED must be one of: $(POLICIES))
endif
POLICY := $(if $(filter rr,$(SCHED)),default,$(SCHED))_sched_class
GDB_PORT ?= 1234

# try to infer the correct QEMU
ifndef QEMU
QEMU := qemu-system-riscv64
endif

ifndef SPIKE
SPIKE := spike
endif

# eliminate default suffix rules
.SUFFIXES: .c .S .h

# delete target files if there is an error (or make is interrupted)
.DELETE_ON_ERROR:

# define compiler and flags

HOSTCC		:= gcc
HOSTCFLAGS	:= -Wall -O2

GDB ?= $(if $(shell command -v $(GCCPREFIX)gdb),$(GCCPREFIX)gdb,gdb-multiarch)

CC		:= $(GCCPREFIX)gcc
CFLAGS  := -mcmodel=medany -O2 -std=gnu99 -Wno-unused
CFLAGS	+= -fno-builtin -Wall -nostdinc $(DEFS)
CFLAGS	+= -fno-stack-protector -ffunction-sections -fdata-sections
CFLAGS	+= -g
CTYPE	:= c S

LD      := $(GCCPREFIX)ld
LDFLAGS	:= -m elf64lriscv
LDFLAGS	+= -nostdlib --gc-sections

OBJCOPY := $(GCCPREFIX)objcopy
OBJDUMP := $(GCCPREFIX)objdump

COPY	:= cp
MKDIR   := mkdir -p
MV		:= mv
RM		:= rm -f
AWK		:= awk
SED		:= sed
SH		:= sh
TR		:= tr
TOUCH	:= touch -c

OBJDIR	:= obj
BINDIR	:= bin

ALLOBJS	:=
ALLDEPS	:=
TARGETS	:=

include tools/function.mk

listf_cc = $(call listf,$(1),$(CTYPE))

USER_PREFIX	:= __user_
RUN_PREFIX	:= _binary_$(OBJDIR)_$(USER_PREFIX)

# for cc
add_files_cc = $(call add_files,$(1),$(CC),$(CFLAGS) $(3),$(2),$(4))
create_target_cc = $(call create_target,$(1),$(2),$(3),$(CC),$(CFLAGS))

# for hostcc
add_files_host = $(call add_files,$(1),$(HOSTCC),$(HOSTCFLAGS),$(2),$(3))
create_target_host = $(call create_target,$(1),$(2),$(3),$(HOSTCC),$(HOSTCFLAGS))

cgtype = $(patsubst %.$(2),%.$(3),$(1))
objfile = $(call toobj,$(1))
asmfile = $(call cgtype,$(call toobj,$(1)),o,asm)
outfile = $(call cgtype,$(call toobj,$(1)),o,out)
symfile = $(call cgtype,$(call toobj,$(1)),o,sym)
filename = $(basename $(notdir $(1)))
ubinfile = $(call outfile,$(addprefix $(USER_PREFIX),$(call filename,$(1))))

# for match pattern
match = $(shell echo $(2) | $(AWK) '{for(i=1;i<=NF;i++){if(match("$(1)","^"$$(i)"$$")){exit 1;}}}'; echo $$?)

# >>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>
# include kernel/user

INCLUDE	+= libs/

CFLAGS	+= $(addprefix -I,$(INCLUDE))

LIBDIR	+= libs

$(call add_files_cc,$(call listf_cc,$(LIBDIR)),libs,)

# -------------------------------------------------------------------
# user programs

UINCLUDE	+= user/include/ \
			   user/libs/

USRCDIR		+= user

ULIBDIR		+= user/libs

UCFLAGS		+= $(addprefix -I,$(UINCLUDE))
USER_BINS	:=

$(call add_files_cc,$(call listf_cc,$(ULIBDIR)),ulibs,$(UCFLAGS))
$(call add_files_cc,$(call listf_cc,$(USRCDIR)),uprog,$(UCFLAGS))

UOBJS	:= $(call read_packet,ulibs libs)

define uprog_ld
__user_bin__ := $$(call ubinfile,$(1))
USER_BINS += $$(__user_bin__)
$$(__user_bin__): tools/user.ld
$$(__user_bin__): $$(UOBJS)
$$(__user_bin__): $(1) | $$$$(dir $$$$@)
	$(V)$(LD) $(LDFLAGS) -T tools/user.ld -o $$@ $$(UOBJS) $(1)
	@$(OBJDUMP) -S $$@ > $$(call cgtype,$$<,o,asm)
	@$(OBJDUMP) -t $$@ | sed '1,/SYMBOL TABLE/d; s/ .* / /; /^$$$$/d' > $$(call cgtype,$$<,o,sym)
endef

$(foreach p,$(call read_packet,uprog),$(eval $(call uprog_ld,$(p))))

# -------------------------------------------------------------------
# kernel

KINCLUDE	+= kern/debug/ \
			   kern/driver/ \
			   kern/trap/ \
			   kern/mm/ \
			   kern/libs/ \
			   kern/sync/ \
			   kern/fs/    \
			   kern/process \
			   kern/schedule \
			   kern/syscall

KSRCDIR		+= kern/init \
			   kern/libs \
			   kern/debug \
			   kern/driver \
			   kern/trap \
			   kern/mm \
			   kern/sync \
			   kern/fs    \
			   kern/process \
			   kern/schedule \
			   kern/syscall

KCFLAGS		+= $(addprefix -I,$(KINCLUDE))
KCFLAGS		+= -DSCHED_CLASS=$(POLICY)
ifneq ($(QUANTUM),)
KCFLAGS		+= -DMAX_TIME_SLICE=$(QUANTUM)
endif
ifeq ($(REPLAY),1)
KCFLAGS		+= -DSCHED_REPLAY
endif
ifneq ($(PROGRAM),)
KCFLAGS		+= -DTEST=$(PROGRAM) -DTESTSTART=$(RUN_PREFIX)$(PROGRAM)_out_start -DTESTSIZE=$(RUN_PREFIX)$(PROGRAM)_out_size
endif

$(call add_files_cc,$(call listf_cc,$(KSRCDIR)),kernel,$(KCFLAGS))

KOBJS	= $(call read_packet,kernel libs)

# create kernel target
kernel = $(call totarget,kernel)

$(kernel): tools/kernel.ld

$(kernel): $(KOBJS) $(USER_BINS)
	@echo + ld $@
	$(V)$(LD) $(LDFLAGS) -T tools/kernel.ld -o $@ $(KOBJS) --format=binary $(USER_BINS) --format=default
	@$(OBJDUMP) -S $@ > $(call asmfile,kernel)
	@$(OBJDUMP) -t $@ | $(SED) '1,/SYMBOL TABLE/d; s/ .* / /; /^$$/d' > $(call symfile,kernel)

$(call create_target,kernel)

# -------------------------------------------------------------------

# create ucore.img
UCOREIMG	:= $(call totarget,ucore.img)

# $(UCOREIMG): $(kernel)
#	cd ../../riscv-pk && rm -rf build && mkdir build && cd build && ../configure --prefix=$(RISCV) --host=riscv64-unknown-elf --with-payload=../../labcodes/$(PROJ)/$(kernel)  --disable-fp-emulation && make && cp bbl ../../labcodes/$(PROJ)/$(UCOREIMG)

$(UCOREIMG): $(kernel)
	$(OBJCOPY) $(kernel) --strip-all -O binary $@

$(call create_target,ucore.img)

# >>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>

$(call finish_all)

# Make does not track command-line flags. Change a stamp only when its input
# changes: switching policy or user image must never run the previous ELF,
# and repeating the same invocation should leave the entire build intact.
.PHONY: FORCE
$(OBJDIR)/.policy: config := $(POLICY):$(REPLAY)
$(OBJDIR)/.program: config := $(PROGRAM)
$(OBJDIR)/.slice: config := $(QUANTUM)
$(OBJDIR)/.flags: config := $(CC) $(CFLAGS)
$(OBJDIR)/.policy $(OBJDIR)/.program $(OBJDIR)/.slice $(OBJDIR)/.flags: FORCE | $(OBJDIR)/
	@printf '%s\n' '$(config)' | cmp -s - $@ || printf '%s\n' '$(config)' > $@

$(OBJDIR)/kern/schedule/sched.o: $(OBJDIR)/.policy
$(OBJDIR)/kern/process/proc.o: $(OBJDIR)/.program
$(filter $(OBJDIR)/kern/schedule/%,$(ALLOBJS)): $(OBJDIR)/.slice
$(ALLOBJS): $(OBJDIR)/.flags

IGNORE_ALLDEPS	= clean \
				  dist-clean \
				  grade \
				  touch \
				  print-.+ \
				  run-.+ \
				  build-.+ \
				  handin

ifeq ($(call match,$(MAKECMDGOALS),$(IGNORE_ALLDEPS)),0)
-include $(ALLDEPS)
endif

# files for grade script

TARGETS: $(TARGETS)

.DEFAULT_GOAL := TARGETS

QEMUOPTS = -machine virt -nographic -bios default -kernel $(UCOREIMG) $(QEMU_EXTRA)

.PHONY: qemu spike debug gdb replay compare quantum shares stress
qemu: $(UCOREIMG)
	$(V)$(QEMU) $(QEMUOPTS)

debug: $(UCOREIMG)
	$(V)$(QEMU) $(QEMUOPTS) -gdb tcp:127.0.0.1:$(GDB_PORT) -S

gdb:
	$(GDB) \
    -ex 'file bin/kernel' \
    -ex 'set arch riscv:rv64' \
    -ex 'target remote 127.0.0.1:$(GDB_PORT)'

spike: $(UCOREIMG)
	$(V)$(SPIKE) $(UCOREIMG)

MAKEOPTS	:= --quiet --no-print-directory

run-%: build-%
	$(V)$(SPIKE) $(UCOREIMG)

run-nox-%: build-%
	$(V)$(QEMU) $(QEMUOPTS)

build-%:
	$(V)$(MAKE) $(MAKEOPTS) PROGRAM=$* TARGETS

replay:
	$(V)$(MAKE) $(MAKEOPTS) REPLAY=1 PROGRAM=hello qemu

# Grouped measurements use a fixed guest instruction clock. Both the single
# qemu target and the course grader keep the regular wall-clock default.
# Expand the comma-separated clock spec *after* make parses or's arguments.
ICOUNT := -icount shift=3,align=off,sleep=off
MEASURE_CLOCK = $(or $(QEMU_EXTRA),$(ICOUNT))
RESULTS = python3 tools/sched_results.py --save $(OBJDIR)/$@-serial.log $(if $(filter 1,$(RAW)),--raw)

compare: algorithms := $(POLICIES)
compare: workload := schedmix
shares: algorithms := rr stride lottery cfs
shares: workload := schedshare
stress: algorithms := $(POLICIES)
stress: workload := schedtree
compare shares stress:
	$(V)set -e; for policy in $(algorithms); do \
		$(MAKE) $(MAKEOPTS) SCHED=$$policy PROGRAM=$(workload) QEMU_EXTRA='$(MEASURE_CLOCK)' qemu; \
	done | $(RESULTS) $(workload) $(algorithms)

QUANTA := 1 5 10
quantum:
	$(V)set -e; for q in $(QUANTA); do \
		$(MAKE) $(MAKEOPTS) SCHED=rr QUANTUM=$$q PROGRAM=schedmix QEMU_EXTRA='$(MEASURE_CLOCK)' qemu; \
	done | $(RESULTS) schedmix $(foreach q,$(QUANTA),rr)

.PHONY: grade touch

GRADE_GDB_IN	:= .gdb.in
GRADE_QEMU_OUT	:= .qemu.out
HANDIN			:= proj$(PROJ)-handin.tar.gz

TOUCH_FILES		:= kern/process/proc.c

grade:
	$(V)$(MKDIR) ../.temp
	$(V)set -eu; grade_dir=$$(mktemp -d ../.temp/lab6-grade.XXXXXX); \
	trap 'rm -rf "$$grade_dir"' EXIT; \
	tar --exclude=./obj --exclude=./bin -cf "$$grade_dir/source.tar" .; \
	tar -C "$$grade_dir" -xf "$$grade_dir/source.tar"; \
	python3 tools/inject.py "$$grade_dir"; \
	(cd "$$grade_dir" && $(SH) tools/grade.sh)

touch:
	$(V)$(foreach f,$(TOUCH_FILES),$(TOUCH) $(f))

print-%:
	@echo $($(shell echo $(patsubst print-%,%,$@) | $(TR) [a-z] [A-Z]))

.PHONY: clean dist-clean handin packall tags
clean:
	$(V)$(RM) $(GRADE_GDB_IN) $(GRADE_QEMU_OUT) cscope* tags
	-$(RM) -r $(OBJDIR) $(BINDIR)

dist-clean: clean
	-$(RM) $(HANDIN)

handin: packall
	@echo Please visit http://learn.tsinghua.edu.cn and upload $(HANDIN). Thanks!

packall: clean
	@$(RM) -f $(HANDIN)
	@tar -czf $(HANDIN) `find . -type f -o -type d | grep -v '^\.*$$' | grep -vF '$(HANDIN)'`

tags:
	@echo TAGS ALL
	$(V)rm -f cscope.files cscope.in.out cscope.out cscope.po.out tags
	$(V)find . -type f -name "*.[chS]" >cscope.files
	$(V)cscope -bq 
	$(V)ctags -L cscope.files

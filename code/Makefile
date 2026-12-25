PROJ	:= lab6
# 一次 make 可能要求启动多种配置。不同配置会覆盖同一个 bin/kernel 和 bin/ucore.img，
# 因此先完成前一组目标，再让下一个子构建替换镜像。
ifneq ($(word 2,$(MAKECMDGOALS)),)
.NOTPARALLEL:
endif
EMPTY	:=
SPACE	:= $(EMPTY) $(EMPTY)
SLASH	:= /

V       := @

# 交叉编译器在开发机上生成 RISC-V 机器码。显式指定的 GCCPREFIX 优先，否则依次查找可用工具链。
GCCPREFIX ?= $(if $(shell command -v riscv64-unknown-elf-gcc),riscv64-unknown-elf-,riscv64-linux-gnu-)
# 通过 SCHED 选定本次启动的调度策略。默认用步长调度，make qemu SCHED=rr 可改为时间片轮转。
SCHED ?= stride
POLICIES := rr stride fifo sjf srtf hrrn prio mlfq lottery cfs
ifeq ($(filter $(SCHED),$(POLICIES)),)
$(error SCHED must be one of: $(POLICIES))
endif
# 把策略简称换成内核中的函数表名。轮转调度沿用课程的 default_sched_class 名称。
POLICY := $(if $(filter rr,$(SCHED)),default,$(SCHED))_sched_class
GDB_PORT ?= 1234

# 未指定模拟器时使用能模拟 64 位 RISC-V 整机的 QEMU。
ifndef QEMU
QEMU := qemu-system-riscv64
endif

ifndef SPIKE
SPIKE := spike
endif

# 限定编译规则使用的后缀，主要处理 C 源文件、汇编文件和头文件。
.SUFFIXES: .c .S .h

# 命令失败或构建被打断时删除不完整的目标，防止下次误以为已经构建好。
.DELETE_ON_ERROR:

# HOSTCC 生成在开发机上运行的程序，CC 生成模拟器内运行的程序。编译选项还会保留调试信息。

HOSTCC		:= gcc
HOSTCFLAGS	:= -Wall -O2

GDB ?= $(if $(shell command -v $(GCCPREFIX)gdb),$(GCCPREFIX)gdb,gdb-multiarch)

CC		:= $(GCCPREFIX)gcc
CFLAGS  := -mcmodel=medany -O2 -std=gnu99 -Wno-unused
CFLAGS	+= -fno-builtin -Wall -nostdinc $(DEFS)
CFLAGS	+= -fno-stack-protector -ffunction-sections -fdata-sections
CFLAGS	+= -g
CTYPE	:= c S

# 链接器把目标文件合成可执行文件。objcopy 提取原始镜像，objdump 用来查看汇编和符号。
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

# 从公共模板读入生成依赖文件、编译、分组和链接等操作。
include tools/function.mk

listf_cc = $(call listf,$(1),$(CTYPE))

USER_PREFIX	:= __user_
RUN_PREFIX	:= _binary_$(OBJDIR)_$(USER_PREFIX)

# 目标平台使用的编译模板。把交叉编译器和通用选项作为默认参数传入。
add_files_cc = $(call add_files,$(1),$(CC),$(CFLAGS) $(3),$(2),$(4))
create_target_cc = $(call create_target,$(1),$(2),$(3),$(CC),$(CFLAGS))

# 开发机辅助程序使用本机编译器。
add_files_host = $(call add_files,$(1),$(HOSTCC),$(HOSTCFLAGS),$(2),$(3))
create_target_host = $(call create_target,$(1),$(2),$(3),$(HOSTCC),$(HOSTCFLAGS))

# 将同一份源码换算成目标文件、反汇编清单和符号表等不同产物的名字。
cgtype = $(patsubst %.$(2),%.$(3),$(1))
objfile = $(call toobj,$(1))
asmfile = $(call cgtype,$(call toobj,$(1)),o,asm)
outfile = $(call cgtype,$(call toobj,$(1)),o,out)
symfile = $(call cgtype,$(call toobj,$(1)),o,sym)
filename = $(basename $(notdir $(1)))
ubinfile = $(call outfile,$(addprefix $(USER_PREFIX),$(call filename,$(1))))

# 检查请求的构建目标是否符合给出的模式，用来决定本轮是否需要读取依赖文件。
match = $(shell echo $(2) | $(AWK) '{for(i=1;i<=NF;i++){if(match("$(1)","^"$$(i)"$$")){exit 1;}}}'; echo $$?)

# 内核和用户程序共用的头文件、库函数，都从 libs 目录取得。

INCLUDE	+= libs/

CFLAGS	+= $(addprefix -I,$(INCLUDE))

LIBDIR	+= libs

$(call add_files_cc,$(call listf_cc,$(LIBDIR)),libs,)

# 用户程序与用户库分组编译，避免把不同程序各自的 main 链接到一起。

UINCLUDE	+= user/include/ \
			   user/libs/

USRCDIR		+= user

ULIBDIR		+= user/libs

UCFLAGS		+= $(addprefix -I,$(UINCLUDE))
USER_BINS	:=

$(call add_files_cc,$(call listf_cc,$(ULIBDIR)),ulibs,$(UCFLAGS))
$(call add_files_cc,$(call listf_cc,$(USRCDIR)),uprog,$(UCFLAGS))

UOBJS	:= $(call read_packet,ulibs libs)

# 每个用户程序单独链接一次，同时导出反汇编清单和符号表。模板中的双美元符号让变量延后展开。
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

# 内核头文件的搜索路径与需要编译的源码目录分开列出。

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

# 用编译宏传入策略、时间片和回放开关。指定 PROGRAM 时还要告诉加载器用户程序的起点和长度。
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

# 链接内核时把所有用户可执行文件作为二进制数据嵌入，启动时可直接从内存加载选定的程序。
kernel = $(call totarget,kernel)

$(kernel): tools/kernel.ld

$(kernel): $(KOBJS) $(USER_BINS)
	@echo + ld $@
	$(V)$(LD) $(LDFLAGS) -T tools/kernel.ld -o $@ $(KOBJS) --format=binary $(USER_BINS) --format=default
	@$(OBJDUMP) -S $@ > $(call asmfile,kernel)
	@$(OBJDUMP) -t $@ | $(SED) '1,/SYMBOL TABLE/d; s/ .* / /; /^$$/d' > $(call symfile,kernel)

$(call create_target,kernel)


# 制作给模拟器启动的 ucore.img，保留 bin/kernel 供调试器查看符号。
UCOREIMG	:= $(call totarget,ucore.img)

# 旧方案会在 riscv-pk 里把内核打包进引导程序 bbl。本实验直接提取原始二进制镜像，使用默认固件启动。

$(UCOREIMG): $(kernel)
	$(OBJCOPY) $(kernel) --strip-all -O binary $@

$(call create_target,ucore.img)

# 收集前面登记的所有目录和依赖文件。

$(call finish_all)

# make 通常只比较文件时间，不知道命令行参数变了。把策略、用户程序、时间片和编译选项分别记入文件，
# 只有内容变化才更新时间。这样换策略时相关文件会重编译，重复相同命令又不会白做一遍。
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

# 清理、查询变量或转交给子构建时跳过依赖文件，避免尚未开始就触发不必要的编译。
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

# 默认目标会生成内核和镜像，评分脚本也使用这些产物。

TARGETS: $(TARGETS)

.DEFAULT_GOAL := TARGETS

# 用虚拟开发板 virt 和默认固件启动，将串口接到终端。额外的模拟器参数由 QEMU_EXTRA 传入。
QEMUOPTS = -machine virt -nographic -bios default -kernel $(UCOREIMG) $(QEMU_EXTRA)

.PHONY: qemu spike debug gdb replay compare quantum shares stress
qemu: $(UCOREIMG)
	$(V)$(QEMU) $(QEMUOPTS)

# 调试时先让模拟器在启动处暂停，再在另一终端运行 make gdb 连接到同一端口。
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

# 百分号匹配具体程序名。例如 build-hello 中的 hello 会作为 PROGRAM 的值传给子构建。
build-%:
	$(V)$(MAKE) $(MAKEOPTS) PROGRAM=$* TARGETS

# 回放预设的调度事件，核对结果后再启动简短的 hello 用户程序。
replay:
	$(V)$(MAKE) $(MAKEOPTS) REPLAY=1 PROGRAM=hello qemu

# 分组测量按模拟执行的指令数推进虚拟时钟，便于重复对照。单次 qemu 和课程评分默认使用普通计时。
# 时钟参数中有逗号，先让 make 解析完 or 的参数，再展开 ICOUNT，避免逗号被当作函数参数分隔符。
ICOUNT := -icount shift=3,align=off,sleep=off
MEASURE_CLOCK = $(or $(QEMU_EXTRA),$(ICOUNT))
RESULTS = python3 tools/sched_results.py --save $(OBJDIR)/$@-serial.log $(if $(filter 1,$(RAW)),--raw)

# compare 比较长短作业的响应，shares 比较分到的处理器时间，stress 验证多进程下的隔离和回收。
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

# 固定使用轮转，对比每片 1、5、10 拍，其他工作负载保持一致。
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

# 每轮评分在独立临时目录里复制源码、插入测试、执行脚本。退出时删除副本，原始文件不受影响。
grade:
	$(V)$(MKDIR) ../.temp
	$(V)set -eu; grade_dir=$$(mktemp -d ../.temp/lab6-grade.XXXXXX); \
	trap 'rm -rf "$$grade_dir"' EXIT; \
	tar --exclude=./obj --exclude=./bin -cf "$$grade_dir/source.tar" .; \
	tar -C "$$grade_dir" -xf "$$grade_dir/source.tar"; \
	python3 tools/inject.py "$$grade_dir"; \
	(cd "$$grade_dir" && $(SH) tools/grade.sh)

# 更新相关源码的修改时间，使下一次构建重新编译它。
touch:
	$(V)$(foreach f,$(TOUCH_FILES),$(TOUCH) $(f))

# 例如 make print-cc 会查询并打印变量 CC，环境检查脚本通过这种方式获知工具名。
print-%:
	@echo $($(shell echo $(patsubst print-%,%,$@) | $(TR) [a-z] [A-Z]))

# 清除构建和调试产物。dist-clean 还会移除打包文件。
.PHONY: clean dist-clean handin packall tags
clean:
	$(V)$(RM) $(GRADE_GDB_IN) $(GRADE_QEMU_OUT) cscope* tags
	-$(RM) -r $(OBJDIR) $(BINDIR)

dist-clean: clean
	-$(RM) $(HANDIN)

# 打包前先清理生成文件。handin 只打印提交提示，不会自动上传。
handin: packall
	@echo Please visit http://learn.tsinghua.edu.cn and upload $(HANDIN). Thanks!

packall: clean
	@$(RM) -f $(HANDIN)
	@tar -czf $(HANDIN) `find . -type f -o -type d | grep -v '^\.*$$' | grep -vF '$(HANDIN)'`

# 为代码浏览工具生成索引，便于按函数名查找定义和调用位置。
tags:
	@echo TAGS ALL
	$(V)rm -f cscope.files cscope.in.out cscope.out cscope.po.out tags
	$(V)find . -type f -name "*.[chS]" >cscope.files
	$(V)cscope -bq 
	$(V)ctags -L cscope.files

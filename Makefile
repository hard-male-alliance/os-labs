# 从仓库根目录进入实验构建。具体规则由实验目录中的 Makefile 定义，默认目录是 code。
LAB ?= code
UV ?= uv
# Python 工具默认使用项目锁定的依赖版本，也可在调用时显式指定解释器。
PYTHON ?= $(UV) run --locked python

.DEFAULT_GOAL := all
# 多个顶层目标可能在同一 code/bin 目录生成不同镜像，按顺序执行以免相互覆盖。
# 每个子构建仍能继承 make 的并行额度，并行编译同一镜像中的多个文件。
.NOTPARALLEL:
.PHONY: all clean qemu debug gdb grade replay compare quantum shares stress compdb doctor smoke

# 把目标名转交给实验目录，根目录的 all 对应实验目录的 TARGETS。
all clean qemu debug gdb grade replay compare quantum shares stress:
	$(MAKE) -C $(LAB) $(if $(filter all,$@),TARGETS,$@)

# 百分号可以替换为用户程序名，例如 make run-nox-hello。
build-% run-nox-%:
	$(MAKE) -C $(LAB) $@

# 从实际构建命令生成编辑器索引所需的编译数据库，避免维护两套编译选项。
compdb:
	$(PYTHON) scripts/compile_commands.py $(LAB)

# 分别检查交叉编译器、模拟器和调试器是否可用。
doctor:
	$(PYTHON) scripts/check_environment.py $(LAB)

# 轻量启动检查只确认是否打印了启动信息。早期实验可能一直循环，超时后只停止检查脚本启动的模拟器。
smoke: all
	$(PYTHON) scripts/check_environment.py $(LAB) --smoke

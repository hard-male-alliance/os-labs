FROM debian:trixie-slim

# 在容器里安装构建、模拟和调试工具。交叉编译器生成实验机器的指令，QEMU 在开发机上模拟它运行。
RUN apt-get update \
    && apt-get install -y --no-install-recommends \
       make gcc gcc-riscv64-unknown-elf binutils-riscv64-unknown-elf \
       qemu-system-misc opensbi gdb-multiarch python3 \
    && rm -rf /var/lib/apt/lists/*

# 在挂载的工作目录执行实验命令，容器退出后源码仍由外部工作区保存。
WORKDIR /workspace
CMD ["bash"]

#ifndef __LIBS_ELF_H__
#define __LIBS_ELF_H__

#include <defs.h>

#define ELF_MAGIC   0x464C457FU  // 文件开头依次为 0x7F 和字符 E、L、F，按小端整数读取

// ELF 是一种可执行文件格式。文件头告诉加载器要在哪种机器上运行、从哪里开始、如何找到各段。
struct elfhdr {
    uint32_t e_magic;      // 用固定标识识别文件格式，必须等于 ELF_MAGIC
    uint8_t e_elf[12];     // 其余标识字节，包括位数和字节序
    uint16_t e_type;       // 文件类型，1 可重定位，2 可执行，3 共享对象，4 进程转储
    uint16_t e_machine;    // 目标机器编号，本实验 RISC-V 为 243
    uint32_t e_version;    // 格式版本，当前为 1
    uint64_t e_entry;      // 可执行程序第一条指令的虚拟地址
    uint64_t e_phoff;      // 程序头表在文件中的字节偏移，没有则为零
    uint64_t e_shoff;      // 节头表在文件中的字节偏移，没有则为零
    uint32_t e_flags;      // 由目标体系结构解释的标志
    uint16_t e_ehsize;     // 本文件头的字节数
    uint16_t e_phentsize;  // 每个程序头的字节数
    uint16_t e_phnum;      // 程序头的个数
    uint16_t e_shentsize;  // 每个节头的字节数
    uint16_t e_shnum;      // 节头的个数
    uint16_t e_shstrndx;   // 存放节名字符串的节在表中的下标
};

// 一个程序头描述一段内容应如何装入内存。装载时从文件偏移处读数据，写到指定虚拟地址。
struct proghdr {
    uint32_t p_type;    // 段类型，如可加载段、动态链接信息等
    uint32_t p_flags;   // 读、写、执行权限的组合
    uint64_t p_offset;  // 该段在文件中的起始字节偏移
    uint64_t p_va;      // 映射到的虚拟地址
    uint64_t p_pa;      // 物理地址，本实验加载时不用
    uint64_t p_filesz;  // 该段在文件中的字节数
    uint64_t p_memsz;   // 装入内存后的字节数，多出的部分清零，如未初始化数据区
    uint64_t p_align;   // 对齐要求，常与页大小有关
};

// 程序头类型为 ELF_PT_LOAD 时，加载器才需要把这段内容映射到内存。
#define ELF_PT_LOAD                     1

// 权限位分别表示可执行、可写、可读，可组合使用。
#define ELF_PF_X                        1
#define ELF_PF_W                        2
#define ELF_PF_R                        4

#endif  /* 头文件保护结束，宏名为 __LIBS_ELF_H__ */


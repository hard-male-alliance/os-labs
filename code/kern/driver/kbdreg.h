#ifndef __KERN_DRIVER_KBDREG_H__
#define __KERN_DRIVER_KBDREG_H__

// 方向键、翻页键等特殊按键的内部编码。当前实验通过固件读控制台，不直接使用下面的传统键盘端口。
#define KEY_HOME            0xE0
#define KEY_END             0xE1
#define KEY_UP              0xE2
#define KEY_DN              0xE3
#define KEY_LF              0xE4
#define KEY_RT              0xE5
#define KEY_PGUP            0xE6
#define KEY_PGDN            0xE7
#define KEY_INS             0xE8
#define KEY_DEL             0xE9


// 以下定义来自 NetBSD 的 i8042reg.h 和 kbdreg.h。读、写同一个端口号可以有不同含义。

#define KBSTATP             0x64  // 读控制器状态
#define KBS_DIB             0x01  // 输出缓冲区有数据可读
#define KBS_IBF             0x02  // 输入缓冲区已满
#define KBS_WARM            0x04  // 系统状态标志，指示热启动状态
#define BS_OCMD             0x08  // 上次写入的是命令
#define KBS_NOSEC           0x10  // 安全锁未启用
#define KBS_TERR            0x20  // 发送出错
#define KBS_RERR            0x40  // 接收出错
#define KBS_PERR            0x80  // 奇偶校验出错

#define KBCMDP              0x64  // 向键盘控制器写命令
#define KBC_RAMREAD         0x20  // 读控制器内部存储器
#define KBC_RAMWRITE        0x60  // 写控制器内部存储器
#define KBC_AUXDISABLE      0xa7  // 禁用辅助端口
#define KBC_AUXENABLE       0xa8  // 启用辅助端口
#define KBC_AUXTEST         0xa9  // 测试辅助端口
#define KBC_KBDECHO         0xd2  // 模拟键盘端口送回数据
#define KBC_AUXECHO         0xd3  // 模拟辅助端口送回数据
#define KBC_AUXWRITE        0xd4  // 向辅助端口写入数据
#define KBC_SELFTEST        0xaa  // 启动控制器自检
#define KBC_KBDTEST         0xab  // 测试键盘端口
#define KBC_KBDDISABLE      0xad  // 禁用键盘端口
#define KBC_KBDENABLE       0xae  // 启用键盘端口
#define KBC_PULSE0          0xfe  // 让输出位 0 产生脉冲
#define KBC_PULSE1          0xfd  // 让输出位 1 产生脉冲
#define KBC_PULSE2          0xfb  // 让输出位 2 产生脉冲
#define KBC_PULSE3          0xf7  // 让输出位 3 产生脉冲

#define KBDATAP             0x60  // 读取键盘数据
#define KBOUTP              0x60  // 写入键盘数据

// 读写控制器的命令字节。下面的各个位分别控制一项功能。
#define K_RDCMDBYTE         0x20
#define K_LDCMDBYTE         0x60

#define KC8_TRANS           0x40  // 转换成旧式按键扫描码
#define KC8_MDISABLE        0x20  // 禁用鼠标
#define KC8_KDISABLE        0x10  // 禁用键盘
#define KC8_IGNSEC          0x08  // 忽略安全锁
#define KC8_CPU             0x04  // 保护模式复位后的系统标志
#define KC8_MENABLE         0x02  // 允许鼠标中断
#define KC8_KENABLE         0x01  // 允许键盘中断
#define CMDBYTE             (KC8_TRANS|KC8_CPU|KC8_MENABLE|KC8_KENABLE)

// 发给键盘本身的命令。扫描码是键盘报告按键动作的数字编码。
#define KBC_RESET           0xFF  // 复位键盘
#define KBC_RESEND          0xFE  // 要求键盘重发上一个字节
#define KBC_SETDEFAULT      0xF6  // 恢复上电默认设置
#define KBC_DISABLE         0xF5  // 恢复默认设置并停止扫描按键
#define KBC_ENABLE          0xF4  // 开启按键扫描
#define KBC_TYPEMATIC       0xF3  // 设置按住键时重复输入的速率和延迟
#define KBC_SETTABLE        0xF0  // 选择扫描码表
#define KBC_MODEIND         0xED  // 设置键盘上的状态指示灯
#define KBC_ECHO            0xEE  // 要求键盘回送应答

// 键盘返回给主机的应答和按键序列标记。
#define KBR_EXTENDED        0xE0  // 扩展键序列的前缀
#define KBR_RESEND          0xFE  // 要求主机重发命令
#define KBR_ACK             0xFA  // 已收到有效命令
#define KBR_OVERRUN         0x00  // 数据过多，缓冲区溢出
#define KBR_FAILURE         0xFD  // 自检失败
#define KBR_BREAK           0xF0  // 松开按键时发出的前缀
#define KBR_RSTDONE         0xAA  // 复位完成
#define KBR_ECHO            0xEE  // 对回送命令的应答

#endif  /* 头文件保护结束，宏名为 __KERN_DRIVER_KBDREG_H__ */


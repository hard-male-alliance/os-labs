#ifndef __LIBS_ERROR_H__
#define __LIBS_ERROR_H__

// 内核错误编号与 printfmt.c 的错误文字表对应。函数常返回负的错误编号，例如内存不足返回 -E_NO_MEM。
#define E_UNSPECIFIED       1   // 未说明或未知的错误
#define E_BAD_PROC          2   // 目标进程不存在或不符合要求
#define E_INVAL             3   // 参数无效
#define E_NO_MEM            4   // 内存不足，无法完成请求
#define E_NO_FREE_PROC      5   // 进程数量已达到上限
#define E_FAULT             6   // 内存访问出错
#define E_SWAP_FAULT        7   // 读写换页存储区出错
#define E_INVAL_ELF         8   // 可执行文件格式无效
#define E_KILLED            9   // 进程被终止
#define E_PANIC             10  // 发生严重错误，无法继续执行
#define E_TIMEOUT           11  // 等待超时
#define E_TOO_BIG           12  // 参数过大
#define E_NO_DEV            13  // 没有这个设备
#define E_NA_DEV            14  // 设备当前不可用
#define E_BUSY              15  // 设备或文件正忙
#define E_NOENT             16  // 文件或目录不存在
#define E_ISDIR             17  // 目标是目录
#define E_NOTDIR            18  // 目标不是目录
#define E_XDEV              19  // 链接跨越了设备边界
#define E_UNIMP             20  // 功能尚未实现
#define E_SEEK              21  // 文件定位操作不合法
#define E_MAX_OPEN          22  // 打开的文件过多
#define E_EXISTS            23  // 文件或目录已经存在
#define E_NOTEMPTY          24  // 目录非空
// 当前允许的最大错误编号，增加错误时记得一起更新。
#define MAXERROR            24

#endif  /* 头文件保护结束，宏名为 __LIBS_ERROR_H__ */


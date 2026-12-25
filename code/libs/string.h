#ifndef __LIBS_STRING_H__
#define __LIBS_STRING_H__

#include <defs.h>

// 下面的字符串以零字节结束。长度按字节计算，不包括结束符，多字节汉字会占多个字节。
size_t strlen(const char *s);
size_t strnlen(const char *s, size_t len);

// 目标在前，来源在后。strncpy 写满 len 个字节，若来源过长，结果末尾可能没有结束符。
char *strcpy(char *dst, const char *src);
char *strncpy(char *dst, const char *src, size_t len);

// 比较结果看正负号，零表示所比较的内容相同。
int strcmp(const char *s1, const char *s2);
int strncmp(const char *s1, const char *s2, size_t n);

// 找不到字符时，strchr 返回空指针，strfind 返回指向末尾结束符的指针。
char *strchr(const char *s, char c);
char *strfind(const char *s, char c);
long strtol(const char *s, char **endptr, int base);

// 这组函数按指定字节数操作原始内存，中途遇到零也继续。源和目标可能重叠时用 memmove。
void *memset(void *s, char c, size_t n);
void *memmove(void *dst, const void *src, size_t n);
void *memcpy(void *dst, const void *src, size_t n);
int memcmp(const void *v1, const void *v2, size_t n);

#endif  /* 头文件保护结束，宏名为 __LIBS_STRING_H__ */


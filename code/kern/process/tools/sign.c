#include <stdio.h>
#include <errno.h>
#include <string.h>
#include <sys/stat.h>

// 旧版引导扇区工具，在开发机上运行。它把输入补到一个 512 字节的扇区，末尾写入启动标记。
// 当前 RISC-V 实验由固件启动，正常构建不依赖这种扇区格式。
int
main(int argc, char *argv[]) {
    struct stat st;
    if (argc != 3) {
        fprintf(stderr, "Usage: <input filename> <output filename>\n");
        return -1;
    }
    // 先查文件长度。最后两个字节留给固定标记，所以输入最多占 510 字节。
    if (stat(argv[1], &st) != 0) {
        fprintf(stderr, "Error opening file '%s': %s\n", argv[1], strerror(errno));
        return -1;
    }
    printf("'%s' size: %lld bytes\n", argv[1], (long long)st.st_size);
    if (st.st_size > 510) {
        fprintf(stderr, "%lld >> 510!!\n", (long long)st.st_size);
        return -1;
    }
    // 整个缓冲区先清零，读入文件后剩下的字节就是补齐部分。读取数量不符时直接报告错误。
    char buf[512];
    memset(buf, 0, sizeof(buf));
    FILE *ifp = fopen(argv[1], "rb");
    int size = fread(buf, 1, st.st_size, ifp);
    if (size != st.st_size) {
        fprintf(stderr, "read '%s' error, size is %d.\n", argv[1], size);
        return -1;
    }
    fclose(ifp);
    // 按顺序在扇区末尾写入 0x55 和 0xAA，再检查是否完整输出 512 字节。
    buf[510] = 0x55;
    buf[511] = 0xAA;
    FILE *ofp = fopen(argv[2], "wb+");
    size = fwrite(buf, 1, 512, ofp);
    if (size != 512) {
        fprintf(stderr, "write '%s' error, size is %d.\n", argv[2], size);
        return -1;
    }
    fclose(ofp);
    printf("build 512 bytes boot sector: '%s' success!\n", argv[2]);
    return 0;
}


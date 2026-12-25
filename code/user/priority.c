#include <ulib.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define TOTAL 5
// 这是默认的课程测试。全局时钟超过约定的毫秒数才结束，窗口长于一秒有助于减小短期波动。
#define MAX_TIME  2000
unsigned int acc[TOTAL];
int status[TOTAL];
int pids[TOTAL];

// 用固定次数的简单操作模拟工作。volatile 让编译器保留对 j 的反复读写。
static void
spin_delay(void)
{
     int i;
     volatile int j = 0;
     for (i = 0; i != 200; ++ i)
     {
          j = !j;
     }
}

int
main(void) {
     int i,time;
     memset(pids, 0, sizeof(pids));
     // 父进程先把自己的权重设为 6，再创建五个子进程。每个孩子第一次运行时才设置自己的权重。
     lab6_setpriority(TOTAL + 1);

     for (i = 0; i < TOTAL; i ++) {
          acc[i]=0;
          // fork 在父进程中返回孩子的进程号，在孩子中返回零。因此只有孩子进入下面的计数循环。
          if ((pids[i] = fork()) == 0) {
               lab6_setpriority(i + 1);
               acc[i] = 0;
               while (1) {
                    spin_delay();
                    ++ acc[i];
                    // 每完成 4000 轮才查询一次全局时间，减少系统调用开销。每个孩子把自己的计数作为退出码。
                    if(acc[i]%4000==0) {
                        if((time=gettime_msec())>MAX_TIME) {
                            cprintf("child pid %d, acc %d, time %d\n",getpid(),acc[i],time);
                            exit(acc[i]);
                        }
                    }
               }
               
          }
          if (pids[i] < 0) {
               goto failed;
          }
     }

     cprintf("main: fork ok,now need to wait pids.\n");

     // 父子进程有各自的内存，父进程要靠 waitpid 取得每个孩子的计数，不能直接读取孩子改过的数组。
     for (i = 0; i < TOTAL; i ++) {
         status[i]=0;
         waitpid(pids[i],&status[i]);
         cprintf("main: pid %d, acc %d, time %d\n",pids[i],status[i],gettime_msec()); 
     }
     cprintf("main: wait pids over\n");
     cprintf("sched result:");
     // 以第一个孩子的工作量为 1，先乘 2 再做整数除法来近似四舍五入。
     // 按权重分配时应大致接近 1、2、3、4、5，短期波动和查询间隔都会影响结果。
     for (i = 0; i < TOTAL; i ++)
     {
         cprintf(" %d", (status[i] * 2 / status[0] + 1) / 2);
     }
     cprintf("\n");

     return 0;

// 若创建中途失败，通知已经创建的孩子退出，避免它们继续占用处理器。
failed:
     for (i = 0; i < TOTAL; i ++) {
          if (pids[i] > 0) {
               kill(pids[i]);
          }
     }
     panic("FAIL: T.T\n");
}


#!/bin/sh

# 传入 -v 时显示构建和模拟器的详细输出。默认隐藏这些内容，保留评分摘要。
verbose=false
if [ "x$1" = "x-v" ]; then
    verbose=true
    out=/dev/stdout
    err=/dev/stderr
else
    out=/dev/null
    err=/dev/null
fi

# 优先选择 GNU Make，后面统一通过 make 变量调用。
if gmake --version > /dev/null 2>&1; then
    make=gmake;
else
    make=make;
fi

makeopts="--quiet --no-print-directory -j"

# 从构建规则里查询工具名和文件名，避免在评分脚本中再维护一套路径。
make_print() {
    echo `$make $makeopts print-$1`
}

# 后面会用到的命令行工具，负责计时、匹配输出和处理文本等。
awk='awk'
date='date'
grep='grep'
rm='rm -f'
sed='sed'

# 符号表记录函数名和地址，后面据此定位断点。
sym_table='obj/kernel.sym'

# 从构建配置中取得调试器 GDB 和临时命令文件的位置。
gdb="$(make_print GDB)"

gdb_in="$(make_print GRADE_GDB_IN)"

# 查询模拟器 QEMU 和串口输出文件的路径。
qemu="$(make_print qemu)"

qemu_out="$(make_print GRADE_QEMU_OUT)"

if $qemu -nographic -help | grep -q '^-gdb'; then
    # 每个评分副本用自己目录中的本地套接字通信，类似各自拥有一条独立通道。
    # 这样不会与正在运行的 make debug 或另一份评分脚本争用同一个端口。
    gdbtarget=./.grade.sock
    qemugdb="-gdb unix:$gdbtarget,server=on,wait=off"
else
    gdbport="$(make_print GDB_PORT)"
    gdbtarget="127.0.0.1:$gdbport"
    qemugdb="-s -p $gdbport"
fi

# 默认运行时间限制和单项分值。part 记录本组实得分，带 pos 的变量记录对应满分。
default_timeout=30
default_pts=5

pts=5
part=0
part_pos=0
total=0
total_pos=0

# 把一组测试的得分累加到总分，然后清空这组的计数。
update_score() {
    total=`expr $total + $part`
    total_pos=`expr $total_pos + $part_pos`
    part=0
    part_pos=0
}

get_time() {
    echo `$date +%s.%N 2> /dev/null`
}

show_part() {
    echo "Part $1 Score: $part/$part_pos"
    echo
    update_score
}

# 若有未通过的评分项，除了打印总分还会返回非零退出状态，方便 make 发现失败。
show_final() {
    update_score
    echo "Total Score: $total/$total_pos"
    if [ $total -lt $total_pos ]; then
        exit 1
    fi
}

# 用结束时间减去启动时间，显示本轮测量耗时。
show_time() {
    t1=$(get_time)
    time=$($awk -v start="$t0" -v end="$t1" 'BEGIN { printf "%.1f", end - start }')
    echo "(${time}s)"
}

# 统一打印构建名称、检查项名称和附加说明，便于对照失败信息。
show_build_tag() {
    echo "$1:" | $awk '{printf "%-24s ", $0}'
}

show_check_tag() {
    echo "$1:" | $awk '{printf "  -%-40s  ", $0}'
}

show_msg() {
    echo $1
    shift
    if [ $# -gt 0 ]; then
        echo -e "$@" | awk '{printf "   %s\n", $0}'
        echo
    fi
}

# 通过时实得分和满分一起增加，失败时只增加满分。
pass() {
    show_msg OK "$@"
    part=`expr $part + $pts`
    part_pos=`expr $part_pos + $pts`
}

fail() {
    show_msg WRONG "$@"
    part_pos=`expr $part_pos + $pts`
}

run_qemu() {
    # 将串口输出写到 qemu_out 文件。如果指定了断点函数，用 -S 让模拟器先暂停，
    # 等调试器连上再运行。ulimit 限制的是模拟器可用的处理器时间。
    qemuextra=
    if [ "$brkfun" ]; then
        qemuextra="-S $qemugdb"
    fi

    if [ -z "$timeout" ] || [ $timeout -le 0 ]; then
        timeout=$default_timeout;
    fi

    # 在后台启动模拟器，立即保存它的进程号，稍后只停止这一实例。
    t0=$(get_time)
    (
        ulimit -t $timeout
        exec $qemu -nographic $qemuopts -serial file:$qemu_out -monitor null -no-reboot $qemuextra
    ) > $out 2> $err &
    pid=$!

    # 等待模拟器启动并准备好调试连接。
    sleep 1

    if [ -n "$brkfun" ]; then
        # 从符号表中取出目标函数的地址，生成连接、设置断点和继续执行的调试命令。
        brkaddr=`$grep " $brkfun\$" $sym_table | $sed -e's/ .*$//g'`
        brkaddr_phys=`echo $brkaddr | sed "s/^c0/00/g"`
        (
            echo "target remote $gdbtarget"
            echo "break *0x$brkaddr"
            if [ "$brkaddr" != "$brkaddr_phys" ]; then
                echo "break *0x$brkaddr_phys"
            fi
            echo "continue"
        ) > $gdb_in

        $gdb -batch -nx -x $gdb_in > /dev/null 2>&1

        # 某些系统上退出 GDB 后模拟器还会继续运行，因此显式结束刚才启动的进程。
        kill $pid > /dev/null 2>&1
    fi
}

build_run() {
    # 第一个参数用于显示测试名，后面的参数交给构建工具。DEBUG_GRADE 让内核结束测试后进入监视器。
    show_build_tag "$1"
    shift

    if $verbose; then
        echo "$make $@ ..."
    fi
    $make $makeopts $@ 'DEFS+=-DDEBUG_GRADE' > $out 2> $err

    if [ $? -ne 0 ]; then
        echo $make $@ failed
        exit 1
    fi

    # 启动模拟器并保存串口输出，打印耗时，再按用例名称备份日志。
    run_qemu

    show_time

    cp $qemu_out .`echo $tag | tr '[:upper:]' '[:lower:]' | sed 's/ /_/g'`.log
}

check_result() {
    # 依次传入检查项名称、检查函数和它需要的参数。
    show_check_tag "$1"
    shift

    # 后台运行时输出文件可能尚未写入，稍等后再判断是否真的没有输出。
    if [ ! -s $qemu_out ]; then
        sleep 4
    fi

    if [ ! -s $qemu_out ]; then
        fail > /dev/null
        echo 'no $qemu_out'
    else
        check=$1
        shift
        $check "$@"
    fi
}

# 默认查找固定文本。感叹号表示下一条不能出现，短横线表示下一条要用扩展正则表达式匹配整行。
check_regexps() {
    okay=yes
    not=0
    reg=0
    error=
    for i do
        if [ "x$i" = "x!" ]; then
            not=1
        elif [ "x$i" = "x-" ]; then
            reg=1
        else
            if [ $reg -ne 0 ]; then
                $grep '-E' "^$i\$" $qemu_out > /dev/null
            else
                $grep '-F' "$i" $qemu_out > /dev/null
            fi
            # found 为 1 表示找到了，not 为 1 表示不应找到。两个值相等恰好是失败的两种情况。
            found=$(($? == 0))
            if [ $found -eq $not ]; then
                if [ $found -eq 0 ]; then
                    msg="!! error: missing '$i'"
                else
                    msg="!! error: got unexpected line '$i'"
                fi
                okay=no
                if [ -z "$error" ]; then
                    error="$msg"
                else
                    error="$error\n$msg"
                fi
            fi
            # 修饰标记只影响紧随其后的那一条检查，下一条恢复默认规则。
            not=0
            reg=0
        fi
    done
    if [ "$okay" = "yes" ]; then
        pass
    else
        fail "$error"
        if $verbose; then
            exit 1
        fi
    fi
}

run_test() {
    # 依次解析可选的 -tag 标签、-prog 程序名、-D 编译宏和 -check 检查函数，其余参数用作检查条件。
    tag=
    prog=
    check=check_regexps
    while true; do
        select=
        case $1 in
            -tag|-prog)
                select=`expr substr $1 2 ${#1}`
                eval $select='$2'
                ;;
        esac
        if [ -z "$select" ]; then
            break
        fi
        shift
        shift
    done
    defs=
    while expr "x$1" : "x-D.*" > /dev/null; do
        defs="DEFS+='$1' $defs"
        shift
    done
    if [ "x$1" = "x-check" ]; then
        check=$2
        shift
        shift
    fi

    # 指定程序时生成对应的构建目标。没指定时通过 touch 让相关代码重新编译。
    if [ -z "$prog" ]; then
        $make $makeopts touch > /dev/null 2>&1
        args="$defs"
    else
        if [ -z "$tag" ]; then
            tag="$prog"
        fi
        args="build-$prog $defs"
    fi

    build_run "$tag" "$args"

    check_result 'check result' "$check" "$@"
}

quick_run() {
    # 简化运行入口。传入用例标签和可选的 -D 宏，只构建和运行，检查步骤留给调用方。
    tag="$1"
    shift
    defs=
    while expr "x$1" : "x-D.*" > /dev/null; do
        defs="DEFS+='$1' $defs"
        shift
    done

    $make $makeopts touch > /dev/null 2>&1
    build_run "$tag" "$defs"
}

quick_check() {
    # 用指定的检查项名称核对已有日志，无须重新启动模拟器。
    tag="$1"
    shift
    check_result "$tag" check_regexps "$@"
}

# 查询内核镜像路径。
osimg=$(make_print ucoreimg)

# 查询预留的交换区镜像路径。本实验不依靠磁盘换页。
swapimg=$(make_print swapimg)

# 使用虚拟开发板 virt，关闭图形窗口并使用默认固件。旧版磁盘启动参数在这里不启用。
qemuopts="-machine virt -nographic -bios default -kernel $osimg"

# 默认在 readline 函数处暂停。进入监视器等待输入时，前面的实验输出已经写出。
brkfun=readline

# 轮转和步长测试各占 10 分，用户程序行为占 30 分，内存与时钟初始化检查占 10 分。
default_check() {
    pts=10
    quick_check 'RR Scheduler'                                  \
    '[Test RR Scheduler] PASS'

    pts=10
    quick_check 'Stride Scheduler'                              \
    '[Test Stride Scheduler] PASS'

    pts=30
    check_regexps "$@"

    pts=10
    quick_check 'check output'                                  \
    'memory management: default_pmm_manager'                    \
    'check_alloc_page() succeeded!'                             \
    'check_pgdir() succeeded!'                                  \
    'check_boot_pgdir() succeeded!'                             \
    'kmalloc_init() succeeded!'                                 \
    'check_vma_struct() succeeded!'                             \
    'check_vmm() succeeded.'                                    \
    '++ setup timer interrupts'
}

# 运行 priority，核对启动、权重设置和回收信息，同时排除用户程序严重错误。
run_test -prog 'priority'      -check default_check             \
        'kernel_execve: pid = 2, name = "priority".'            \
        'main: fork ok,now need to wait pids.'                  \
        'set priority to 5'                                     \
        'set priority to 4'                                     \
        'set priority to 3'                                     \
        'set priority to 2'                                     \
        'set priority to 1'                                     \
        'all user-mode processes have quit.'                    \
        'init check memory pass.'                               \
    ! - 'user panic at .*'


# 打印总分并用退出状态表示是否全部通过。
show_final

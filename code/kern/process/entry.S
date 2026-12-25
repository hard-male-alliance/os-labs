.text
.globl kernel_thread_entry
kernel_thread_entry:  # 内核线程的第一段指令，寄存器由 proc.c 的 kernel_thread 预先准备
	# 把 s1 保存的参数交给第一个参数寄存器 a0，跳到 s0 中的函数地址并记录返回位置。
	move a0, s1
	jalr s0

	# 函数的返回值仍在 a0，直接把它作为退出状态交给 do_exit。
	jal do_exit

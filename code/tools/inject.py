#!/usr/bin/env python3
"""将实验六的评分测试加入临时源码副本。

在调度初始化函数 sched_init 末尾插入测试调用。只依赖函数边界，
无需猜测函数中的赋值、注释、标签或最后一条语句具体怎样写。
"""

import os
import re
import shutil
import sys


def die(message):
    print("[lab6 inject] ERROR: " + message)
    raise SystemExit(1)


if len(sys.argv) != 2:
    die("Usage: inject.py <temporary grading copy>")

root = os.path.abspath(sys.argv[1])
tools = os.path.dirname(os.path.abspath(__file__))


def read_text(path):
    with open(path, "r", encoding="utf-8") as f:
        return f.read()


def write_text(path, text):
    with open(path, "w", encoding="utf-8") as f:
        f.write(text)


def find_function(text, name):
    """返回声明起点、函数体左花括号的位置和右花括号之后的位置。

    扫描时跳过注释、字符串和字符常量中的括号，避免将嵌套代码块误认为函数结尾。
    """
    # 正则表达式先定位函数头。必须恰好找到一处，避免把测试插进同名声明或其他位置。
    pattern = re.compile(
        r"(?ms)^[ \t]*"
        r"(?:static[ \t]+)?"
        r"[A-Za-z_][A-Za-z0-9_ \t\n\*]*?"
        r"\b" + re.escape(name) +
        r"[ \t\n]*\([^;{}]*\)[ \t\n]*\{"
    )
    matches = list(pattern.finditer(text))
    if len(matches) != 1:
        die("Function location is missing or ambiguous: " + name)

    match = matches[0]
    body_start = text.find("{", match.start(), match.end())
    depth = 0
    in_line_comment = False
    in_block_comment = False
    in_string = False
    in_char = False
    escaped = False

    # 从左花括号开始逐字符扫描。记录当前是否在注释或引号内，同时查看下一个字符以识别注释边界。
    for i in range(body_start, len(text)):
        ch = text[i]
        nxt = text[i + 1] if i + 1 < len(text) else ""

        if in_line_comment:
            if ch == "\n":
                in_line_comment = False
        elif in_block_comment:
            if ch == "*" and nxt == "/":
                in_block_comment = False
        # 引号中的反斜杠会改变下一个字符的含义，例如被转义的双引号不会结束字符串。
        elif in_string:
            if escaped:
                escaped = False
            elif ch == "\\":
                escaped = True
            elif ch == '"':
                in_string = False
        elif in_char:
            if escaped:
                escaped = False
            elif ch == "\\":
                escaped = True
            elif ch == "'":
                in_char = False
        else:
            if ch == "/" and nxt == "/":
                in_line_comment = True
            elif ch == "/" and nxt == "*":
                in_block_comment = True
            elif ch == '"':
                in_string = True
            elif ch == "'":
                in_char = True
            # 只有普通代码中的花括号才改变嵌套深度。函数内的 if 结束时深度仍大于零，
            # 直到与函数开头配对的右花括号出现，深度才会从 1 回到 0。
            elif ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
                if depth == 0:
                    return match.start(), body_start, i + 1

    die("Function is missing its matching closing brace: " + name)


# 找到唯一的参照头文件，在它后面插入所需的头文件，保留原行和后面的源码。
def insert_include(path, header, anchor):
    text = read_text(path)
    pattern = re.compile(
        r"(?m)^(?P<line>[ \t]*#include[ \t]*[<\"]"
        + re.escape(anchor)
        + r"[>\"][ \t]*)$"
    )
    matches = list(pattern.finditer(text))
    if len(matches) != 1:
        die("Include anchor is missing or ambiguous: " + anchor)
    match = matches[0]
    replacement = match.group("line") + "\n#include <" + header + ">"
    write_text(path, text[:match.start()] + replacement + text[match.end():])


# 为插入的每一行加上函数体内的缩进，两侧留出换行，避免与原语句挤到一起。
def indent_code(code):
    return "\n" + "\n".join("    " + line for line in code.splitlines()) + "\n"


# 在左花括号之后插入代码，原函数体仍在它之后执行。
def insert_at_function_start(path, name, code):
    text = read_text(path)
    _, body_start, _ = find_function(text, name)
    insertion = indent_code(code)
    write_text(path, text[:body_start + 1] + insertion + text[body_start + 1:])


# 结束位置已经越过右花括号，减一才是在函数体内部插入的正确位置。
def insert_at_function_end(path, name, code):
    text = read_text(path)
    _, _, body_end = find_function(text, name)
    insertion = indent_code(code)
    write_text(path, text[:body_end - 1] + insertion + text[body_end - 1:])


# 拒绝在已有测试或残留链接包装选项的副本上重复操作，防止一次测试运行多遍。
makefile = os.path.join(root, "Makefile")
make = read_text(makefile)
if "kern/test" in make or "test_lab6.h" in make:
    die("The skeleton already contains test hooks; duplicate injection is not allowed")
if "--wrap=" in make:
    die("Detected leftover --wrap configuration; the grading skeleton must use direct injection")

# 测试文件只复制到传入的临时目录。日常构建的内核无需包含评分代码。
testdir = os.path.join(root, "kern", "test")
os.makedirs(testdir, exist_ok=True)
for name in ("test_lab6.c", "test_lab6.h"):
    shutil.copyfile(os.path.join(tools, name), os.path.join(testdir, name))

# 头文件搜索路径和源码目录都要加入测试目录，否则可能只找到声明，却没有编译对应实现。
for variable in ("KINCLUDE", "KSRCDIR"):
    match = re.search(
        r"(?m)^" + variable + r"[ \t]*\+=.*(?:\n[ \t]+[^\n]*)*",
        make,
    )
    if match is None:
        die("Makefile variable not found: " + variable)
    make = make[:match.end()] + "\n" + variable + "\t+= kern/test" + make[match.end():]
write_text(makefile, make)

# 最后补入测试声明，在调度队列初始化完成后分别检查轮转和步长策略。
sched = os.path.join(root, "kern", "schedule", "sched.c")
insert_include(sched, "test_lab6.h", "default_sched.h")
insert_at_function_end(sched, "sched_init", "test_lab6_rr_scheduler();\ntest_lab6_stride_scheduler();")

print("lab6 injection complete")



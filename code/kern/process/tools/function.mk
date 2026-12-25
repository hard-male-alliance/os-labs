OBJPREFIX	:= __objs_

# 启用二次展开，生成规则时暂时保留部分变量，等知道具体目标名后再计算依赖目录。
.SECONDEXPANSION:
# 下面是构建用的辅助函数和模板。$(1)、$(2) 等表示调用时传入的第几个参数。

# 在第一组目录中寻找后缀属于第二组类型的文件，省略类型时接受所有匹配文件。
listf = $(filter $(if $(2),$(addprefix %.,$(2)),%),\
		  $(wildcard $(addsuffix $(SLASH)*,$(1))))

# 把源文件名换成 obj 目录下的目标文件名，第二个参数可以指定子目录。
toobj = $(addprefix $(OBJDIR)$(SLASH)$(if $(2),$(2)$(SLASH)),\
		$(addsuffix .o,$(basename $(1))))

# 把目标文件的 .o 后缀换成 .d。依赖文件记录哪些头文件改变后需要重新编译。
todep = $(patsubst %.o,%.d,$(call toobj,$(1),$(2)))

# 最终产物统一放入 bin 目录。
totarget = $(addprefix $(BINDIR)$(SLASH),$(1))

# 给每组文件的名字加上内部前缀，以免和其他变量重名。
packetname = $(if $(1),$(addprefix $(OBJPREFIX),$(1)),$(OBJPREFIX))

# 按源文件、编译器、选项和输出目录生成规则。-MM 只列依赖，-c 编译但不链接。
# 多个美元符号用于跨过不同轮次的展开。最终 $< 是第一个依赖文件，$@ 是目标文件。
# 竖线后的目录只需先创建，目录时间改变不会引起源文件重编译。
define cc_template
$$(call todep,$(1),$(4)): $(1) | $$$$(dir $$$$@)
	@$(2) -I$$(dir $(1)) $(3) -MM $$< -MT "$$(patsubst %.d,%.o,$$@) $$@"> $$@
$$(call toobj,$(1),$(4)): $(1) | $$$$(dir $$$$@)
	@echo + cc $$<
	$(V)$(2) -I$$(dir $(1)) $(3) -c $$< -o $$@
ALLOBJS += $$(call toobj,$(1),$(4))
endef

# 为每个源文件展开一次编译模板，再用 eval 把生成的文本当作构建规则读入。
define do_cc_compile
$$(foreach f,$(1),$$(eval $$(call cc_template,$$(f),$(2),$(3),$(4))))
endef

# 同时生成编译规则并把目标文件归到指定组，例如公共库或内核。首次使用该组时先建立空列表。
define do_add_files_to_packet
__temp_packet__ := $(call packetname,$(4))
ifeq ($$(origin $$(__temp_packet__)),undefined)
$$(__temp_packet__) :=
endif
__temp_objs__ := $(call toobj,$(1),$(5))
$$(foreach f,$(1),$$(eval $$(call cc_template,$$(f),$(2),$(3),$(5))))
$$(__temp_packet__) += $$(__temp_objs__)
endef

# 如果调用者已经有目标文件，就只把文件名加入组中，无需再生成编译规则。
define do_add_objs_to_packet
__temp_packet__ := $(call packetname,$(2))
ifeq ($$(origin $$(__temp_packet__)),undefined)
$$(__temp_packet__) :=
endif
$$(__temp_packet__) += $(1)
endef

# 合并各组目标文件和额外文件，登记最终产物。若给出了编译器，还会生成链接命令。
# 其中 $^ 展开成所有普通依赖文件，供链接器一起处理。
define do_create_target
__temp_target__ = $(call totarget,$(1))
__temp_objs__ = $$(foreach p,$(call packetname,$(2)),$$($$(p))) $(3)
TARGETS += $$(__temp_target__)
ifneq ($(4),)
$$(__temp_target__): $$(__temp_objs__) | $$$$(dir $$$$@)
	$(V)$(4) $(5) $$^ -o $$@
else
$$(__temp_target__): $$(__temp_objs__) | $$$$(dir $$$$@)
endif
endef

# 收集所有 .d 依赖文件。对目录列表排序去重，再为每个需要的目录生成创建规则。
define do_finish_all
ALLDEPS = $$(ALLOBJS:.o=.d)
$$(sort $$(dir $$(ALLOBJS)) $(BINDIR)$(SLASH) $(OBJDIR)$(SLASH)):
	@$(MKDIR) $$@
endef

# 以下是供主 Makefile 调用的入口，模板中的细节由上面的函数处理。
# 批量编译，传入源文件列表、编译器以及可选的编译选项和目录。
cc_compile = $(eval $(call do_cc_compile,$(1),$(2),$(3),$(4)))

# 编译并分组，第四个参数指定组名，第五个参数指定目录。
add_files = $(eval $(call do_add_files_to_packet,$(1),$(2),$(3),$(4),$(5)))

# 把已有的目标文件加入第二个参数指定的组。
add_objs = $(eval $(call do_add_objs_to_packet,$(1),$(2)))

# 根据目标名、文件组和额外目标文件建立最终目标，还可以提供编译器和链接选项。
create_target = $(eval $(call do_create_target,$(1),$(2),$(3),$(4),$(5)))

# 展开一组或多组文件的实际路径，供内核和用户程序分别链接。
read_packet = $(foreach p,$(call packetname,$(1)),$($(p)))

# 给已有目标追加依赖关系。
add_dependency = $(eval $(1): $(2))

# 全部文件登记完成后，最后统一建立目录和依赖列表。
finish_all = $(eval $(call do_finish_all))


CC = gcc
CFLAGS = -std=c99 -O2 -g -Wall -Wextra -pedantic
LDLIBS = -lm
.DEFAULT_GOAL := all

SRCS = \
	src/features/gui/gui_embed.c \
	src/core/main.c \
	src/core/update/update.c \
	src/i18n/diagnostics.c \
	src/i18n/messages.c \
	src/modules/modules.c \
	src/syntax/tokenize.c \
	src/syntax/parse.c \
	src/analysis/type.c \
	src/optimizer/optimizer.c \
	src/optimizer/opt_effects.c \
	src/optimizer/opt_inline.c \
	src/optimizer/opt_memory.c \
	src/optimizer/opt_range.c \
	src/optimizer/opt_transfer.c \
	src/backend/machine-ir/machine_ir.c \
	src/backend/register-allocation/machine_alloc.c \
	src/backend/codegen.c \
	src/backend/x64/x64.c \
	src/utils/buffer.c \
	src/backend/program.c \
	src/modules/builtin.c \
	src/backend/executable/pe.c \
	src/backend/executable/elf.c \
	src/utils/unicode.c \
	src/analysis/types.c \
	src/features/numeric/integer_bases.c \
	src/features/numeric/wide_runtime.c \
	src/features/text/grapheme_runtime.c \
	src/features/text/math_render.c
EXEEXT ?= $(if $(filter Windows_NT,$(OS)),.exe,)
TARGET = bin/qyc$(EXEEXT)
# Official builds use a generated header containing public data only.
ifdef UPDATE_CONFIG
ifeq ($(strip $(SODIUM_PREFIX)),)
$(error SODIUM_PREFIX is required for signed updates)
endif
CPPFLAGS += -DQYC_SIGNED_UPDATES -DSODIUM_STATIC -I$(SODIUM_PREFIX)/include -include $(abspath $(UPDATE_CONFIG))
LDLIBS += $(SODIUM_PREFIX)/lib/libsodium.a
ifeq ($(EXEEXT),.exe)
LDLIBS += -lwinhttp -ladvapi32 -lbcrypt -lshell32
else
LDLIBS += -lcurl
endif
endif
OBJDIR = $(if $(UPDATE_CONFIG),build/official,build)
OBJS = $(patsubst %.c,$(OBJDIR)/%.o,$(SRCS))
DEPS = $(OBJS:.o=.d)

all: $(TARGET)

qyc: $(TARGET)

.PHONY: check-language
check-language:
	python3 src/syntax/generate.py --check
	python3 src/modules/catalog.py

STANDARD_SOURCES := $(wildcard lib/*/*.qy)
build/standard_sources.inc: src/modules/embed.py lib/standard/manifest.json $(STANDARD_SOURCES) $(wildcard lib/*/)
	python3 src/modules/embed.py $@

$(OBJDIR)/src/modules/modules.o: build/standard_sources.inc

$(TARGET): $(OBJS) $(OBJDIR)/mode
	@mkdir -p $(dir $@)
	$(CC) $(LDFLAGS) -o $@ $(OBJS) $(LDLIBS)
	@printf "%s\n" "$(OBJDIR)" > build/last-mode

$(OBJDIR)/mode: $(if $(filter $(OBJDIR),$(shell cat build/last-mode 2>/dev/null)),,force-mode)
	@mkdir -p $(dir $@)
	@touch $@
.PHONY: force-mode

$(OBJDIR)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) -Iinclude $(CFLAGS) -MMD -MP -c $< -o $@

-include $(DEPS)

clean:
	rm -rf build bin

.PHONY: all qyc clean

# Regenerate the freestanding x64 task engine. Normal builds use async_blob.h.
async-blob:
	@set -eu; asynctmp=$$(mktemp -d); trap 'rm -rf "$$asynctmp"' EXIT; \
	$(CC) -std=c99 -O2 -fPIC -fvisibility=hidden -ffreestanding -fno-builtin -fno-stack-protector -fno-asynchronous-unwind-tables -fno-jump-tables -mno-red-zone -Wall -Wextra -c src/features/tasks/async_runtime.c -o "$$asynctmp/runtime.o"; \
	printf '%s\n' 'ENTRY(qyno_async)' 'SECTIONS { . = 0; .text : { *(.text .text.*) *(.rodata .rodata.*) } /DISCARD/ : { *(.eh_frame*) *(.comment) *(.note*) } }' > "$$asynctmp/runtime.ld"; \
	$(CC) -std=c99 -O2 -fPIC -fvisibility=hidden -ffreestanding -fno-builtin -fno-stack-protector -fno-asynchronous-unwind-tables -fno-jump-tables -mno-red-zone -maccumulate-outgoing-args -Wall -Wextra -c src/features/file-io/file_async_runtime.c -o "$$asynctmp/file.o"; \
	ld -T "$$asynctmp/runtime.ld" --gc-sections -o "$$asynctmp/runtime.elf" "$$asynctmp/runtime.o" "$$asynctmp/file.o"; \
	test -z "$$(nm -u "$$asynctmp/runtime.elf")"; \
	objcopy -O binary --only-section=.text "$$asynctmp/runtime.elf" "$$asynctmp/runtime.bin"; \
	python3 -c 'import pathlib,subprocess,sys; p=pathlib.Path(sys.argv[1]); sections=subprocess.check_output(["size",str(p/"runtime.elf")],text=True).splitlines()[-1].split(); assert sections[1:3]==["0","0"]; symbols=subprocess.check_output(["nm",str(p/"runtime.elf")],text=True).splitlines(); entry=next(int(s.split()[0],16) for s in symbols if s.endswith(" T qyno_async")); data=(p/"runtime.bin").read_bytes(); lines=["/* Generated from task and file worker runtimes with GCC -O2. */",f"#define ASYNC_ENTRY_OFFSET {entry}","static const unsigned char async_blob[] = {"]; lines += ["    "+",".join(f"0x{b:02x}" for b in data[i:i+16])+"," for i in range(0,len(data),16)]; pathlib.Path("generated/async_blob.h").write_text("\n".join(lines+["};",""]))' "$$asynctmp"

.PHONY: async-blob

# File workers share the task-engine image and its private ABI.
async-file-blob: async-blob

.PHONY: async-file-blob

# Regenerate the freestanding numeric, Unicode and presentation engine.
wide-blob:
	@set -eu; widetmp=$$(mktemp -d); trap 'rm -rf "$$widetmp"' EXIT; \
	for unit in numeric/wide_runtime text/grapheme_runtime; do \
		$(CC) -std=c99 -O2 -fPIC -ffreestanding -fno-builtin -fno-stack-protector -fno-asynchronous-unwind-tables -fno-jump-tables -mno-red-zone -Wall -Wextra -c "src/features/$$unit.c" -o "$$widetmp/$${unit##*/}.o"; \
	done; \
	printf '%s\n' 'ENTRY(wide_execute)' 'SECTIONS { . = 0; .text : { *(.text .text.*) *(.rodata .rodata.*) } /DISCARD/ : { *(.eh_frame*) *(.comment) *(.note*) } }' > "$$widetmp/runtime.ld"; \
	ld -T "$$widetmp/runtime.ld" --gc-sections -o "$$widetmp/runtime.elf" "$$widetmp/wide_runtime.o" "$$widetmp/grapheme_runtime.o" $$($(CC) -print-libgcc-file-name); \
	test -z "$$(nm -u "$$widetmp/runtime.elf")"; \
	objcopy -O binary --only-section=.text "$$widetmp/runtime.elf" "$$widetmp/runtime.bin"; \
	python3 -c 'import pathlib,subprocess,sys; p=pathlib.Path(sys.argv[1]); sections=subprocess.check_output(["size",str(p/"runtime.elf")],text=True).splitlines()[-1].split(); assert sections[1:3]==["0","0"]; symbols=subprocess.check_output(["nm",str(p/"runtime.elf")],text=True).splitlines(); entry=next(int(s.split()[0],16) for s in symbols if s.endswith(" T wide_execute")); data=(p/"runtime.bin").read_bytes(); target=pathlib.Path("generated/wide_blob.h"); notice=target.read_text().split("#define WIDE_ENTRY_OFFSET",1)[0]; lines=[f"#define WIDE_ENTRY_OFFSET {entry}","static const unsigned char wide_blob[] = {"]; lines += ["    "+",".join(f"0x{b:02x}" for b in data[i:i+16])+"," for i in range(0,len(data),16)]; target.write_text(notice+"\n".join(lines+["};",""]))' "$$widetmp"

.PHONY: wide-blob

# Freestanding Win64 window procedure and message pump, built on Linux x64.
gui-blob:
	@set -eu; tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' EXIT; \
	$(CC) -Iinclude -std=c99 -O2 -fPIC -fvisibility=hidden -ffreestanding -fno-builtin -fno-stack-protector -fno-asynchronous-unwind-tables -fno-jump-tables -mno-red-zone -maccumulate-outgoing-args -mgeneral-regs-only -fshort-wchar -Wall -Wextra -c src/features/gui/gui_runtime.c -o "$$tmp/gui.o"; \
	printf '%s\n' 'ENTRY(qyno_gui)' 'SECTIONS { . = 0; .text : { *(.text .text.*) *(.rodata .rodata.*) } /DISCARD/ : { *(.eh_frame*) *(.comment) *(.note*) } }' > "$$tmp/gui.ld"; \
	ld -T "$$tmp/gui.ld" --gc-sections -o "$$tmp/gui.elf" "$$tmp/gui.o"; \
	test -z "$$(nm -u "$$tmp/gui.elf")"; \
	objcopy -O binary --only-section=.text "$$tmp/gui.elf" "$$tmp/gui.bin"; \
	python3 -c 'import pathlib,subprocess,sys; p=pathlib.Path(sys.argv[1]); assert subprocess.check_output(["size",str(p/"gui.elf")],text=True).splitlines()[-1].split()[1:3]==["0","0"]; entry=next(int(s.split()[0],16) for s in subprocess.check_output(["nm",str(p/"gui.elf")],text=True).splitlines() if s.endswith(" T qyno_gui")); data=(p/"gui.bin").read_bytes(); lines=["/* Generated from gui_runtime.c by make gui-blob. */",f"#define GUI_ENTRY_OFFSET {entry}","static const unsigned char gui_blob[] = {"]; lines += ["    "+",".join(f"0x{b:02x}" for b in data[i:i+16])+"," for i in range(0,len(data),16)]; pathlib.Path("generated/gui_blob.h").write_text("\n".join(lines+["};",""]))' "$$tmp"

.PHONY: gui-blob

.PHONY: net-blob
# NetRequest is shared by the network and async runtimes.
net-blob: async-blob
	python3 src/features/network/build.py

.PHONY: plot-blob
plot-blob:
	python3 src/features/plot/build.py

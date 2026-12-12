#
# Makefile for musl (requires GNU make)
#
# This is how simple every makefile should be...
# No, I take that back - actually most should be less than half this size.
#
# Use config.mak to override any of the following variables.
# Do not make changes here.
#

srcdir = .
exec_prefix = /usr/local
bindir = $(exec_prefix)/bin

prefix = /usr/local/musl
includedir = $(prefix)/include
libdir = $(prefix)/lib
syslibdir = /lib

MALLOC_DIR = mallocng
SRC_DIRS = $(addprefix $(srcdir)/,src/* src/malloc/$(MALLOC_DIR) crt ldso $(COMPAT_SRC_DIRS))
BASE_GLOBS = $(addsuffix /*.c,$(SRC_DIRS))
ARCH_GLOBS = $(addsuffix /$(ARCH)/*.[csS],$(SRC_DIRS))
BASE_SRCS = $(sort $(wildcard $(BASE_GLOBS)))
ARCH_SRCS = $(sort $(wildcard $(ARCH_GLOBS)))
BASE_OBJS = $(patsubst $(srcdir)/%,%.o,$(basename $(BASE_SRCS)))
ARCH_OBJS = $(patsubst $(srcdir)/%,%.o,$(basename $(ARCH_SRCS)))
REPLACED_OBJS = $(sort $(subst /$(ARCH)/,/,$(ARCH_OBJS)))
ALL_OBJS = $(addprefix obj/, $(filter-out $(REPLACED_OBJS), $(sort $(BASE_OBJS) $(ARCH_OBJS))))

LIBC_OBJS = $(filter obj/src/%,$(ALL_OBJS)) $(filter obj/compat/%,$(ALL_OBJS))
LDSO_OBJS = $(filter obj/ldso/%,$(ALL_OBJS:%.o=%.lo))
CRT_OBJS = $(filter obj/crt/%,$(ALL_OBJS))

AOBJS = $(LIBC_OBJS)
LOBJS = $(LIBC_OBJS:.o=.lo)
GENH = obj/include/bits/alltypes.h obj/include/bits/syscall.h
GENH_INT = obj/src/internal/version.h
IMPH = $(addprefix $(srcdir)/, src/internal/stdio_impl.h src/internal/pthread_impl.h src/internal/locale_impl.h src/internal/libc.h)

LDFLAGS =
LDFLAGS_AUTO =
LIBCC = -lgcc
CPPFLAGS =
CFLAGS =
CFLAGS_AUTO = -Os -pipe
CFLAGS_C99FSE = -std=c99 -ffreestanding -nostdinc 

CFLAGS_ALL = $(CFLAGS_C99FSE)
CFLAGS_ALL += -D_XOPEN_SOURCE=700 -I$(srcdir)/arch/$(ARCH) -I$(srcdir)/arch/generic -Iobj/src/internal -I$(srcdir)/src/include -I$(srcdir)/src/internal -Iobj/include -I$(srcdir)/include
CFLAGS_ALL += $(CPPFLAGS) $(CFLAGS_AUTO) $(CFLAGS)

LDFLAGS_ALL = $(LDFLAGS_AUTO) $(LDFLAGS)

AR      = $(CROSS_COMPILE)ar
RANLIB  = $(CROSS_COMPILE)ranlib
INSTALL = $(srcdir)/tools/install.sh

ARCH_INCLUDES = $(wildcard $(srcdir)/arch/$(ARCH)/bits/*.h)
GENERIC_INCLUDES = $(wildcard $(srcdir)/arch/generic/bits/*.h)
INCLUDES = $(wildcard $(srcdir)/include/*.h $(srcdir)/include/*/*.h)
ALL_INCLUDES = $(sort $(INCLUDES:$(srcdir)/%=%) $(GENH:obj/%=%) $(ARCH_INCLUDES:$(srcdir)/arch/$(ARCH)/%=include/%) $(GENERIC_INCLUDES:$(srcdir)/arch/generic/%=include/%))

EMPTY_LIB_NAMES = m rt pthread crypt util xnet resolv dl
EMPTY_LIBS = $(EMPTY_LIB_NAMES:%=lib/lib%.a)
CRT_LIBS = $(addprefix lib/,$(notdir $(CRT_OBJS)))
STATIC_LIBS = lib/libc.a
SHARED_LIBS = lib/libc.so
TOOL_LIBS = lib/musl-gcc.specs
ALL_LIBS = $(CRT_LIBS) $(STATIC_LIBS) $(SHARED_LIBS) $(EMPTY_LIBS) $(TOOL_LIBS)
ALL_TOOLS = obj/musl-gcc

WRAPCC_GCC = gcc
WRAPCC_CLANG = clang

LDSO_PATHNAME = $(syslibdir)/ld-musl-$(ARCH)$(SUBARCH).so.1

-include config.mak
-include $(srcdir)/arch/$(ARCH)/arch.mak

ifeq ($(ARCH),)

all:
	@echo "Please set ARCH in config.mak before running make."
	@exit 1

else

all: $(ALL_LIBS) $(ALL_TOOLS)

OBJ_DIRS = $(sort $(patsubst %/,%,$(dir $(ALL_LIBS) $(ALL_TOOLS) $(ALL_OBJS) $(GENH) $(GENH_INT))) obj/include)

$(ALL_LIBS) $(ALL_TOOLS) $(ALL_OBJS) $(ALL_OBJS:%.o=%.lo) $(GENH) $(GENH_INT): | $(OBJ_DIRS)

$(OBJ_DIRS):
	mkdir -p $@

obj/include/bits/alltypes.h: $(srcdir)/arch/$(ARCH)/bits/alltypes.h.in $(srcdir)/include/alltypes.h.in $(srcdir)/tools/mkalltypes.sed
	sed -f $(srcdir)/tools/mkalltypes.sed $(srcdir)/arch/$(ARCH)/bits/alltypes.h.in $(srcdir)/include/alltypes.h.in > $@

obj/include/bits/syscall.h: $(srcdir)/arch/$(ARCH)/bits/syscall.h.in
	cp $< $@
	sed -n -e s/__NR_/SYS_/p < $< >> $@

obj/src/internal/version.h: $(wildcard $(srcdir)/VERSION $(srcdir)/.git)
	printf '#define VERSION "%s"\n' "$$(cd $(srcdir); sh tools/version.sh)" > $@

obj/src/internal/version.o obj/src/internal/version.lo: obj/src/internal/version.h

obj/crt/rcrt1.o obj/ldso/dlstart.lo obj/ldso/dynlink.lo: $(srcdir)/src/internal/dynlink.h $(srcdir)/arch/$(ARCH)/reloc.h

obj/crt/crt1.o obj/crt/Scrt1.o obj/crt/rcrt1.o obj/ldso/dlstart.lo: $(srcdir)/arch/$(ARCH)/crt_arch.h

obj/crt/rcrt1.o: $(srcdir)/ldso/dlstart.c

obj/crt/Scrt1.o obj/crt/rcrt1.o: CFLAGS_ALL += -fPIC

OPTIMIZE_SRCS = $(wildcard $(OPTIMIZE_GLOBS:%=$(srcdir)/src/%))
$(OPTIMIZE_SRCS:$(srcdir)/%.c=obj/%.o) $(OPTIMIZE_SRCS:$(srcdir)/%.c=obj/%.lo): CFLAGS += -O3

MEMOPS_OBJS = $(filter %/memcpy.o %/memmove.o %/memcmp.o %/memset.o, $(LIBC_OBJS))
$(MEMOPS_OBJS) $(MEMOPS_OBJS:%.o=%.lo): CFLAGS_ALL += $(CFLAGS_MEMOPS)

NOSSP_OBJS = $(CRT_OBJS) $(LDSO_OBJS) $(filter \
	%/__libc_start_main.o %/__init_tls.o %/__stack_chk_fail.o \
	%/__set_thread_area.o %/memset.o %/memcpy.o \
	, $(LIBC_OBJS))
$(NOSSP_OBJS) $(NOSSP_OBJS:%.o=%.lo): CFLAGS_ALL += $(CFLAGS_NOSSP)

$(CRT_OBJS): CFLAGS_ALL += -DCRT

$(LOBJS) $(LDSO_OBJS): CFLAGS_ALL += -fPIC

CC_CMD = $(CC) $(CFLAGS_ALL) -c -o $@ $<

# Choose invocation of assembler to be used
ifeq ($(ADD_CFI),yes)
	AS_CMD = LC_ALL=C awk -f $(srcdir)/tools/add-cfi.common.awk -f $(srcdir)/tools/add-cfi.$(ARCH).awk $< | $(CC) $(CFLAGS_ALL) -x assembler -c -o $@ -
else
	AS_CMD = $(CC_CMD)
endif

obj/%.o: $(srcdir)/%.s
	$(AS_CMD)

obj/%.o: $(srcdir)/%.S
	$(CC_CMD)

obj/%.o: $(srcdir)/%.c $(GENH) $(IMPH)
	$(CC_CMD)

obj/%.lo: $(srcdir)/%.s
	$(AS_CMD)

obj/%.lo: $(srcdir)/%.S
	$(CC_CMD)

obj/%.lo: $(srcdir)/%.c $(GENH) $(IMPH)
	$(CC_CMD)

lib/libc.so: $(LOBJS) $(LDSO_OBJS)
	$(CC) $(CFLAGS_ALL) $(LDFLAGS_ALL) -nostdlib -shared \
	-Wl,-e,_dlstart -o $@ $(LOBJS) $(LDSO_OBJS) $(LIBCC)

lib/libc.a: $(AOBJS)
	rm -f $@
	$(AR) rc $@ $(AOBJS)
	$(RANLIB) $@

$(EMPTY_LIBS):
	rm -f $@
	$(AR) rc $@

lib/%.o: obj/crt/$(ARCH)/%.o
	cp $< $@

lib/%.o: obj/crt/%.o
	cp $< $@

lib/musl-gcc.specs: $(srcdir)/tools/musl-gcc.specs.sh config.mak
	sh $< "$(includedir)" "$(libdir)" "$(LDSO_PATHNAME)" > $@

obj/musl-gcc: config.mak
	printf '#!/bin/sh\nexec "$${REALGCC:-$(WRAPCC_GCC)}" "$$@" -specs "%s/musl-gcc.specs"\n' "$(libdir)" > $@
	chmod +x $@

obj/%-clang: $(srcdir)/tools/%-clang.in config.mak
	sed -e 's!@CC@!$(WRAPCC_CLANG)!g' -e 's!@PREFIX@!$(prefix)!g' -e 's!@INCDIR@!$(includedir)!g' -e 's!@LIBDIR@!$(libdir)!g' -e 's!@LDSO@!$(LDSO_PATHNAME)!g' $< > $@
	chmod +x $@

$(DESTDIR)$(bindir)/%: obj/%
	$(INSTALL) -D $< $@

$(DESTDIR)$(libdir)/%.so: lib/%.so
	$(INSTALL) -D -m 755 $< $@

$(DESTDIR)$(libdir)/%: lib/%
	$(INSTALL) -D -m 644 $< $@

$(DESTDIR)$(includedir)/bits/%: $(srcdir)/arch/$(ARCH)/bits/%
	$(INSTALL) -D -m 644 $< $@

$(DESTDIR)$(includedir)/bits/%: $(srcdir)/arch/generic/bits/%
	$(INSTALL) -D -m 644 $< $@

$(DESTDIR)$(includedir)/bits/%: obj/include/bits/%
	$(INSTALL) -D -m 644 $< $@

$(DESTDIR)$(includedir)/%: $(srcdir)/include/%
	$(INSTALL) -D -m 644 $< $@

$(DESTDIR)$(LDSO_PATHNAME): $(DESTDIR)$(libdir)/libc.so
	$(INSTALL) -D -l $(libdir)/libc.so $@ || true

install-libs: $(ALL_LIBS:lib/%=$(DESTDIR)$(libdir)/%) $(if $(SHARED_LIBS),$(DESTDIR)$(LDSO_PATHNAME),)

install-headers: $(ALL_INCLUDES:include/%=$(DESTDIR)$(includedir)/%) install-uapi

# firebox#B16 L4a: the full Linux 7.0 uapi (linux/, asm-generic/, asm/ in the
# riscv shape, drm/, scsi/, sound/, ...) installs with the libc headers, as a
# distro's linux-headers sits beside musl-dev. musl's own <sys/kd.h>,
# <sys/soundcard.h> and <sys/vt.h> are `#include <linux/...>`. One tree serves
# both widths: riscv's asm/ keys on __BITS_PER_LONG (__SIZEOF_POINTER__) and
# __LP64__, e.g. asm/unistd.h picks unistd_32.h or unistd_64.h.
#
# The tar is upstream `make headers_install` output and nothing else:
#   linux-7.0.tar.xz, sha256 bb7f6d80b387c757b7d14bb93028fcb90f793c5c0d367736ee815a100b3891f0
#     (https://cdn.kernel.org/pub/linux/kernel/v7.x/)
#   make ARCH=riscv INSTALL_HDR_PATH=hdr headers_install
#   cd hdr && tar cf linux-7.0-riscv.tar --sort=name --owner=0 --group=0 \
#     --numeric-owner --mtime=@0 include
# GNU tar 1.35 reproduces sha256
# 108ff6ec5e01ce286242d709209ba7df69f791b1b5e37c718648e3798e883695.
#
# A tar, not a checked-in tree: 8 pairs of uapi headers differ only in case
# (linux/netfilter/xt_CONNMARK.h and xt_connmark.h hold different structs), so
# a case-insensitive checkout or destination silently keeps one of each. The
# install therefore refuses a destination where any member's exact name is
# missing afterwards, rather than shipping a sysroot that is wrong without
# saying so.
UAPI_TAR = $(srcdir)/uapi/linux-7.0-riscv.tar

obj/uapi.members: $(UAPI_TAR) | obj/include
	tar -tf $< | sed -n 's|^include/\(.*[^/]\)$$|\1|p' | LC_ALL=C sort > $@

install-uapi: obj/uapi.members
	mkdir -p $(DESTDIR)$(includedir)
	tar -xmf $(UAPI_TAR) -C $(DESTDIR)$(includedir) --strip-components=1
	cd $(DESTDIR)$(includedir) && find . -type f | sed 's|^\./||' | LC_ALL=C sort \
		| LC_ALL=C comm -23 $(CURDIR)/obj/uapi.members - > $(CURDIR)/obj/uapi.missing
	@if test -s obj/uapi.missing; then \
		echo "install-uapi: $(DESTDIR)$(includedir) lost these uapi headers (a case-insensitive filesystem?):" >&2; \
		cat obj/uapi.missing >&2; exit 1; fi

install-tools: $(ALL_TOOLS:obj/%=$(DESTDIR)$(bindir)/%)

install: install-libs install-headers install-tools

musl-git-%.tar.gz: .git
	 git --git-dir=$(srcdir)/.git archive --format=tar.gz --prefix=$(patsubst %.tar.gz,%,$@)/ -o $@ $(patsubst musl-git-%.tar.gz,%,$@)

musl-%.tar.gz: .git
	 git --git-dir=$(srcdir)/.git archive --format=tar.gz --prefix=$(patsubst %.tar.gz,%,$@)/ -o $@ v$(patsubst musl-%.tar.gz,%,$@)

endif

clean:
	rm -rf obj lib

distclean: clean
	rm -f config.mak

.PHONY: all clean install install-libs install-headers install-tools install-uapi

# ---------------------------------------------------------------------------
# firebox#B16 L4b: the linux-family provider, libc.musl-wasm{32,64}.so.1 and
# libc.a (design B). The sources are the ones the legacy sysroots build --
# the shared musl manifest, libc-bottom-half and dlmalloc of the enclosing
# wasix-libc tree -- compiled against this directory's frozen headers, with
# the wire translation layer (src/fbx) between libc values and the imports.
# musl's own `all` above is not used: its globs are for musl's src/ layout.
#
#   make -C <builddir> -f libc-top-half/musl-linux/Makefile srcdir=<this dir> \
#     ARCH=wasm32|wasm64 CC=<clang 22> FBX_HEADERS=<install-headers tree> \
#     FBX_LD=<wasm-ld 22> FBX_BUILTINS=<libclang_rt.builtins-wasmNN.a> fbx-provider
#
# FBX_HEADERS is this Makefile's own install-headers output for ARCH (on a
# case-sensitive volume; see install-uapi).
ifneq ($(ARCH),)
FBX_TOP := $(abspath $(srcdir)/../..)
FBX_O = obj/fbx
FBX_HEADERS ?= $(DESTDIR)$(includedir)
FBX_AR ?= $(dir $(CC))llvm-ar
FBX_LD ?= wasm-ld
FBX_RESOURCE_DIR := $(shell $(CC) -print-resource-dir)
FBX_SONAME = libc.musl-$(ARCH).so.1

# Both widths build for L1's triple, wasmNN-unknown-linux-muslfirebox, which
# predefines the linux identity macros itself. It is not only identity: the
# #W2A variadic ABI (8-byte slots on wasm64) is keyed on this exact triple, so
# a libc built as wasm64-unknown-unknown reads every variadic int of a
# printf/open/ioctl/fcntl caller from the wrong slot (firebox#B16 L12 measured
# printf("%d/%d", 5, 7) print "5/0"). The wasm driver's hidden visibility
# default stays, as it was under unknown-unknown: the provider's interface is
# its --export-all, and default visibility would make every internal call and
# data reference preemptible (L12 measured that crash in __lockfile).
# -Ulinux -Uunix: the GNU-mode spellings outside the reserved namespace, which
# cloudlibc uses as identifiers (`u.unix`); musl itself builds -std=c99.
# Not wasm32-unknown-linux-musl: that is WALI (__wali__, an identity this libc
# is not), and L4a measured it lowering setjmp with no landing pad.
FBX_TARGET = --target=$(ARCH)-unknown-linux-muslfirebox -Ulinux -Uunix

# The ehpic shape of the legacy provider: PIC, threads, wasm exceptions in
# the standard (exnref) encoding. __FBX_THREAD_LOCAL is the legacy headers'
# #323 TLS switch for the non-TLS static variant; this family has none.
# -wasm-enable-sjlj=false: the muslfirebox driver lowers setjmp onto wasm EH
# by default (firebox#B16 L10), and libc is the one program that must not have
# it, since it IMPLEMENTS setjmp: the backend refuses `_setjmp`, an alias of
# setjmp, under the lowering ("Indirect use of setjmp is not supported").
# -fvisibility=hidden: the hidden default L12 relied on (FBX_TARGET above) is
# no longer the driver's for this triple, which defaults to Linux's default
# visibility (firebox#B16 L10); libc states it, as it states its other flags.
FBX_CFLAGS = $(FBX_TARGET) -nostdinc -isystem $(FBX_RESOURCE_DIR)/include -isystem $(FBX_HEADERS) \
	-O2 -DNDEBUG -fno-trapping-math -fPIC -pthread -mthread-model posix -ftls-model=local-exec \
	-matomics -mbulk-memory -mmutable-globals -fwasm-exceptions -mllvm -wasm-use-legacy-eh=false \
	-mllvm -wasm-enable-sjlj=false -fvisibility=hidden \
	-D__WASILIBC_BUILDING_LIBC -D__FBX_THREAD_LOCAL=_Thread_local \
	-include $(FBX_TOP)/libc-bottom-half/headers/public/__macro_PAGESIZE.h \
	-Wall -Wextra -Werror -Wno-error=deprecated -Wno-incompatible-function-pointer-types \
	-Wno-null-pointer-arithmetic -Wno-unused-parameter -Wno-sign-compare -Wno-unused-variable \
	-Wno-unused-function -Wno-ignored-attributes -Wno-missing-braces -Wno-ignored-pragmas \
	-Wno-unused-but-set-variable -Wno-unknown-warning-option

# Include order. src/fbx-include first: it gives the legacy sources' <wasi/...>
# and legacy header-fragment names their linux-family meaning, internally
# (libc-bottom-half/headers/public is never on the path; L4a). Then musl's
# internal layout, as musl orders it, with the legacy tree's src/internal
# (the shared implementation) between src/include and this tree's internal.
FBX_INC_COMMON = -I$(srcdir)/src/fbx-include -I$(srcdir)/arch/$(ARCH) -I$(srcdir)/arch/generic \
	-I$(srcdir)/src/include -I$(FBX_TOP)/libc-top-half/musl/src/internal -I$(srcdir)/src/internal \
	-I$(FBX_TOP)/libc-bottom-half/cloudlibc/src
FBX_INC_TOP = $(FBX_INC_COMMON) -I$(FBX_TOP)/libc-top-half/headers/private -D_XOPEN_SOURCE=700 \
	-Wno-parentheses -Wno-shift-op-parentheses -Wno-bitwise-op-parentheses \
	-Wno-logical-op-parentheses -Wno-string-plus-int -Wno-dangling-else -Wno-unknown-pragmas
# The bottom half was written against the legacy headers, which expose
# everything; _GNU_SOURCE is the musl equivalent. Defined empty, so the files
# that say `#define _GNU_SOURCE` themselves redefine it identically.
FBX_INC_BOTTOM = $(FBX_INC_COMMON) -I$(FBX_TOP)/libc-bottom-half/cloudlibc/src/include -D_GNU_SOURCE=

# PAGESIZE: libc's own TUs see the page size the legacy fragment fixes (4 KiB,
# the unit mmap and sysconf(_SC_PAGESIZE) report), so musl's internal
# PAGE_SIZE is that constant; the installed riscv <limits.h> has no PAGESIZE,
# and programs ask sysconf, as on riscv Linux.

# The source sets, from the same lists the legacy sysroots use.
LIBC_TOP_HALF_MUSL_SRC_DIR = $(FBX_TOP)/libc-top-half/musl/src
THREAD_MODEL = posix
TARGET_ARCH = $(ARCH)
LIBC_TOP_HALF_LDSO_SOURCES = ldso/dladdr.c ldso/dlclose.c ldso/dlerror.c ldso/dlinfo.c \
	ldso/dlopen.c ldso/dlsym.c ldso/dlsym_fdmask.c
include $(FBX_TOP)/Makefile.musl-sources.mk
# musl's <math.h> classifies through __fpclassify{,f,l} and __signbit{,f,l}
# (out of line for the 128-bit long double); the legacy headers use builtins,
# so the shared manifest leaves these six out and this family puts them back.
FBX_MATH_CLASSIFY_SRCS = $(addprefix $(FBX_TOP)/libc-top-half/musl/src/math/,__fpclassify.c __fpclassifyf.c \
	__fpclassifyl.c __signbit.c __signbitf.c __signbitl.c)
# firebox#B16 L5 (#R5H): the Linux-only surface the legacy manifest never
# carried, in musl 1.2.6's layout under this directory. Files copied from
# musl v1.2.6 unchanged compile in as they are; the rest are this family's
# implementations over the existing imports, or honest failures (each file
# says which and why; test/linux/linux-only/functions.tsv classifies all of
# them). A source here that replaces one of the shared manifest's is named in
# FBX_L5_REPLACED, so the two never both link.
FBX_L5_DIRS = dirent ipc legacy linux malloc misc network process stat stdio stdlib thread unistd
FBX_L5_SRCS = $(sort $(wildcard $(addprefix $(abspath $(srcdir))/src/,$(addsuffix /*.c,$(FBX_L5_DIRS)))))
FBX_L5_REPLACED = %/libc-top-half/musl/src/thread/pthread_setname_np.c \
	%/libc-top-half/musl/src/process/waitpid.c %/libc-top-half/musl/src/linux/wait4.c
FBX_TOP_SRCS = $(filter-out $(FBX_L5_REPLACED),$(LIBC_TOP_HALF_MUSL_SOURCES)) $(FBX_MATH_CLASSIFY_SRCS) \
	$(sort $(wildcard $(FBX_TOP)/libc-top-half/sources/*.[cs])) $(FBX_L5_SRCS)
# chdir.c last, for the same lld weak-reference reason as the legacy Makefile.
# select_legacy.c is the legacy family's pre-#B16 fd_set ABI shim; this family
# has only musl's fd_set. The three FBX_SHADOWED sources define a symbol musl's
# top half also defines; the legacy libc.a keeps musl's copy only because its
# chunked `ar crs` replaces a member of the same basename (MEASURED: 1195
# objects, 1192 members; _Exit, abort, gettimeofday are musl's). Here that
# choice is explicit, so a new duplicate is a link error, not a silent pick.
# sources/__errno_location.c returns &errno, which under musl's <errno.h> is
# the function itself; errno.c defines __errno_location for this family.
FBX_SHADOWED = %/cloudlibc/src/libc/stdlib/_Exit.c %/cloudlibc/src/libc/sys/time/gettimeofday.c \
	%/libc-bottom-half/sources/abort.c %/libc-bottom-half/sources/__errno_location.c
FBX_BOTTOM_SRCS = $(filter-out %/chdir.c %/select_legacy.c $(FBX_SHADOWED),$(sort $(shell find $(FBX_TOP)/libc-bottom-half/cloudlibc/src \
	$(FBX_TOP)/libc-bottom-half/sources -name '*.c'))) $(FBX_TOP)/libc-bottom-half/sources/chdir.c
# mmap and friends are libc on Linux (the legacy shelf splits them into
# libwasi-emulated-mman and whole-archives it into its libc.so anyway).
FBX_MMAN_SRCS = $(filter-out %/shm_open.c,$(sort $(shell find $(FBX_TOP)/libc-bottom-half/mman -name '*.c')))
FBX_DLMALLOC_SRCS = $(FBX_TOP)/dlmalloc/src/dlmalloc.c

fbx_objs = $(patsubst $(FBX_TOP)/%,$(FBX_O)/%.o,$(basename $(1)))
FBX_TOP_OBJS = $(call fbx_objs,$(FBX_TOP_SRCS))
FBX_BOTTOM_OBJS = $(call fbx_objs,$(FBX_BOTTOM_SRCS) $(FBX_MMAN_SRCS))
FBX_DLMALLOC_OBJS = $(call fbx_objs,$(FBX_DLMALLOC_SRCS))
FBX_BULK_OBJS = $(filter %/string/memcpy.o %/string/memmove.o %/string/memset.o,$(FBX_TOP_OBJS))

# The generated wire-type list (the census's denominator). Method: every
# `typedef <t> __wasi_<x>_t;` in api_wasix.h -- including the "Hidden type"
# copies it keeps in comments for the types api_wasi.h owns -- for which the
# header has a `#define __WASI_<X>_` constant. That is the count
# probes/r4/wire-enum-types.txt records (41 at the pinned header).
FBX_WASIX_API_H ?= $(FBX_TOP)/libc-bottom-half/headers/public/wasi/api_wasix.h
FBX_WIRE_TYPES_H = $(FBX_O)/gen/fbx_wire_types.h
fbx-wire-types: $(FBX_WIRE_TYPES_H)
$(FBX_WIRE_TYPES_H): $(FBX_WASIX_API_H)
	@mkdir -p $(@D)
	{ echo '/* generated by musl-linux/Makefile from api_wasix.h; do not edit */'; \
	  echo '#define FBX_WIRE_TYPES(T) \'; \
	  for t in $$(grep -o 'typedef [a-z0-9_]* __wasi_[a-z0-9_]*_t;' $(FBX_WASIX_API_H) \
	              | awk '{print $$3}' | tr -d ';' | LC_ALL=C sort -u); do \
	    n=$${t#__wasi_}; n=$${n%_t}; u=$$(echo $$n | tr a-z A-Z); \
	    if grep -q "^#define __WASI_$${u}_" $(FBX_WASIX_API_H); then echo "	T($$n) \\"; fi; \
	  done; echo; } > $@.tmp
	mv $@.tmp $@

# The translation layer (its static asserts are the census completeness check).
FBX_WIRE_OBJ = $(FBX_O)/fbx/fbx_wire.o
fbx-wire: $(FBX_WIRE_OBJ)
$(FBX_WIRE_OBJ): $(srcdir)/src/fbx/fbx_wire.c $(FBX_WIRE_TYPES_H) $(srcdir)/src/internal/fbx_wire_census.h \
		$(FBX_TOP)/libc-bottom-half/cloudlibc/src/common/fbx_wire.h
	@mkdir -p $(@D)
	$(CC) $(FBX_CFLAGS) -I$(FBX_O)/gen $(FBX_INC_BOTTOM) -c $< -o $@

# firebox#B16 L5f: this family's own sources (syscall() and the Linux calls
# behind it), which have no legacy counterpart; fbx_wire.c has its rule above.
FBX_LINUX_SRCS = $(filter-out %/fbx_wire.c,$(sort $(wildcard $(abspath $(srcdir))/src/fbx/*.c)))
FBX_LINUX_OBJS = $(call fbx_objs,$(FBX_LINUX_SRCS))
$(FBX_LINUX_OBJS): FBX_INC = $(FBX_INC_TOP)

$(FBX_TOP_OBJS): FBX_INC = $(FBX_INC_TOP)
$(FBX_BOTTOM_OBJS): FBX_INC = $(FBX_INC_BOTTOM)
$(FBX_DLMALLOC_OBJS): FBX_INC = $(FBX_INC_BOTTOM) -I$(FBX_TOP)/dlmalloc/include
$(FBX_BULK_OBJS): FBX_INC += -DBULK_MEMORY_THRESHOLD=32

$(FBX_O)/%.o: $(FBX_TOP)/%.c
	@mkdir -p $(@D)
	$(CC) $(FBX_CFLAGS) $(FBX_INC) -MD -MP -c $< -o $@
$(FBX_O)/%.o: $(FBX_TOP)/%.s
	@mkdir -p $(@D)
	$(CC) $(FBX_TARGET) -pthread -matomics -mbulk-memory -c $< -o $@
-include $(wildcard $(FBX_O)/*/*.d $(FBX_O)/*/*/*.d $(FBX_O)/*/*/*/*.d $(FBX_O)/*/*/*/*/*.d $(FBX_O)/*/*/*/*/*/*.d)

# The command start file (_start -> __main_void -> main), as the legacy shelf's.
FBX_CRT_OBJ = $(FBX_O)/libc-bottom-half/crt/crt1-command.o
$(FBX_CRT_OBJ): FBX_INC = $(FBX_INC_BOTTOM) -D__FBX_LINUX_STATIC_CRT
lib/fbx/crt1.o: $(FBX_CRT_OBJ)
	@mkdir -p $(@D)
	cp $< $@

# $(sort) also dedupes: the shared manifest names a few sources both
# explicitly and through a directory wildcard (__stack_chk_fail.c, thrd_sleep.c).
FBX_LIBC_OBJS = $(sort $(FBX_DLMALLOC_OBJS) $(FBX_BOTTOM_OBJS) $(FBX_TOP_OBJS) $(FBX_LINUX_OBJS) $(FBX_WIRE_OBJ))
fbx-objs: $(FBX_LIBC_OBJS)

# The process-wide exception tags, for the static libc.a only (see each .S).
FBX_TAG_OBJ = $(FBX_O)/fbx/c_longjmp.o $(FBX_O)/fbx/cpp_exception.o
$(FBX_O)/fbx/%.o: $(srcdir)/src/fbx/%.S
	@mkdir -p $(@D)
	$(CC) $(FBX_TARGET) -fwasm-exceptions -c $< -o $@

lib/fbx/libc.a: $(FBX_LIBC_OBJS) $(FBX_TAG_OBJ)
	@mkdir -p $(@D)
	rm -f $@
	$(FBX_AR) crs $@ $(sort $^)

# The shared provider: every libc object (not the tag) and compiler-rt's builtins, every
# defined symbol exported (a thin main resolves any libc symbol at load),
# undefined ones imported dynamically. --shared-memory with atomics: this
# module has TLS, and lld miscompiles a TLS module without it (legacy #2EK).
# The memory maximum is the legacy providers' (4 GiB / 8 GiB). wasm dylink.0
# has no soname; the file NAME is the family identity the loader (L4c) keys on.
#
# firebox#TZZ: the provider is fork-capable, as every module the muslfirebox
# driver links is. fork(), vfork() and every syscall that may sleep unwind the
# whole stack with Asyncify, and libc's frames are on it (fork itself, and
# __wasilibc_start_main beneath main), so the provider gets the pass the
# driver runs after each link, from the same tool: the legacy family's
# asyncified provider is the same one `--asyncify` over the plain bytes. The
# -O2 after it is the driver's: unoptimized, the provider is 2.15 times the
# plain one; with it 1.36 times (MEASURED, wasm32, 935688 -> 1274148 bytes).
# FBX_TRANSFORM must be Firebox's Binaryen (packages/fbx-transform): a stock
# wasm-opt aborts on this provider's exnref try_table.
# The plain link is named as the provider is (in its own directory), since
# wasm-ld records the output's file name in the module.
FBX_TRANSFORM ?= fbx-transform
lib/fbx/plain/$(FBX_SONAME): $(FBX_LIBC_OBJS)
	@mkdir -p $(@D)
	$(FBX_LD) --experimental-pic -shared $(if $(filter wasm64,$(ARCH)),-mwasm64) \
		--shared-memory --import-memory --max-memory=$(if $(filter wasm64,$(ARCH)),8589934592,4294967296) \
		--extra-features=atomics --extra-features=bulk-memory --extra-features=mutable-globals \
		$(FBX_LIBC_OBJS) --whole-archive $(FBX_BUILTINS) --no-whole-archive \
		--export-all --unresolved-symbols=import-dynamic \
		--export=__tls_base --export=__tls_size --export=__tls_align --export=__wasm_init_tls \
		--export-if-defined=__wasm_apply_tls_relocs --export-if-defined=__wasm_apply_data_relocs \
		-o $@
lib/fbx/$(FBX_SONAME): lib/fbx/plain/$(FBX_SONAME)
	$(FBX_TRANSFORM) $< --asyncify '--no-inline=*' -O2 -g \
		$(if $(filter wasm64,$(ARCH)),--enable-memory64) -o $@.tmp
	mv $@.tmp $@

fbx-provider: lib/fbx/libc.a lib/fbx/$(FBX_SONAME) lib/fbx/crt1.o

# ---------------------------------------------------------------------------
# firebox#B16 L10: the linux-family sysroot, in the layout the substrate
# serves (firebox `crates/firebox-runtime/providers/libc/linux/`) and the
# muslfirebox clang driver (B16 L1) searches with --sysroot=/usr:
#
#   lib/fbx/sysroot/
#     lib/$(ARCH)-linux-muslfirebox/$(FBX_SONAME)      the provider (-> /lib/<multiarch>/)
#     usr/lib/$(ARCH)-linux-muslfirebox/
#       $(FBX_SONAME) -> ../../../lib/...              the link-time name (symlink)
#       Scrt1.o crt1.o                                 PIE and non-PIE start files
#       libm.a librt.a libpthread.a ... (empty)        musl's empty archives: libm,
#                                                      libpthread etc. ARE libc, as in
#                                                      musl, and `-lm` must still resolve
#       static/crt1.o static/libc.a                    only -static searches here
#     usr/include/$(ARCH)-linux-muslfirebox/           musl's headers for this width
#
# No libc.a and no libc.so in the multiarch dir (PLAN-r4 P0-2): a bare `-lc`
# that reaches wasm-ld fails loudly, and the driver names libc itself. The
# Linux uapi is NOT here: it is one width-independent tree (riscv's asm/ keys
# on __BITS_PER_LONG), and the substrate serves $(UAPI_TAR) itself at
# /usr/include, where Debian's linux-libc-dev puts it. The tar is served as a
# tar for the same case-sensitivity reason install-uapi gives, and nothing
# here extracts it, so this target is correct on a case-insensitive volume.
#
# A libc BODY fix changes exactly two files here, the provider and
# static/libc.a; the headers and start files keep their bytes. That is what
# lets the substrate own them (#1N5 S19-lite: such a fix rebuilds 0 packages).
FBX_MULTIARCH = $(ARCH)-linux-muslfirebox
FBX_SYSROOT = lib/fbx/sysroot
FBX_SYS_LIB = $(FBX_SYSROOT)/usr/lib/$(FBX_MULTIARCH)
FBX_SYS_INC = $(FBX_SYSROOT)/usr/include/$(FBX_MULTIARCH)

# The start files. Scrt1.o is the PIC command start file (the one fbx-provider
# calls lib/fbx/crt1.o); crt1.o is the same source without -fPIC; the static
# one adds the identity mark (crt/fbx_static_crt1.c).
FBX_NOPIC_CFLAGS = $(filter-out -fPIC,$(FBX_CFLAGS)) -fno-pic
# (crt1-command.c includes the linux family's __main_void bridge, firebox#EEA.)
$(FBX_O)/sysroot/crt1.o: $(FBX_TOP)/libc-bottom-half/crt/crt1-command.c $(FBX_TOP)/libc-bottom-half/sources/__main_void.c
	@mkdir -p $(@D)
	$(CC) $(FBX_NOPIC_CFLAGS) $(FBX_INC_BOTTOM) -c $< -o $@
$(FBX_O)/sysroot/static_crt1.o: $(srcdir)/crt/fbx_static_crt1.c $(FBX_TOP)/libc-bottom-half/crt/crt1-command.c \
		$(FBX_TOP)/libc-bottom-half/sources/__main_void.c
	@mkdir -p $(@D)
	$(CC) $(FBX_NOPIC_CFLAGS) $(FBX_INC_BOTTOM) -I$(FBX_TOP)/libc-bottom-half/crt -c $< -o $@

$(FBX_SYSROOT)/lib/$(FBX_MULTIARCH)/$(FBX_SONAME): lib/fbx/$(FBX_SONAME)
$(FBX_SYS_LIB)/Scrt1.o: $(FBX_CRT_OBJ)
$(FBX_SYS_LIB)/crt1.o: $(FBX_O)/sysroot/crt1.o
$(FBX_SYS_LIB)/static/crt1.o: $(FBX_O)/sysroot/static_crt1.o
$(FBX_SYS_LIB)/static/libc.a: lib/fbx/libc.a
FBX_SYS_COPIES = $(FBX_SYSROOT)/lib/$(FBX_MULTIARCH)/$(FBX_SONAME) $(FBX_SYS_LIB)/Scrt1.o \
	$(FBX_SYS_LIB)/crt1.o $(FBX_SYS_LIB)/static/crt1.o $(FBX_SYS_LIB)/static/libc.a
$(FBX_SYS_COPIES):
	@mkdir -p $(@D)
	cp $< $@

# The link-time name of the provider, as a relative symlink to the one the
# loader finds at /lib/<multiarch> (Debian's /usr/lib/<multiarch>/libc.so
# points at /lib the same way): the driver names libc by the path it finds
# here, and records the file's own name, the soname, in NEEDED.
$(FBX_SYS_LIB)/$(FBX_SONAME): | $(FBX_SYSROOT)/lib/$(FBX_MULTIARCH)/$(FBX_SONAME)
	@mkdir -p $(@D)
	ln -sfn ../../../lib/$(FBX_MULTIARCH)/$(FBX_SONAME) $@

# firebox#1M0: plus libatomic. On Linux it is the compiler's (gcc's
# libatomic.so), not musl's, and a 32-bit target links it for the atomics its
# ISA lacks (openssl-sys passes -latomic on every 32-bit Linux). wasm's atomics
# are native at both widths, and compiler-rt's builtins carry the rest, so the
# archive is empty, as the libraries above are: `-latomic` resolves, and an
# atomic nothing provides is still an undefined symbol at link time.
FBX_SYS_EMPTY = $(EMPTY_LIB_NAMES:%=$(FBX_SYS_LIB)/lib%.a) $(FBX_SYS_LIB)/libatomic.a
$(FBX_SYS_EMPTY):
	@mkdir -p $(@D)
	rm -f $@
	$(FBX_AR) rc $@

# What the loader supplies to every process, as ld.so supplies its own
# symbols: the __c_longjmp and __cpp_exception tags (the provider imports them
# from env too). A wasm-ld stub library naming them, which the muslfirebox
# driver puts on a PIE's link line (firebox#B16 L10): wasm-ld binds no tag
# through a shared library, so without it a PIE using setjmp or C++ EH fails
# `undefined symbol: __c_longjmp`, and only these names become imports.
#
# firebox#J38: plus the start path's reference to `main`, which Linux's crt1
# makes and the wasm names of main cannot. A main(int, char **) defines only
# __main_argc_argv (clang's wasm name for it), and a main(void) defines main
# and __main_void but not that, so no one undefined name pulls a main of
# either shape out of an archive. crt1's weak __main_void bridge references
# __main_argc_argv: that pulls an archive's two-argument main, and leaves an
# archive's main(void) alone when the program has a main of its own (#EEA).
# The stub line is the rest. wasm-ld applies a stub entry after every input
# has been read, wherever the user put -lc, and only to a symbol still
# undefined then: it requires `main` and extracts the archive member that
# defines it (libssh2's librunner.a(runner.o)). That member's strong
# __main_void replaces the bridge, the bridge is collected, and the name the
# line would import is referenced by nothing. With no main anywhere the link
# fails "undefined symbol: main. Required by main", as on Linux.
#
# What else the line does (MEASURED, both widths, test/linux/main-link):
# - wasm-ld exports a stub entry's dependencies, so a main(void) PIE exports
#   `main`. At default visibility under the driver's --export-dynamic it
#   already did, and the module is byte-identical; with -fvisibility=hidden
#   or --no-export-dynamic it now exports `main`, and dlsym finds it where
#   Linux's returns NULL.
# - A main of no standard shape (`int main(int)`, `void main(void)`; clang
#   refuses four parameters for this triple) defines `main` and neither
#   __main_argc_argv nor a strong __main_void, so the bridge stays live and
#   the name IS imported: the PIE links and fails at load, "undefined symbol:
#   __main_argc_argv", exit 127. It failed the link before. Linux runs it.
# - A program whose only entry is a strong __main_void, and a -shared module
#   that references __main_argc_argv, now fail the link "undefined symbol:
#   main", as a program or library needing a main it lacks does on Linux.
# It is PIE-only. The driver puts no stub on a -static line, and a libc.a
# member cannot stand in for it: --export-if-defined=__main_argc_argv
# extracts any lazy definition of that name, and a user's -lc can precede
# the archive holding main. A -static program whose only main is an
# archive's main(void) still fails the link "undefined symbol: main". Both
# that and the non-standard mains close only when every main defines one
# name, in clang (#J38).
FBX_SYS_STUB = $(FBX_SYS_LIB)/firebox-loader.stub
$(FBX_SYS_STUB):
	@mkdir -p $(@D)
	printf '#STUB\n__c_longjmp\n__cpp_exception\n__main_argc_argv: main\n' > $@

# musl's install-headers rules, aimed at the sysroot (install-uapi excepted).
FBX_SYS_HEADERS = $(ALL_INCLUDES:include/%=$(FBX_SYS_INC)/%)
$(FBX_SYS_INC)/bits/%: $(srcdir)/arch/$(ARCH)/bits/%
	$(INSTALL) -D -m 644 $< $@
$(FBX_SYS_INC)/bits/%: $(srcdir)/arch/generic/bits/%
	$(INSTALL) -D -m 644 $< $@
$(FBX_SYS_INC)/bits/%: obj/include/bits/%
	$(INSTALL) -D -m 644 $< $@
$(FBX_SYS_INC)/%: $(srcdir)/include/%
	$(INSTALL) -D -m 644 $< $@

fbx-sysroot: $(FBX_SYS_COPIES) $(FBX_SYS_LIB)/$(FBX_SONAME) $(FBX_SYS_EMPTY) $(FBX_SYS_STUB) $(FBX_SYS_HEADERS)

.PHONY: fbx-wire-types fbx-wire fbx-objs fbx-provider fbx-sysroot
endif

# firebox#J38, #EEA: which `main` the start path takes, and from where.
#
# Linux's crt1 references `main`: an archive member that defines main is
# extracted exactly when the program defines none, whatever main's shape or
# where -lc sits. On wasm the shapes once had no name in common, so the linux
# family's clang gives every C main shape the one name its start file
# references, __main_argc_argv (#68Y for argc/argv/envp, #J38 for the rest).
# Every row asserts what Linux does, so the matrix is its own oracle: on the
# pinned Alpine abbc135a7d39 every row prints `ok`.
#
#   row              program inputs             Linux
#   obj-void         pv.o                       runs the program's main(void)
#   obj-argv         pa.o                       runs the program's main(argc, argv)
#   obj-envp         pe.o                       runs the program's main(argc, argv, envp)
#   obj-one-arg      m1.o                       runs `int main(int)`
#   obj-void-ret     vm.o                       runs `void main(void)` (exit status not checked)
#   obj-weak-void    wv.o                       runs a weak main(void)
#   ar-void          t.o librv.a                extracts the archive's main(void) (libssh2 librunner.a)
#   ar-weak-void     t.o librw.a                extracts the archive's weak main(void)
#   ar-argv          libra.a                    extracts the archive's main(argc, argv) (flex -lfl)
#   own-argv         pa.o librv.a               the archive's main(void) is not extracted (#EEA)
#   own-void         pv.o librv.a               the archive's main(void) is not extracted
#   own-envp         pe.o librv.a               the archive's main(void) is not extracted
#   own-void-ar-argv pv.o librx.a               the archive's main(argc, argv) is not extracted
#   no-main          t.o                        the link fails: undefined main
#   foreign-main     fm.o                       runs a `main` no C front end compiled (Rust #![no_main]; fm.ll on wasm)
#   dup-main         pv.o pa.o                  the link fails: main defined twice
#   weak-argv        wv.o pa.o                  runs the strong main(argc, argv), not the weak main(void)
#   weak-one-arg     wv.o m1.o                  runs the strong `int main(int)`
#   weak-void-ret    wv.o vm.o                  runs the strong `void main(void)`
#   weak-envp        wv.o pe.o                  runs the strong main(argc, argv, envp)
#   foreign-weak     fm.o wv.o                  runs the strong foreign main, not the weak main(void)
#   char-weak        cm.o wv.o                  runs the strong `char main(void)`
#   dup-shape        m1.o fm.o                  the link fails: main defined twice, in two shapes
#   caller           wv.o m1c.o callm.o         a call to main by name reaches the strong main
#   proto-caller     wv.o pu.o usev.o           a call through `int main(void)` reaches the strong main(argc, argv)
#   proto-call       pu.o usev.o                as proto-caller, with no weak main
#   addr-caller      wvaddr.o pu.o              &main taken through `int main(void)` is the strong main
#   argv-caller      pc.o callm.o               a call to main(7) reaches main(argc, argv)
#   argv-caller-weak wv.o pc.o callm.o          as argv-caller, beside a weak main(void): main(7) keeps its 7
#   ar-first-main    libcm.a libpa.a            the first archive's main is the one extracted
#   variadic-envp    va2.o                      `int main(int, char **, ...)` reads envp with va_arg
#   nogc-void        pv.o, --no-gc-sections     runs the program's main(void)
#   lc-ar-argv       t.o -lc libra.a            as ar-argv, with -lc ahead of the archive
#   lc-ar-void       t.o -lc librv.a            as ar-void, with -lc ahead of the archive
#   lc-own-nogc      -lc pa.o, --no-gc-sections runs the program's main(argc, argv)
#   nostart          -nostartfiles nostart.o    runs the program's own _start
#   shared-callmain  -shared callmain.pic.o     links a library that calls main(argc, argv)
#   reactor (WASM=1) -nostartfiles --no-entry reactor.o   links (wasm only)
#
# A row Firebox is known to fail carries the failure it must fail with (the
# XF_* variables): `xfail` when that text ends a line of the output, `not
# ok` (counted) when the row fails any other way, `XPASS` when it gives
# Linux's answer. One is known:
# - nostart and reactor as PIEs fail the link "__wasm_call_dtors must be a
#   function", at the pinned sysroot too (cause not investigated); -static
#   links them.
# Objects from a clang without #J38 fail obj-one-arg, obj-void-ret,
# obj-weak-void, ar-void, ar-weak-void, own-void-ar-argv, nogc-void,
# lc-ar-void, dup-main, weak-one-arg, weak-void-ret and weak-envp.
#
# Usage (one width, one link mode per run; the exit status is the number of
# rows `not ok`):
#   Linux:   make -f <this> O=<dir>                         [LDFLAGS=-static]
#   Firebox: make -f <this> O=<dir> WASM=1 AR=<llvm-ar> CC=<clang> \
#              CFLAGS='--target=wasm32-unknown-linux-muslfirebox --sysroot=<root>/usr -resource-dir <rt>' \
#              RUN='timeout -s KILL 60 firebox run'         [LDFLAGS=-static]
#   shared-callmain is skipped under -static.

srcdir := $(patsubst %/,%,$(dir $(lastword $(MAKEFILE_LIST))))
CC = cc
AR = ar
CFLAGS =
LDFLAGS =
RUN =
O = out
WASM =

# In row fields `+` is a space, `~` a backquote, `^` a single quote, and `-`
# empty. A failure text matches only as the END of a line of the output or
# link log, so "undefined symbol: missing" does not match missing_too.
STATIC := $(filter -static,$(LDFLAGS))
NOMAIN_ERR := $(if $(WASM),crt1.o:+undefined+symbol:+main,undefined+reference+to+~main^)
# GNU ld ends the line after naming main: "multiple definition of `main';
# pv.o:pv.c:(.text+0x0): first defined here".
DUP_ERR := $(if $(WASM),duplicate+symbol:+main,first+defined+here)
XF_NOSTART := $(if $(WASM),$(if $(STATIC),-,__wasm_call_dtors+must+be+a+function),-)
ROW_REACTOR = reactor@-nostartfiles+-Wl,--no-entry+-Wl,--export=libfn@reactor.o@LINKED@$(XF_NOSTART)
ROW_SHARED = shared-callmain@-shared@callmain.pic.o@LINKED@-

# row@link flags@inputs@what Linux does@failure text. What Linux does: the
# first lines the program prints, `/` between them, and exit 0 (a leading
# `?`: exit status not checked); LINKFAIL, Linux refuses the link, and the failure text is the
# error it must refuse it with; LINKED, link and do not run. Otherwise the
# failure text is the known Firebox failure.
ROWS = obj-void@-@pv.o@prog-main-void@- \
	obj-argv@-@pa.o@prog-main-argc=2,x@- \
	obj-envp@-@pe.o@prog-main-envp=2,set@- \
	obj-one-arg@-@m1.o@one-arg-main=2@- \
	obj-void-ret@-@vm.o@?void-main@- \
	obj-weak-void@-@wv.o@weak-main-void@- \
	ar-void@-@t.o+librv.a@archive-main-void,test@- \
	ar-weak-void@-@t.o+librw.a@archive-main-void,test@- \
	ar-argv@-@libra.a@archive-main-argc=2@- \
	own-argv@-@pa.o+librv.a@prog-main-argc=2,x@- \
	own-void@-@pv.o+librv.a@prog-main-void@- \
	own-envp@-@pe.o+librv.a@prog-main-envp=2,set@- \
	own-void-ar-argv@-@pv.o+librx.a@prog-main-void@- \
	no-main@-@t.o@LINKFAIL@$(NOMAIN_ERR) \
	foreign-main@-@fm.o@foreign-main=2@- \
	dup-main@-@pv.o+pa.o@LINKFAIL@$(DUP_ERR) \
	weak-argv@-@wv.o+pa.o@prog-main-argc=2,x@- \
	weak-one-arg@-@wv.o+m1.o@one-arg-main=2@- \
	weak-void-ret@-@wv.o+vm.o@?void-main@- \
	weak-envp@-@wv.o+pe.o@prog-main-envp=2,set@- \
	foreign-weak@-@fm.o+wv.o@foreign-main=2@- \
	char-weak@-@cm.o+wv.o@char-main@- \
	dup-shape@-@m1.o+fm.o@LINKFAIL@$(DUP_ERR) \
	caller@-@wv.o+m1c.o+callm.o@strong-one-arg=2/strong-one-arg=7@- \
	proto-caller@-@wv.o+pu.o+usev.o@pu-main/pu-main@- \
	proto-call@-@pu.o+usev.o@pu-main/pu-main@- \
	addr-caller@-@wvaddr.o+pu.o@pu-main/pu-main@- \
	argv-caller@-@pc.o+callm.o@argc=2/argc=7@- \
	argv-caller-weak@-@wv.o+pc.o+callm.o@argc=2/argc=7@- \
	ar-first-main@-@libcm.a+libpa.a@char-main@- \
	variadic-envp@-@va2.o@va2+argc=2+envp=set@- \
	nogc-void@-Wl,--no-gc-sections@pv.o@prog-main-void@- \
	lc-ar-argv@-@t.o+-lc+libra.a@archive-main-argc=2@- \
	lc-ar-void@-@t.o+-lc+librv.a@archive-main-void,test@- \
	lc-own-nogc@-Wl,--no-gc-sections@-lc+pa.o@prog-main-argc=2,x@- \
	nostart@-nostartfiles@nostart.o@nostart@$(XF_NOSTART) \
	$(if $(STATIC),,$(ROW_SHARED)) \
	$(if $(WASM),$(ROW_REACTOR))

INPUTS = $(addprefix $(O)/,pv.o pa.o pe.o t.o m1.o vm.o wv.o fm.o cm.o m1c.o callm.o nostart.o callmain.pic.o \
	pu.o usev.o wvaddr.o pc.o va2.o librv.a librw.a libra.a librx.a libcm.a libpa.a) $(if $(WASM),$(O)/reactor.o)

check: $(INPUTS)
	@endl() { printf '%s\n' "$$1" | awk -v p="$$2" \
	  'length($$0) >= length(p) && substr($$0, length($$0) - length(p) + 1) == p { f = 1 } END { exit !f }'; }; \
	fail=0; for r in $(ROWS); do \
	  name=$${r%%@*}; r=$${r#*@}; lf=$${r%%@*}; r=$${r#*@}; ins=$${r%%@*}; r=$${r#*@}; \
	  want=$${r%%@*}; xf=$${r#*@}; \
	  [ "$$lf" = - ] && lf=; lf=$$(echo "$$lf" | tr + ' '); ins=$$(echo "$$ins" | tr + ' '); want=$$(printf '%s' "$$want" | tr + ' '); \
	  [ "$$xf" = - ] && xf=; xf=$$(printf '%s' "$$xf" | tr '+~^' " \`'"); \
	  rm -f $(O)/$$name; \
	  (cd $(O) && $(CC) $(CFLAGS) $(LDFLAGS) $$lf $$ins -o $$name) > $(O)/$$name.log 2>&1; \
	  pass=; out=$$(cat $(O)/$$name.log); \
	  if [ "$$want" = LINKFAIL ]; then \
	    if [ ! -f $(O)/$$name ] && endl "$$out" "$$xf"; then echo "ok $$name"; \
	    else echo "not ok $$name: $$(printf '%s' "$$out" | tr '\n' ' ' | cut -c1-300) (want the link to fail: $$xf)"; \
	      fail=$$((fail + 1)); fi; \
	    continue; \
	  elif [ "$$want" = LINKED ]; then \
	    [ -f $(O)/$$name ] && pass=1; \
	  elif [ -f $(O)/$$name ]; then \
	    out=$$($(RUN) $(O)/$$name x 2>&1; echo " exit=$$?"); \
	    w=$$(printf '%s\n' "$${want#\?}" | tr / '\n'); \
	    got=$$(printf '%s\n' "$$out" | head -n $$(printf '%s\n' "$$w" | wc -l)); \
	    case "$$want" in \
	      "?"*) [ "$$got" = "$$w" ] && pass=1;; \
	      *) [ "$$got" = "$$w" ] && endl "$$out" " exit=0" && pass=1;; \
	    esac; \
	  fi; \
	  if [ -n "$$pass" ]; then \
	    if [ -n "$$xf" ]; then echo "XPASS $$name"; else echo "ok $$name"; fi; \
	  elif [ -n "$$xf" ] && endl "$$out" "$$xf"; then echo "xfail $$name: $$xf"; \
	  else echo "not ok $$name: $$(printf '%s' "$$out" | tr '\n' ' ' | cut -c1-300) (want $$want$${xf:+, or the known failure: $$xf})"; \
	    fail=$$((fail + 1)); fi; \
	done; exit $$fail

$(O)/%.o: $(srcdir)/%.c
	@mkdir -p $(O)
	$(CC) $(CFLAGS) -c $< -o $@

# On wasm, foreign-main's `main` comes from LLVM IR, as rustc emits it; an
# asm label in C is still compiled by clang as main (fm.c is for Linux).
ifneq ($(WASM),)
$(O)/fm.o: $(srcdir)/fm.ll
	@mkdir -p $(O)
	$(CC) $(CFLAGS) -c $< -o $@
endif

$(O)/%.pic.o: $(srcdir)/%.c
	@mkdir -p $(O)
	$(CC) $(CFLAGS) -fPIC -c $< -o $@

$(O)/lib%.a: $(O)/%.o
	rm -f $@
	$(AR) rc $@ $<

.PHONY: check

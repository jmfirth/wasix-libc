# firebox#J38, #EEA: which `main` the start path takes, and from where.
#
# Linux's crt1 references `main`: an archive member that defines main is
# extracted exactly when the program defines none, whatever main's shape or
# where -lc sits. On wasm the shapes have no name in common (main(int, char **)
# is __main_argc_argv; main(void) is main, __main_void and __original_main),
# so the linux family resolves them in two places: crt1's weak __main_void
# bridge, and, on a dynamic link, the sysroot's firebox-loader.stub. Every
# row asserts what Linux does, so the matrix is its own oracle: on the pinned
# Alpine abbc135a7d39 every row prints `ok`.
#
#   row                program inputs           Linux
#   obj-void           pv.o                     runs the program's main(void)
#   obj-argv           pa.o                     runs the program's main(argc, argv)
#   obj-envp           pe.o                     runs the program's main(argc, argv, envp)
#   ar-void            t.o librv.a              extracts the archive's main(void) (libssh2 librunner.a)
#   ar-argv            libra.a                  extracts the archive's main(argc, argv) (flex -lfl)
#   own-argv           pa.o librv.a             the archive's main(void) is not extracted (#EEA)
#   own-void           pv.o librv.a             the archive's main(void) is not extracted
#   own-envp           pe.o librv.a             the archive's main(void) is not extracted
#   own-void-ar-argv   pv.o librx.a             the archive's main(argc, argv) is not extracted
#   no-main            t.o                      the link fails: undefined main
#   lc-ar-argv         t.o -lc libra.a          as ar-argv, with -lc ahead of the archive
#   lc-ar-void         t.o -lc librv.a          as ar-void, with -lc ahead of the archive
#   lc-own-nogc        -lc pa.o, --no-gc-sections   runs the program's main(argc, argv)
#   nostart            -nostartfiles nostart.o  runs the program's own _start
#   main-one-arg       m1.o                     runs `int main(int)`
#   reactor (WASM=1)   -nostartfiles --no-entry reactor.o   links (wasm only)
#
# A row Firebox is known to fail carries the failure it must fail with (the
# XFAIL_* variables): `xfail` when the output contains it, `not ok` (counted)
# when the row fails any other way, `XPASS` when it gives Linux's answer.
# Known failures, each closed only when every main shape defines one name in
# clang (#J38):
# - own-void-ar-argv: crt1's bridge references __main_argc_argv, which a
#   main(void) does not define, so the archive's main is extracted and its
#   undefined `missing` fails the link.
# - ar-void, lc-ar-void under -static: no stub reaches a -static link, and
#   nothing else asks for `main`.
# - main-one-arg: it defines `main` only. A PIE links and fails at load on the
#   imported __main_argc_argv; -static fails the link.
# And one that is not about main: nostart and reactor as PIEs fail the link
# "__wasm_call_dtors must be a function", at the pinned sysroot too
# (cause not investigated); -static links them.
#
# Usage (one width, one link mode per run; the exit status is the number of
# rows `not ok`):
#   Linux:   make -f <this> O=<dir>                         [LDFLAGS=-static]
#   Firebox: make -f <this> O=<dir> WASM=1 AR=<llvm-ar> CC=<clang> \
#              CFLAGS='--target=wasm32-unknown-linux-muslfirebox --sysroot=<root>/usr -resource-dir <rt>' \
#              RUN='timeout -s KILL 60 firebox run'         [LDFLAGS=-static]

srcdir := $(patsubst %/,%,$(dir $(lastword $(MAKEFILE_LIST))))
CC = cc
AR = ar
CFLAGS =
LDFLAGS =
RUN =
O = out
WASM =

# In row fields `+` is a space and `-` is empty.
STATIC := $(filter -static,$(LDFLAGS))
XF_AR_VOID := $(if $(WASM),$(if $(STATIC),crt1.o:+undefined+symbol:+main,-),-)
XF_ONE_ARG := $(if $(WASM),$(if $(STATIC),crt1.o:+undefined+symbol:+main,undefined+symbol:+__main_argc_argv),-)
XF_AR_ARGV := $(if $(WASM),undefined+symbol:+missing,-)
XF_NOSTART := $(if $(WASM),$(if $(STATIC),-,__wasm_call_dtors+must+be+a+function),-)
ROW_REACTOR = reactor@-nostartfiles+-Wl,--no-entry+-Wl,--export=libfn@reactor.o@LINKED@$(XF_NOSTART)

# row@link flags@inputs@the first line Linux prints (LINKFAIL: Linux refuses
# the link; LINKED: wasm only, link and do not run)@the known Firebox failure
ROWS = obj-void@-@pv.o@prog-main-void@- \
	obj-argv@-@pa.o@prog-main-argc=2,x@- \
	obj-envp@-@pe.o@prog-main-envp=2,set@- \
	ar-void@-@t.o+librv.a@archive-main-void,test@$(XF_AR_VOID) \
	ar-argv@-@libra.a@archive-main-argc=2@- \
	own-argv@-@pa.o+librv.a@prog-main-argc=2,x@- \
	own-void@-@pv.o+librv.a@prog-main-void@- \
	own-envp@-@pe.o+librv.a@prog-main-envp=2,set@- \
	own-void-ar-argv@-@pv.o+librx.a@prog-main-void@$(XF_AR_ARGV) \
	no-main@-@t.o@LINKFAIL@- \
	lc-ar-argv@-@t.o+-lc+libra.a@archive-main-argc=2@- \
	lc-ar-void@-@t.o+-lc+librv.a@archive-main-void,test@$(XF_AR_VOID) \
	lc-own-nogc@-Wl,--no-gc-sections@-lc+pa.o@prog-main-argc=2,x@- \
	nostart@-nostartfiles@nostart.o@nostart@$(XF_NOSTART) \
	main-one-arg@-@m1.o@one-arg-main=2@$(XF_ONE_ARG) \
	$(if $(WASM),$(ROW_REACTOR))

INPUTS = $(addprefix $(O)/,pv.o pa.o pe.o t.o m1.o nostart.o librv.a libra.a librx.a) \
	$(if $(WASM),$(O)/reactor.o)

check: $(INPUTS)
	@fail=0; for r in $(ROWS); do \
	  name=$${r%%@*}; r=$${r#*@}; lf=$${r%%@*}; r=$${r#*@}; ins=$${r%%@*}; r=$${r#*@}; \
	  want=$${r%%@*}; xf=$${r#*@}; \
	  [ "$$lf" = - ] && lf=; lf=$$(echo "$$lf" | tr + ' '); ins=$$(echo "$$ins" | tr + ' '); \
	  [ "$$xf" = - ] && xf=; xf=$$(echo "$$xf" | tr + ' '); \
	  rm -f $(O)/$$name; \
	  (cd $(O) && $(CC) $(CFLAGS) $(LDFLAGS) $$lf $$ins -o $$name) > $(O)/$$name.log 2>&1; \
	  if [ "$$want" = LINKFAIL ]; then \
	    if [ -f $(O)/$$name ]; then got=linked; else got=LINKFAIL; fi; \
	  elif [ "$$want" = LINKED ]; then \
	    if [ -f $(O)/$$name ]; then got=LINKED; else got="link failed: $$(cat $(O)/$$name.log)"; fi; \
	  elif [ -f $(O)/$$name ]; then \
	    got=$$($(RUN) $(O)/$$name x 2>&1; echo " exit=$$?"); \
	    case "$$got" in "$$want"*" exit=0") got=$$want;; esac; \
	  else got="link failed: $$(cat $(O)/$$name.log)"; fi; \
	  got=$$(printf '%s' "$$got" | tr '\n' ' '); \
	  if [ "$$got" = "$$want" ]; then \
	    if [ -n "$$xf" ]; then echo "XPASS $$name"; else echo "ok $$name"; fi; \
	  elif [ -n "$$xf" ] && case "$$got" in *"$$xf"*) true;; *) false;; esac; then \
	    echo "xfail $$name: $$xf"; \
	  else echo "not ok $$name: $$(echo "$$got" | cut -c1-300) (want $$want$${xf:+, or the known failure: $$xf})"; \
	    fail=$$((fail + 1)); fi; \
	done; exit $$fail

$(O)/%.o: $(srcdir)/%.c
	@mkdir -p $(O)
	$(CC) $(CFLAGS) -c $< -o $@

$(O)/lib%.a: $(O)/%.o
	rm -f $@
	$(AR) rc $@ $<

.PHONY: check

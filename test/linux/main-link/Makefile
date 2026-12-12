# firebox#J38, #EEA: which `main` the start path takes, and from where.
#
# Linux's crt1 references `main`: an archive member that defines main is
# extracted exactly when the program defines none, whatever main's shape. On
# wasm the shapes have no name in common (main(int, char **) is
# __main_argc_argv; main(void) is main, __main_void and __original_main), so
# the linux family's start path resolves them in two places: crt1's weak
# __main_void bridge, and the end of the link (the sysroot's
# firebox-loader.stub for a dynamic link, static/libc.a's fbx_static_main.o for
# -static). Every row asserts what Linux does, so the matrix is its own oracle:
# on the pinned Alpine abbc135a7d39 every row prints `ok`.
#
#   row          program inputs     Linux
#   obj-void     pv.o               runs the program's main(void)
#   obj-argv     pa.o               runs the program's main(argc, argv)
#   obj-envp     pe.o               runs the program's main(argc, argv, envp)
#   ar-void      t.o librv.a        extracts the archive's main(void)   (libssh2 librunner.a, #J38)
#   ar-argv      libra.a            extracts the archive's main(argc, argv)  (flex -lfl)
#   own-argv     pa.o librv.a       the archive's main(void) is not extracted (#EEA)
#   own-void     pv.o librv.a       the archive's main(void) is not extracted
#   own-envp     pe.o librv.a       the archive's main(void) is not extracted
#   no-main      t.o                the link fails: undefined main
#   xfail-own-void-ar-argv  pv.o librx.a   the archive's main(argc, argv) is not extracted.
#                On wasm it is (crt1's bridge references __main_argc_argv, which
#                a main(void) does not define), and its undefined `missing`
#                fails the link: #J38's remaining half, closed only when every
#                main shape defines one name. Reported, not counted.
#
# Usage (one width, one link mode per run; the exit status is the number of
# failed rows):
#   Linux:   make -f <this> O=<dir>                         [LDFLAGS=-static]
#   Firebox: make -f <this> O=<dir> AR=<llvm-ar> CC=<clang> \
#              CFLAGS='--target=wasm32-unknown-linux-muslfirebox --sysroot=<root>/usr -resource-dir <rt>' \
#              RUN='timeout -s KILL 60 firebox run'         [LDFLAGS=-static]

srcdir := $(patsubst %/,%,$(dir $(lastword $(MAKEFILE_LIST))))
CC = cc
AR = ar
CFLAGS =
LDFLAGS =
RUN =
O = out

# row@inputs (+-joined)@the first line Linux prints, or LINKFAIL
ROWS = obj-void@pv.o@prog-main-void \
	obj-argv@pa.o@prog-main-argc=2,x \
	obj-envp@pe.o@prog-main-envp=2,set \
	ar-void@t.o+librv.a@archive-main-void,test \
	ar-argv@libra.a@archive-main-argc=2 \
	own-argv@pa.o+librv.a@prog-main-argc=2,x \
	own-void@pv.o+librv.a@prog-main-void \
	own-envp@pe.o+librv.a@prog-main-envp=2,set \
	no-main@t.o@LINKFAIL \
	xfail-own-void-ar-argv@pv.o+librx.a@prog-main-void

INPUTS = $(addprefix $(O)/,pv.o pa.o pe.o t.o librv.a libra.a librx.a)

check: $(INPUTS)
	@fail=0; for r in $(ROWS); do \
	  name=$${r%%@*}; rest=$${r#*@}; ins=$$(echo "$${rest%%@*}" | tr + ' '); want=$${rest#*@}; \
	  rm -f $(O)/$$name; \
	  (cd $(O) && $(CC) $(CFLAGS) $(LDFLAGS) $$ins -o $$name) > $(O)/$$name.log 2>&1; \
	  if [ "$$want" = LINKFAIL ]; then \
	    if [ -f $(O)/$$name ]; then got="linked"; else got=LINKFAIL; fi; \
	  elif [ -f $(O)/$$name ]; then \
	    got=$$($(RUN) $(O)/$$name x 2>&1 | head -1); \
	  else got="link failed: $$(grep -m1 -i error $(O)/$$name.log)"; fi; \
	  case "$$name:$$got" in \
	    xfail-*:"$$want") echo "XPASS $$name";; \
	    xfail-*) echo "xfail $$name: $$got";; \
	    *:"$$want") echo "ok $$name";; \
	    *) echo "not ok $$name: $$got (want $$want)"; fail=$$((fail + 1));; \
	  esac; \
	done; exit $$fail

$(O)/%.o: $(srcdir)/%.c
	@mkdir -p $(O)
	$(CC) $(CFLAGS) -c $< -o $@

$(O)/lib%.a: $(O)/%.o
	rm -f $@
	$(AR) rc $@ $<

.PHONY: check

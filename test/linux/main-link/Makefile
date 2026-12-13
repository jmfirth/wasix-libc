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
#   thin-proto-caller, thin-addr-caller, thin-argv-caller
#                    as proto-caller, addr-caller and argv-caller-weak, every input ThinLTO (-flto on Linux)
#   r-char-weak      (wv.o cm.o, ld -r)         a weak main(void) and a strong `char main(void)` in one -r object
#   r-weak-char      (cm.o wv.o, ld -r)         as r-char-weak, in the other order
#   r-proto-caller   (wv.o pu.o, ld -r) usev.o  as proto-caller, with the two mains in one -r object
#   wrap-argv        wrapm.o pa.o, --wrap=main  crt1 calls __wrap_main, whose __real_main is main(argc, argv)
#   wrap-void        wrapm.o pv.o, --wrap=main  as wrap-argv, main(void)
#   wrap-char        wrapm.o cm.o, --wrap=main  as wrap-argv, `char main(void)`
#   wrap-foreign     wrapm.o fm.o, --wrap=main  as wrap-argv, a foreign main
#   data-main        dm.o pa.o                  the link fails: `int main = 3;` and main() are two mains
#   wrap-proto-argv  wrapm.o usev.o pa.o, --wrap=main  as wrap-argv, beside a reference through `int main(void)`:
#                                               __real_main still passes argc and argv
#   wrap-weak-argv   wrapm.o wv.o pa.o, --wrap=main  as wrap-argv, beside a weak main(void)
#   wrap-thin-void   wrapm.o pv.o, ThinLTO, --wrap=main  as wrap-void, every input ThinLTO (-flto on Linux)
#   wrap-noreal      wrapnr.o, --wrap=main      no main, and __wrap_main never calls __real_main: links and runs
#   r-alias-weak     (rl1.o rl2.o, ld -r)       a weak main(argc, argv) calling through a local alias and another
#                                               TU's strong `char main(void)` in one -r object: the strong one runs
#   r-weak-weak      (wa.o wv.o, ld -r)         two weak mains in one -r object: the first runs
#   r-weak-weak2     (wv.o wa.o, ld -r)         as r-weak-weak, in the other order
#   r-weak-weak-pv   (wa.o wv.o, ld -r) pv.o    as r-weak-weak, beside a strong main(void), which runs
#   wrap-envp        wrape.o pe.o, --wrap=main  a __wrap_main(argc, argv, envp) gets the environment, and passes it on
#   wrap-envp-argv   wrape.o pa.o, --wrap=main  as wrap-envp, to a main(argc, argv)
#   wrap-envp-thin   wrape.o pe.o, ThinLTO, --wrap=main  as wrap-envp, every input ThinLTO (-flto on Linux)
#   wrap-envp-bcprov wrape.o pa.o genv.thin.o, ThinLTO, --wrap=main  as wrap-envp-argv, beside the program's own
#                                               __wasilibc_get_environ in bitcode
#   wrap-envp-bcprov-ar  as wrap-envp-bcprov, that bitcode in an archive
#   wrap-foo-variant fdef.o fwrap.o fcv.o, --wrap=foo  a call to foo through another prototype reaches __wrap_foo
#   wrap-foo-addr    faddr.o fad2.o fwrap.o fdef.o, --wrap=foo  &foo is __wrap_foo's address in every TU
#   wrap-real-weak   wuw.o wfw.o wuw2.o, --wrap=foo  foo defined nowhere: weak __real_foo of two signatures
#                                               are each null
#   addr-call-first  am.o ac.o ap.o abar.o      &abar is abar's though a call through another prototype is
#                                               linked first; a call through its own type runs it
#   addr-def-first   am.o abar.o ap.o ac.o      as addr-call-first, the definition linked first
#   weak-variants    wkm.o wkv.o                weak references to wk of two signatures, wk defined nowhere:
#                                               each is null
#   weak-variants-wrap wkm.o wkv.o wkw.o, --wrap=wk  as weak-variants, both reach __wrap_wk
#   weak-argv-ref-ar wa.o usev.o libcm.a        a reference to main extracts no archive main beside a weak
#                                               main(argc, argv): the weak one runs
#   argv-ref-ar      pa.o usev.o libcm.a        as weak-argv-ref-ar, the main(argc, argv) strong
#   nogc-void       pv.o, --no-gc-sections     runs the program's main(void)
#   lc-ar-argv       t.o -lc libra.a            as ar-argv, with -lc ahead of the archive
#   lc-ar-void       t.o -lc librv.a            as ar-void, with -lc ahead of the archive
#   lc-own-nogc      -lc pa.o, --no-gc-sections runs the program's main(argc, argv)
#   nostart          -nostartfiles nostart.o    runs the program's own _start
#   shared-callmain  -shared callmain.pic.o     links a library that calls main(argc, argv)
#   shared-wrap      -shared sowrap.pic.o pv.pic.o, --wrap=main  links a library whose call to main(void) is wrapped
#   shared-wrap-argv -shared sowrap.pic.o pa.pic.o, --wrap=main  as shared-wrap, its main a main(argc, argv)
#   reactor (WASM=1) -nostartfiles --no-entry reactor.o   links (wasm only)
#   ov-<main>-<v>    <main>.<v>.o               the optimisation x visibility x LTO axis (#MFJ): each main
#                                               shape compiled at <v> runs as at -O0. <main> is ov0, ovt,
#                                               ovk, ov1 (mains with no effects, whose call the optimiser
#                                               may delete; a constructor prints their name), pv, pa, pe,
#                                               vm, wv; <v> is o2 (-O2), o2h o2p (-O2, hidden, protected),
#                                               o1h o3h osh ozh (hidden at -O1 -O3 -Os -Oz), o2l o2hl
#                                               o2pl (as o2 o2h o2p, -flto), o2ht (as o2h, ThinLTO)
#   ovw-<main>-<v>   wrapm.<v>.o <main>.<v>.o, --wrap=main  as wrap-void, on the same axis (<v>: o2h o2hl
#                                               o2ht; every <main> but pe): __real_main reaches main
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
#              RUN='timeout -s KILL 60 firebox run' \
#              LDR='<wasm-ld> -r -m wasm32'                 [LDFLAGS=-static]
#   shared-callmain, shared-wrap and shared-wrap-argv are skipped under -static.

srcdir := $(patsubst %/,%,$(dir $(lastword $(MAKEFILE_LIST))))
CC = cc
AR = ar
CFLAGS =
LDFLAGS =
RUN =
# The partial link (`ld -r`). The Firebox Linux clang driver cannot make one
# (it passes --shared-memory with -r, which wasm-ld refuses), so a Firebox
# run passes wasm-ld itself, as a build system calling `ld -r` would.
LDR = $(CC) $(CFLAGS) -r -nostdlib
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
# ThinLTO where the compiler has it; GCC's LTO on Linux.
THIN := $(if $(WASM),-flto=thin,-flto)
XF_NOSTART := $(if $(WASM),$(if $(STATIC),-,__wasm_call_dtors+must+be+a+function),-)
ROW_REACTOR = reactor@-nostartfiles+-Wl,--no-entry+-Wl,--export=libfn@reactor.o@LINKED@$(XF_NOSTART)
# The optimisation x visibility x LTO axis: compile flags per variant, the
# link's flags (LTO variants link with their LTO flag), and each shape's output.
OV_SHAPES = ov0 ovt ovk ov1 pv pa pe vm wv
OV_VARIANTS = o2 o2h o2p o1h o3h osh ozh o2l o2hl o2pl o2ht
OVF_o2 = -O2
OVF_o2h = -O2 -fvisibility=hidden
OVF_o2p = -O2 -fvisibility=protected
OVF_o1h = -O1 -fvisibility=hidden
OVF_o3h = -O3 -fvisibility=hidden
OVF_osh = -Os -fvisibility=hidden
OVF_ozh = -Oz -fvisibility=hidden
OVF_o2l = -O2 -flto
OVF_o2hl = -O2 -fvisibility=hidden -flto
OVF_o2pl = -O2 -fvisibility=protected -flto
OVF_o2ht = -O2 -fvisibility=hidden $(THIN)
OVL_o2l = -O2+-flto
OVL_o2hl = -O2+-flto
OVL_o2pl = -O2+-flto
OVL_o2ht = -O2+$(THIN)
OVW_ov0 = ov0
OVW_ovt = ?ovt
OVW_ovk = ovk
OVW_ov1 = ov1
OVW_pv = prog-main-void
OVW_pa = prog-main-argc=2,x
OVW_pe = prog-main-envp=2,set
OVW_vm = ?void-main
OVW_wv = weak-main-void
ROW_OV = $(foreach s,$(OV_SHAPES),$(foreach v,$(OV_VARIANTS),ov-$(s)-$(v)@$(or $(OVL_$(v)),-)@$(s).$(v).o@$(OVW_$(s))@-))
# And under --wrap=main, beside wrapm.c compiled alike: the constructors of the
# mains with no effects print before __wrap_main runs.
# (pe is left out: wrapm.c's __real_main passes no envp, which Linux would
# leave unset too.)
OVWRAP_SHAPES = ov0 ovt ovk ov1 pv pa vm wv
OVWRAP_VARIANTS = o2h o2hl o2ht
OVWW_ov0 = ov0/wrap-main
OVWW_ovt = ?ovt/wrap-main
OVWW_ovk = ovk/wrap-main
OVWW_ov1 = ov1/wrap-main
OVWW_pv = wrap-main/prog-main-void
OVWW_pa = wrap-main/prog-main-argc=2,x
OVWW_vm = ?wrap-main/void-main
OVWW_wv = wrap-main/weak-main-void
ROW_OVWRAP = $(foreach s,$(OVWRAP_SHAPES),$(foreach v,$(OVWRAP_VARIANTS),ovw-$(s)-$(v)@$(if $(OVL_$(v)),$(OVL_$(v))+)-Wl,--wrap=main@wrapm.$(v).o+$(s).$(v).o@$(OVWW_$(s))@-))
ROW_SHARED = shared-callmain@-shared@callmain.pic.o@LINKED@- \
	shared-wrap@-shared+-Wl,--wrap=main@sowrap.pic.o+pv.pic.o@LINKED@- \
	shared-wrap-argv@-shared+-Wl,--wrap=main@sowrap.pic.o+pa.pic.o@LINKED@-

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
	thin-proto-caller@$(THIN)@wv.thin.o+pu.thin.o+usev.thin.o@pu-main/pu-main@- \
	thin-addr-caller@$(THIN)@wvaddr.thin.o+pu.thin.o@pu-main/pu-main@- \
	thin-argv-caller@$(THIN)@wv.thin.o+pc.thin.o+callm.thin.o@argc=2/argc=7@- \
	r-char-weak@-@r-wv-cm.o@char-main@- \
	r-weak-char@-@r-cm-wv.o@char-main@- \
	r-proto-caller@-@r-wv-pu.o+usev.o@pu-main/pu-main@- \
	wrap-argv@-Wl,--wrap=main@wrapm.o+pa.o@wrap-main/prog-main-argc=2,x@- \
	wrap-void@-Wl,--wrap=main@wrapm.o+pv.o@wrap-main/prog-main-void@- \
	wrap-char@-Wl,--wrap=main@wrapm.o+cm.o@wrap-main/char-main@- \
	wrap-foreign@-Wl,--wrap=main@wrapm.o+fm.o@wrap-main/foreign-main=2@- \
	data-main@-@dm.o+pa.o@LINKFAIL@$(DUP_ERR) \
	wrap-proto-argv@-Wl,--wrap=main@wrapm.o+usev.o+pa.o@wrap-main/prog-main-argc=2,x@- \
	wrap-weak-argv@-Wl,--wrap=main@wrapm.o+wv.o+pa.o@wrap-main/prog-main-argc=2,x@- \
	wrap-thin-void@$(THIN)+-Wl,--wrap=main@wrapm.thin.o+pv.thin.o@wrap-main/prog-main-void@- \
	wrap-noreal@-Wl,--wrap=main@wrapnr.o@wrap-main-noreal@- \
	r-alias-weak@-@r-rl1-rl2.o@rl2-char-main/shared-fn@- \
	r-weak-weak@-@r-wa-wv.o@weak-main-argc=2@- \
	r-weak-weak2@-@r-wv-wa.o@weak-main-void@- \
	r-weak-weak-pv@-@r-wa-wv.o+pv.o@prog-main-void@- \
	wrap-envp@-Wl,--wrap=main@wrape.o+pe.o@wrap-envp=set/prog-main-envp=2,set@- \
	wrap-envp-argv@-Wl,--wrap=main@wrape.o+pa.o@wrap-envp=set/prog-main-argc=2,x@- \
	wrap-envp-thin@$(THIN)+-Wl,--wrap=main@wrape.thin.o+pe.thin.o@wrap-envp=set/prog-main-envp=2,set@- \
	wrap-envp-bcprov@$(THIN)+-Wl,--wrap=main@wrape.o+pa.o+genv.thin.o@wrap-envp=set/prog-main-argc=2,x@- \
	wrap-envp-bcprov-ar@$(THIN)+-Wl,--wrap=main@wrape.o+pa.o+libgenv.thin.a@wrap-envp=set/prog-main-argc=2,x@- \
	wrap-foo-variant@-Wl,--wrap=foo@fdef.o+fwrap.o+fcv.o@wrap-foo=3/foo=3/after@- \
	wrap-foo-addr@-Wl,--wrap=foo@faddr.o+fad2.o+fwrap.o+fdef.o@addr-a1-a2=1,a2-wrap=1@- \
	wrap-real-weak@-Wl,--wrap=foo@wuw.o+wfw.o+wuw2.o@ctor+real-void=null+foo=set/wrap-foo+real=null/ret=-1@- \
	addr-call-first@-@am.o+ac.o+ap.o+abar.o@addr=1,via=7@- \
	addr-def-first@-@am.o+abar.o+ap.o+ac.o@addr=1,via=7@- \
	weak-variants@-@wkm.o+wkv.o@wk=null,wkv=null,same=1,wkvcall=0@- \
	weak-variants-wrap@-Wl,--wrap=wk@wkm.o+wkv.o+wkw.o@wk=set,wkv=set,same=1,wk3=-1,wkvcall=1@- \
	weak-argv-ref-ar@-@wa.o+usev.o+libcm.a@weak-main-argc=2@- \
	argv-ref-ar@-@pa.o+usev.o+libcm.a@prog-main-argc=2,x@- \
	nogc-void@-Wl,--no-gc-sections@pv.o@prog-main-void@- \
	lc-ar-argv@-@t.o+-lc+libra.a@archive-main-argc=2@- \
	lc-ar-void@-@t.o+-lc+librv.a@archive-main-void,test@- \
	lc-own-nogc@-Wl,--no-gc-sections@-lc+pa.o@prog-main-argc=2,x@- \
	nostart@-nostartfiles@nostart.o@nostart@$(XF_NOSTART) \
	$(if $(STATIC),,$(ROW_SHARED)) \
	$(if $(WASM),$(ROW_REACTOR)) \
	$(ROW_OV) $(ROW_OVWRAP)

INPUTS = $(addprefix $(O)/,pv.o pa.o pe.o t.o m1.o vm.o wv.o fm.o cm.o m1c.o callm.o nostart.o callmain.pic.o \
	pu.o usev.o wvaddr.o pc.o va2.o librv.a librw.a libra.a librx.a libcm.a libpa.a \
	wv.thin.o pu.thin.o usev.thin.o wvaddr.thin.o pc.thin.o callm.thin.o r-wv-cm.o r-cm-wv.o r-wv-pu.o \
	wrapm.o dm.o wrapm.thin.o pv.thin.o wrapnr.o r-rl1-rl2.o r-wa-wv.o r-wv-wa.o wrape.o wrape.thin.o \
	pe.thin.o sowrap.pic.o pv.pic.o pa.pic.o genv.thin.o libgenv.thin.a fdef.o fwrap.o fcv.o faddr.o fad2.o \
	wa.o wuw.o wfw.o wuw2.o am.o ac.o ap.o abar.o wkm.o wkv.o wkw.o) $(if $(WASM),$(O)/reactor.o) \
	$(foreach s,$(OV_SHAPES) wrapm,$(foreach v,$(OV_VARIANTS),$(O)/$(s).$(v).o))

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

$(O)/%.thin.o: $(srcdir)/%.c
	@mkdir -p $(O)
	$(CC) $(CFLAGS) $(THIN) -c $< -o $@

define OV_RULE
$$(O)/%.$(1).o: $$(srcdir)/%.c
	@mkdir -p $$(O)
	$$(CC) $$(CFLAGS) $$(OVF_$(1)) -c $$< -o $$@
endef
$(foreach v,$(OV_VARIANTS),$(eval $(call OV_RULE,$(v))))

# Partial links (ld -r): one object holding two TUs' mains.
$(O)/r-wv-cm.o: $(O)/wv.o $(O)/cm.o
	$(LDR) $^ -o $@
$(O)/r-cm-wv.o: $(O)/cm.o $(O)/wv.o
	$(LDR) $^ -o $@
$(O)/r-wv-pu.o: $(O)/wv.o $(O)/pu.o
	$(LDR) $^ -o $@
$(O)/r-rl1-rl2.o: $(O)/rl1.o $(O)/rl2.o
	$(LDR) $^ -o $@
$(O)/r-wa-wv.o: $(O)/wa.o $(O)/wv.o
	$(LDR) $^ -o $@
$(O)/r-wv-wa.o: $(O)/wv.o $(O)/wa.o
	$(LDR) $^ -o $@

$(O)/%.pic.o: $(srcdir)/%.c
	@mkdir -p $(O)
	$(CC) $(CFLAGS) -fPIC -c $< -o $@

$(O)/lib%.a: $(O)/%.o
	rm -f $@
	$(AR) rc $@ $<

.PHONY: check

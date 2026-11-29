/* firebox#B16 L10: the start file of a linux-family `-static` main, which the
 * driver takes from `lib/<multiarch>/static/` ahead of the dynamic crt1.o.
 *
 * It is the command start file every linux main uses, plus the identity mark
 * of a static main. A static main has no NEEDED to say which family it is,
 * so the host reads its family from this export, for identity only
 * (PLAN-r5 N2; the loader never classifies a static main for dlopen, because
 * linux static dlopen fails inside libc as musl's does). The mark is DEFINED
 * here and exported with `.export_name`, the way sigaction.c exports
 * `__fbx_handler_set`: wasm-ld exports it with no command-line flag, so a raw
 * wasm-ld link that uses this start file carries it too, and `--export` of an
 * undefined symbol (which would fail the link) is never needed
 * (PLAN-FINAL-AMENDMENTS 1). Its value is never read; its presence is the mark.
 * The host's name for it is `LINUX_STATIC_EXPORT` (wasmer module_family.rs). */
#include "crt1-command.c"

const int __fbx_linux_static = 1;
__asm__(".export_name __fbx_linux_static, __fbx_linux_static");

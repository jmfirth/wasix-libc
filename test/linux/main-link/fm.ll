; The foreign-main row on wasm: `main` as rustc emits it for Rust's
; #![no_main] with #[no_mangle] pub extern "C" fn main(argc, argv) -> c_int,
; LLVM IR that no clang C front end saw, so no __main_argc_argv thunk
; (#XF5). fm.c is the same program for the Linux oracle, which has no clang.
@.fmt = private unnamed_addr constant [17 x i8] c"foreign-main=%d\0A\00"

declare i32 @printf(ptr, ...)

define i32 @main(i32 %argc, ptr %argv) {
  %r = call i32 (ptr, ...) @printf(ptr @.fmt, i32 %argc)
  ret i32 0
}

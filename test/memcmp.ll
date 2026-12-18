; memcmp is word-at-a-time with a byte tail; the result only has to agree on
; sign and zero, and the first differing byte decides it.
;
; RUN: llvm-csx %s -o %t.csx
; RUN: csx-harness run %t.csx --entry main | FileCheck --check-prefix=OUT %s

target datalayout = "e-m:e-p:32:32-i64:64-i128:128-f32:32-f64:64-n32:64-S128"

@a = internal global [16 x i8] c"abcdefghijklmnop", align 1
@b = internal global [16 x i8] c"abcdefghijklmnop", align 1
@c = internal global [16 x i8] c"abcXefghijklmnop", align 1
@d = internal global [16 x i8] c"abcdefghiXklmnop", align 1
@e = internal global [16 x i8] c"abcdefghijXlmnop", align 1

declare i32 @memcmp(ptr, ptr, i32)

define i32 @main() {
entry:
  %eq = call i32 @memcmp(ptr @a, ptr @b, i32 16)
  %lt = call i32 @memcmp(ptr @c, ptr @a, i32 16)
  %gt = call i32 @memcmp(ptr @a, ptr @c, i32 16)
  %w = call i32 @memcmp(ptr @d, ptr @a, i32 16)
  %tail = call i32 @memcmp(ptr @a, ptr @b, i32 3)
  %t2 = call i32 @memcmp(ptr @e, ptr @a, i32 12)

  %eqz = icmp eq i32 %eq, 0
  %ltn = icmp slt i32 %lt, 0
  %gtp = icmp sgt i32 %gt, 0
  %wn = icmp slt i32 %w, 0
  %tz = icmp eq i32 %tail, 0
  %t2n = icmp slt i32 %t2, 0

  %r0 = zext i1 %eqz to i32
  %r1 = zext i1 %ltn to i32
  %r2 = zext i1 %gtp to i32
  %r3 = zext i1 %wn to i32
  %r4 = zext i1 %tz to i32
  %r5 = zext i1 %t2n to i32

  %s1 = shl i32 %r1, 1
  %s2 = shl i32 %r2, 2
  %s3 = shl i32 %r3, 3
  %s4 = shl i32 %r4, 4
  %s5 = shl i32 %r5, 5

  %t0 = add i32 %r0, %s1
  %t1 = add i32 %t0, %s2
  %t3 = add i32 %t1, %s3
  %t4 = add i32 %t3, %s4
  %t5 = add i32 %t4, %s5
  ret i32 %t5
}

; OUT: ret main = 63

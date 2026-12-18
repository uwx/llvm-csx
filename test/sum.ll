; Rust wasm32 no_std module from test/sum.rs, pinned as generated IR.
; The local rustc emits a `target_mem` memory attribute this LLVM parser
; does not know, so the attribute was stripped.
;
; RUN: llvm-csx %s -o %t.csx
; RUN: csx-harness run %t.csx --entry udon_event_start | FileCheck %s

; ModuleID = 'sum.92965febdec23551-cgu.0'
source_filename = "sum.92965febdec23551-cgu.0"
target datalayout = "e-m:e-p:32:32-p10:8:8-p20:8:8-i64:64-i128:128-n32:64-S128-ni:1:10:20"
target triple = "wasm32-unknown-unknown"

@DATA = dso_local local_unnamed_addr constant [16 x i8] c"\03\00\00\00\01\00\00\00\04\00\00\00\01\00\00\00", align 4, !guid !0
@LEN = dso_local local_unnamed_addr global [4 x i8] c"\04\00\00\00", align 4, !guid !1

; __rustc::rust_begin_unwind
; Function Attrs: nofree norecurse noreturn nosync nounwind memory(none)
define hidden void @_RNvCs5fGHjzWXRav_7___rustc17rust_begin_unwind(ptr noalias nofree noundef readonly align 4 captures(none) dereferenceable(12) %_1) unnamed_addr #0 !guid !3 {
start:
  br label %bb1

bb1:                                              ; preds = %bb1, %start
  br label %bb1
}

; Function Attrs: nofree norecurse nosync nounwind memory(read, argmem: none, inaccessiblemem: none)
define dso_local noundef i32 @udon_event_start() unnamed_addr #1 !guid !4 {
start:
  %_2 = load i32, ptr @LEN, align 4, !noundef !5
  %_84.not = icmp eq i32 %_2, 0
  br i1 %_84.not, label %bb3, label %bb2.preheader

bb2.preheader:                                    ; preds = %start
  %xtraiter = and i32 %_2, 3
  %0 = icmp ult i32 %_2, 4
  br i1 %0, label %bb2.epil.preheader, label %bb2.preheader.new

bb2.preheader.new:                                ; preds = %bb2.preheader
  %unroll_iter = and i32 %_2, -4
  br label %bb2

bb3.loopexit.unr-lcssa:                           ; preds = %bb2
  %lcmp.mod.not = icmp eq i32 %xtraiter, 0
  br i1 %lcmp.mod.not, label %bb3, label %bb2.epil.preheader

bb2.epil.preheader:                               ; preds = %bb3.loopexit.unr-lcssa, %bb2.preheader
  %sum.sroa.0.06.epil.init = phi i32 [ 0, %bb2.preheader ], [ %_10.3, %bb3.loopexit.unr-lcssa ]
  %i.sroa.0.05.epil.init = phi i32 [ 0, %bb2.preheader ], [ %5, %bb3.loopexit.unr-lcssa ]
  %lcmp.mod8 = icmp ne i32 %xtraiter, 0
  tail call void @llvm.assume(i1 %lcmp.mod8)
  br label %bb2.epil

bb2.epil:                                         ; preds = %bb2.epil, %bb2.epil.preheader
  %sum.sroa.0.06.epil = phi i32 [ %_10.epil, %bb2.epil ], [ %sum.sroa.0.06.epil.init, %bb2.epil.preheader ]
  %i.sroa.0.05.epil = phi i32 [ %1, %bb2.epil ], [ %i.sroa.0.05.epil.init, %bb2.epil.preheader ]
  %epil.iter = phi i32 [ %epil.iter.next, %bb2.epil ], [ 0, %bb2.epil.preheader ]
  %_12.epil = getelementptr inbounds nuw [4 x i8], ptr @DATA, i32 %i.sroa.0.05.epil
  %_11.epil = load i32, ptr %_12.epil, align 4, !noundef !5
  %_10.epil = add i32 %_11.epil, %sum.sroa.0.06.epil
  %1 = add nuw i32 %i.sroa.0.05.epil, 1
  %epil.iter.next = add i32 %epil.iter, 1
  %epil.iter.cmp.not = icmp eq i32 %epil.iter.next, %xtraiter
  br i1 %epil.iter.cmp.not, label %bb3, label %bb2.epil, !llvm.loop !6

bb3:                                              ; preds = %bb3.loopexit.unr-lcssa, %bb2.epil, %start
  %sum.sroa.0.0.lcssa = phi i32 [ 0, %start ], [ %_10.3, %bb3.loopexit.unr-lcssa ], [ %_10.epil, %bb2.epil ]
  ret i32 %sum.sroa.0.0.lcssa

bb2:                                              ; preds = %bb2, %bb2.preheader.new
  %sum.sroa.0.06 = phi i32 [ 0, %bb2.preheader.new ], [ %_10.3, %bb2 ]
  %i.sroa.0.05 = phi i32 [ 0, %bb2.preheader.new ], [ %5, %bb2 ]
  %niter = phi i32 [ 0, %bb2.preheader.new ], [ %niter.next.3, %bb2 ]
  %_12 = getelementptr inbounds nuw [4 x i8], ptr @DATA, i32 %i.sroa.0.05
  %_11 = load i32, ptr %_12, align 4, !noundef !5
  %_10 = add i32 %_11, %sum.sroa.0.06
  %2 = getelementptr inbounds nuw [4 x i8], ptr @DATA, i32 %i.sroa.0.05
  %_12.1 = getelementptr inbounds nuw i8, ptr %2, i32 4
  %_11.1 = load i32, ptr %_12.1, align 4, !noundef !5
  %_10.1 = add i32 %_11.1, %_10
  %3 = getelementptr inbounds nuw [4 x i8], ptr @DATA, i32 %i.sroa.0.05
  %_12.2 = getelementptr inbounds nuw i8, ptr %3, i32 8
  %_11.2 = load i32, ptr %_12.2, align 4, !noundef !5
  %_10.2 = add i32 %_11.2, %_10.1
  %4 = getelementptr inbounds nuw [4 x i8], ptr @DATA, i32 %i.sroa.0.05
  %_12.3 = getelementptr inbounds nuw i8, ptr %4, i32 12
  %_11.3 = load i32, ptr %_12.3, align 4, !noundef !5
  %_10.3 = add i32 %_11.3, %_10.2
  %5 = add nuw i32 %i.sroa.0.05, 4
  %niter.next.3 = add i32 %niter, 4
  %niter.ncmp.3 = icmp eq i32 %niter.next.3, %unroll_iter
  br i1 %niter.ncmp.3, label %bb3.loopexit.unr-lcssa, label %bb2
}

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(inaccessiblemem: write)
declare void @llvm.assume(i1 noundef) #2

attributes #0 = { nofree norecurse noreturn nosync nounwind memory(none) "target-cpu"="generic" }
attributes #1 = { nofree norecurse nosync nounwind memory(read, argmem: none, inaccessiblemem: none) "target-cpu"="generic" }
attributes #2 = { nocallback nofree nosync nounwind willreturn memory(inaccessiblemem: write) }

!llvm.ident = !{!2}

!0 = !{i64 2867457666775404516}
!1 = !{i64 -2668193884470259091}
!2 = !{!"rustc version 1.99.1 (58cf8f9c3 2026-10-13)"}
!3 = !{i64 -7358907773939236691}
!4 = !{i64 -702613403497359843}
!5 = !{}
!6 = distinct !{!6, !7}
!7 = !{!"llvm.loop.unroll.disable"}

; CHECK: ret udon_event_start = 9

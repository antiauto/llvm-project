; RUN: opt -passes=bcf -S < %s | FileCheck %s

; Check that opaque global variable was created at module level
; CHECK: @__obf_opaque_var = internal global i32 0

; CHECK-LABEL: define i32 @test_bcf
; Check that opaque predicate loads the global and computes condition
; CHECK: load i32, i32* @__obf_opaque_var
; CHECK: icmp eq
; Check that a bogus block was created
; CHECK: bogus:
; CHECK: br label
define i32 @test_bcf(i32 %a, i32 %b) {
entry:
  %sum = add i32 %a, %b
  %prod = mul i32 %sum, %a
  %result = sub i32 %prod, %b
  ret i32 %result
}

; CHECK-LABEL: define i32 @test_bcf_multi
; Multiple blocks should each get bogus control flow
; CHECK: opaque.cond
; CHECK: bogus
define i32 @test_bcf_multi(i32 %a, i32 %b) {
entry:
  %cmp = icmp sgt i32 %a, %b
  br i1 %cmp, label %if.then, label %if.else

if.then:
  %sum = add i32 %a, %b
  %prod = mul i32 %sum, 3
  br label %if.end

if.else:
  %diff = sub i32 %b, %a
  %shifted = shl i32 %diff, 1
  br label %if.end

if.end:
  %result = phi i32 [ %prod, %if.then ], [ %shifted, %if.else ]
  ret i32 %result
}

; RUN: opt -passes=instsub -S < %s | FileCheck %s

; CHECK-LABEL: define i32 @test_add
; The original add should be replaced with xor+and+shl or sub+neg or or+and
; CHECK-NOT: %sum = add i32 %a, %b
; CHECK: ret i32
define i32 @test_add(i32 %a, i32 %b) {
entry:
  %sum = add i32 %a, %b
  ret i32 %sum
}

; CHECK-LABEL: define i32 @test_sub
; CHECK-NOT: %diff = sub i32 %a, %b
; CHECK: ret i32
define i32 @test_sub(i32 %a, i32 %b) {
entry:
  %diff = sub i32 %a, %b
  ret i32 %diff
}

; CHECK-LABEL: define i32 @test_and
; The original and should be replaced
; CHECK-NOT: %result = and i32 %a, %b
; CHECK: ret i32
define i32 @test_and(i32 %a, i32 %b) {
entry:
  %result = and i32 %a, %b
  ret i32 %result
}

; CHECK-LABEL: define i32 @test_or
; CHECK-NOT: %result = or i32 %a, %b
; CHECK: ret i32
define i32 @test_or(i32 %a, i32 %b) {
entry:
  %result = or i32 %a, %b
  ret i32 %result
}

; CHECK-LABEL: define i32 @test_xor
; CHECK-NOT: %result = xor i32 %a, %b
; CHECK: ret i32
define i32 @test_xor(i32 %a, i32 %b) {
entry:
  %result = xor i32 %a, %b
  ret i32 %result
}

; CHECK-LABEL: define i32 @test_mul_unchanged
; Mul should NOT be substituted (we only handle add/sub/and/or/xor)
; CHECK: mul i32 %a, %b
; CHECK: ret i32
define i32 @test_mul_unchanged(i32 %a, i32 %b) {
entry:
  %result = mul i32 %a, %b
  ret i32 %result
}

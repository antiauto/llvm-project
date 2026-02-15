//===- InstructionSubstitution.cpp - Instruction Substitution Obfuscation -===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This pass replaces simple arithmetic and logic operations with equivalent
// but more complex expressions to obfuscate the code.
//
//===----------------------------------------------------------------------===//

#include "llvm/Transforms/Obfuscation/InstructionSubstitution.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Instructions.h"
#include "llvm/Support/CommandLine.h"
#include <functional>
#include <random>

using namespace llvm;

#define DEBUG_TYPE "instsub"

STATISTIC(NumSubstituted, "Number of instructions substituted");

// a + b  =>  a - (-b)
static Value *substituteAddV1(BinaryOperator *BO, IRBuilder<> &B) {
  Value *A = BO->getOperand(0);
  Value *NegB = B.CreateNeg(BO->getOperand(1));
  return B.CreateSub(A, NegB);
}

// a + b  =>  (a ^ b) + 2*(a & b)
static Value *substituteAddV2(BinaryOperator *BO, IRBuilder<> &B) {
  Value *A = BO->getOperand(0);
  Value *Bv = BO->getOperand(1);
  Value *XorAB = B.CreateXor(A, Bv);
  Value *AndAB = B.CreateAnd(A, Bv);
  Value *Shl = B.CreateShl(AndAB, ConstantInt::get(BO->getType(), 1));
  return B.CreateAdd(XorAB, Shl);
}

// a + b  =>  (a | b) + (a & b)
static Value *substituteAddV3(BinaryOperator *BO, IRBuilder<> &B) {
  Value *A = BO->getOperand(0);
  Value *Bv = BO->getOperand(1);
  Value *OrAB = B.CreateOr(A, Bv);
  Value *AndAB = B.CreateAnd(A, Bv);
  return B.CreateAdd(OrAB, AndAB);
}

// a - b  =>  a + (-b)
static Value *substituteSubV1(BinaryOperator *BO, IRBuilder<> &B) {
  Value *A = BO->getOperand(0);
  Value *NegB = B.CreateNeg(BO->getOperand(1));
  return B.CreateAdd(A, NegB);
}

// a - b  =>  (a ^ b) - 2*(~a & b)
static Value *substituteSubV2(BinaryOperator *BO, IRBuilder<> &B) {
  Value *A = BO->getOperand(0);
  Value *Bv = BO->getOperand(1);
  Value *XorAB = B.CreateXor(A, Bv);
  Value *NotA = B.CreateNot(A);
  Value *AndNotAB = B.CreateAnd(NotA, Bv);
  Value *Shl = B.CreateShl(AndNotAB, ConstantInt::get(BO->getType(), 1));
  return B.CreateSub(XorAB, Shl);
}

// a - b  =>  a + ~b + 1
static Value *substituteSubV3(BinaryOperator *BO, IRBuilder<> &B) {
  Value *A = BO->getOperand(0);
  Value *NotB = B.CreateNot(BO->getOperand(1));
  Value *AddANotB = B.CreateAdd(A, NotB);
  return B.CreateAdd(AddANotB, ConstantInt::get(BO->getType(), 1));
}

// a & b  =>  (a ^ ~b) & a
static Value *substituteAndV1(BinaryOperator *BO, IRBuilder<> &B) {
  Value *A = BO->getOperand(0);
  Value *Bv = BO->getOperand(1);
  Value *NotB = B.CreateNot(Bv);
  Value *XorANotB = B.CreateXor(A, NotB);
  return B.CreateAnd(XorANotB, A);
}

// a & b  =>  ~(~a | ~b)
static Value *substituteAndV2(BinaryOperator *BO, IRBuilder<> &B) {
  Value *A = BO->getOperand(0);
  Value *Bv = BO->getOperand(1);
  Value *NotA = B.CreateNot(A);
  Value *NotB = B.CreateNot(Bv);
  Value *OrNotANotB = B.CreateOr(NotA, NotB);
  return B.CreateNot(OrNotANotB);
}

// a | b  =>  (a & b) | (a ^ b)
static Value *substituteOrV1(BinaryOperator *BO, IRBuilder<> &B) {
  Value *A = BO->getOperand(0);
  Value *Bv = BO->getOperand(1);
  Value *AndAB = B.CreateAnd(A, Bv);
  Value *XorAB = B.CreateXor(A, Bv);
  return B.CreateOr(AndAB, XorAB);
}

// a | b  =>  ~(~a & ~b)
static Value *substituteOrV2(BinaryOperator *BO, IRBuilder<> &B) {
  Value *A = BO->getOperand(0);
  Value *Bv = BO->getOperand(1);
  Value *NotA = B.CreateNot(A);
  Value *NotB = B.CreateNot(Bv);
  Value *AndNotANotB = B.CreateAnd(NotA, NotB);
  return B.CreateNot(AndNotANotB);
}

// a ^ b  =>  (~a & b) | (a & ~b)
static Value *substituteXorV1(BinaryOperator *BO, IRBuilder<> &B) {
  Value *A = BO->getOperand(0);
  Value *Bv = BO->getOperand(1);
  Value *NotA = B.CreateNot(A);
  Value *NotB = B.CreateNot(Bv);
  Value *AndNotAB = B.CreateAnd(NotA, Bv);
  Value *AndANotB = B.CreateAnd(A, NotB);
  return B.CreateOr(AndNotAB, AndANotB);
}

// a ^ b  =>  (a | b) & ~(a & b)
static Value *substituteXorV2(BinaryOperator *BO, IRBuilder<> &B) {
  Value *A = BO->getOperand(0);
  Value *Bv = BO->getOperand(1);
  Value *OrAB = B.CreateOr(A, Bv);
  Value *AndAB = B.CreateAnd(A, Bv);
  Value *NotAndAB = B.CreateNot(AndAB);
  return B.CreateAnd(OrAB, NotAndAB);
}

using SubstFunc = Value *(*)(BinaryOperator *, IRBuilder<> &);

static Value *substituteInstruction(BinaryOperator *BO, IRBuilder<> &B,
                                    std::mt19937 &RNG) {
  static const SubstFunc AddSubs[] = {substituteAddV1, substituteAddV2,
                                      substituteAddV3};
  static const SubstFunc SubSubs[] = {substituteSubV1, substituteSubV2,
                                      substituteSubV3};
  static const SubstFunc AndSubs[] = {substituteAndV1, substituteAndV2};
  static const SubstFunc OrSubs[] = {substituteOrV1, substituteOrV2};
  static const SubstFunc XorSubs[] = {substituteXorV1, substituteXorV2};

  switch (BO->getOpcode()) {
  case Instruction::Add: {
    auto Idx = RNG() % 3;
    return AddSubs[Idx](BO, B);
  }
  case Instruction::Sub: {
    auto Idx = RNG() % 3;
    return SubSubs[Idx](BO, B);
  }
  case Instruction::And: {
    auto Idx = RNG() % 2;
    return AndSubs[Idx](BO, B);
  }
  case Instruction::Or: {
    auto Idx = RNG() % 2;
    return OrSubs[Idx](BO, B);
  }
  case Instruction::Xor: {
    auto Idx = RNG() % 2;
    return XorSubs[Idx](BO, B);
  }
  default:
    return nullptr;
  }
}

PreservedAnalyses
InstructionSubstitutionPass::run(Function &F, FunctionAnalysisManager &AM) {
  // Deterministic RNG seeded from function name
  std::mt19937 RNG(std::hash<std::string>{}(F.getName().str()));

  // Collect target instructions first to avoid iterator invalidation
  SmallVector<BinaryOperator *, 32> Targets;
  for (auto &BB : F) {
    for (auto &I : BB) {
      if (auto *BO = dyn_cast<BinaryOperator>(&I)) {
        // Only substitute integer operations
        if (!BO->getType()->isIntegerTy())
          continue;
        switch (BO->getOpcode()) {
        case Instruction::Add:
        case Instruction::Sub:
        case Instruction::And:
        case Instruction::Or:
        case Instruction::Xor:
          Targets.push_back(BO);
          break;
        default:
          break;
        }
      }
    }
  }

  if (Targets.empty())
    return PreservedAnalyses::all();

  for (auto *BO : Targets) {
    IRBuilder<> Builder(BO);
    Value *Replacement = substituteInstruction(BO, Builder, RNG);
    if (Replacement) {
      BO->replaceAllUsesWith(Replacement);
      BO->eraseFromParent();
      ++NumSubstituted;
    }
  }

  PreservedAnalyses PA;
  PA.preserveSet<CFGAnalyses>();
  return PA;
}

//===- BogusControlFlow.cpp - Bogus Control Flow Obfuscation -------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This pass inserts opaque predicates and bogus basic blocks to obfuscate
// the control flow graph of functions.
//
//===----------------------------------------------------------------------===//

#include "llvm/Transforms/Obfuscation/BogusControlFlow.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/GlobalVariable.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Module.h"
#include "llvm/Transforms/Utils/BasicBlockUtils.h"
#include <random>

using namespace llvm;

#define DEBUG_TYPE "bcf"

STATISTIC(NumBogusBlocks, "Number of bogus blocks inserted");

/// Get or create the global variable used for opaque predicates.
static GlobalVariable *getOrCreateOpaqueGlobal(Module &M) {
  GlobalVariable *GV = M.getGlobalVariable("__obf_opaque_var", true);
  if (GV)
    return GV;
  Type *I32Ty = Type::getInt32Ty(M.getContext());
  GV = new GlobalVariable(M, I32Ty, false, GlobalValue::InternalLinkage,
                          ConstantInt::get(I32Ty, 0), "__obf_opaque_var");
  return GV;
}

/// Create a bogus basic block with junk instructions that branches to SuccBB.
static BasicBlock *createBogusBlock(Function &F, BasicBlock *SuccBB,
                                    std::mt19937 &RNG) {
  LLVMContext &Ctx = F.getContext();
  BasicBlock *Bogus = BasicBlock::Create(Ctx, "bogus", &F);
  IRBuilder<> B(Bogus);

  // Generate some meaningless arithmetic on dummy values
  Type *I32Ty = Type::getInt32Ty(Ctx);
  Value *V1 = ConstantInt::get(I32Ty, RNG() % 1024);
  Value *V2 = ConstantInt::get(I32Ty, RNG() % 1024 + 1);
  Value *Tmp = B.CreateAdd(V1, V2, "bogus.add");
  Tmp = B.CreateMul(Tmp, V2, "bogus.mul");
  Tmp = B.CreateXor(Tmp, V1, "bogus.xor");
  (void)Tmp;

  // Branch to the real successor
  B.CreateBr(SuccBB);
  return Bogus;
}

/// Create an opaque predicate that always evaluates to true:
///   x * (x + 1) % 2 == 0  (product of consecutive integers is always even)
static Value *createOpaquePredicate(IRBuilder<> &B, GlobalVariable *OpaqueGV) {
  Type *I32Ty = OpaqueGV->getValueType();
  Value *X = B.CreateLoad(I32Ty, OpaqueGV, "opaque.x");
  Value *XPlus1 = B.CreateAdd(X, ConstantInt::get(I32Ty, 1), "opaque.xp1");
  Value *Mul = B.CreateMul(X, XPlus1, "opaque.mul");
  Value *Rem = B.CreateSRem(Mul, ConstantInt::get(I32Ty, 2), "opaque.rem");
  return B.CreateICmpEQ(Rem, ConstantInt::get(I32Ty, 0), "opaque.cond");
}

/// Obfuscate a single basic block by adding a bogus conditional branch.
static void obfuscateBlock(BasicBlock *BB, Function &F,
                           GlobalVariable *OpaqueGV, std::mt19937 &RNG) {
  // Find a split point (skip PHI nodes and landing pads)
  Instruction *SplitPt = BB->getFirstNonPHIOrDbgOrLifetime();
  if (!SplitPt || SplitPt->isTerminator())
    return;

  // Move past the first instruction so both halves have content
  BasicBlock::iterator It(SplitPt);
  ++It;
  // Find a reasonable split point that's not the terminator
  while (It != BB->end() && It->isTerminator())
    ++It;
  if (It == BB->end())
    return;

  // Split the block
  BasicBlock *TailBB = BB->splitBasicBlock(&*It, BB->getName() + ".split");

  // Remove the unconditional branch that splitBasicBlock created
  BB->getTerminator()->eraseFromParent();

  // Create the opaque predicate at the end of BB
  IRBuilder<> Builder(BB);
  Value *Cond = createOpaquePredicate(Builder, OpaqueGV);

  // Create a bogus block
  BasicBlock *BogusBB = createBogusBlock(F, TailBB, RNG);

  // Branch: if (opaque_predicate) goto TailBB else goto BogusBB
  Builder.CreateCondBr(Cond, TailBB, BogusBB);

  ++NumBogusBlocks;
}

PreservedAnalyses BogusControlFlowPass::run(Function &F,
                                            FunctionAnalysisManager &AM) {
  // Deterministic RNG seeded from function name
  std::mt19937 RNG(std::hash<std::string>{}(F.getName().str()));

  GlobalVariable *OpaqueGV = getOrCreateOpaqueGlobal(*F.getParent());

  // Collect blocks first to avoid iterator invalidation
  SmallVector<BasicBlock *, 16> OrigBlocks;
  for (auto &BB : F)
    OrigBlocks.push_back(&BB);

  bool Changed = false;
  for (auto *BB : OrigBlocks) {
    // Skip blocks with too few instructions
    if (BB->size() <= 2)
      continue;
    // Skip landing pads and exception handling blocks
    if (BB->isLandingPad())
      continue;
    // Skip blocks ending with invoke (exception handling)
    if (isa<InvokeInst>(BB->getTerminator()))
      continue;

    obfuscateBlock(BB, F, OpaqueGV, RNG);
    Changed = true;
  }

  if (!Changed)
    return PreservedAnalyses::all();

  return PreservedAnalyses::none();
}

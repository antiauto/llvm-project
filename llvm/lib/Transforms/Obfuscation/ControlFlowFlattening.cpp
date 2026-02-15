//===- ControlFlowFlattening.cpp - Control Flow Flattening Obfuscation ---===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This pass replaces structured control flow with a switch-based dispatcher
// to flatten the control flow graph.
//
//===----------------------------------------------------------------------===//

#include "llvm/Transforms/Obfuscation/ControlFlowFlattening.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Instructions.h"
#include "llvm/Transforms/Utils/BasicBlockUtils.h"
#include "llvm/Transforms/Utils/Local.h"
#include <random>

using namespace llvm;

#define DEBUG_TYPE "fla"

STATISTIC(NumFlattened, "Number of functions flattened");

/// Demote all PHI nodes and cross-block SSA values to stack allocas.
/// This is essential before flattening because the new CFG structure
/// will break SSA dominance properties.
static void demoteRegisters(Function &F) {
  // First pass: demote PHI nodes
  SmallVector<PHINode *, 16> Phis;
  for (auto &BB : F)
    for (auto &I : BB)
      if (auto *PN = dyn_cast<PHINode>(&I))
        Phis.push_back(PN);

  for (auto *PN : Phis)
    DemotePHIToStack(PN);

  // Second pass: demote values used in different blocks
  SmallVector<Instruction *, 32> CrossBlockValues;
  for (auto &BB : F) {
    for (auto &I : BB) {
      if (I.isTerminator())
        continue;
      if (isa<AllocaInst>(&I))
        continue;
      for (auto *U : I.users()) {
        if (auto *UI = dyn_cast<Instruction>(U)) {
          if (UI->getParent() != &BB) {
            CrossBlockValues.push_back(&I);
            break;
          }
        }
      }
    }
  }

  for (auto *I : CrossBlockValues)
    DemoteRegToStack(*I);
}

/// Check if a function contains any invoke or exception-handling instructions
/// that would make flattening unsafe.
static bool hasExceptionHandling(Function &F) {
  for (auto &BB : F) {
    if (BB.isLandingPad())
      return true;
    if (isa<InvokeInst>(BB.getTerminator()))
      return true;
  }
  return false;
}

PreservedAnalyses
ControlFlowFlatteningPass::run(Function &F, FunctionAnalysisManager &AM) {
  // Skip trivial functions
  if (F.size() <= 1)
    return PreservedAnalyses::all();

  // Skip functions with exception handling (invoke/landingpad)
  if (hasExceptionHandling(F))
    return PreservedAnalyses::all();

  // Deterministic RNG seeded from function name
  std::mt19937 RNG(std::hash<std::string>{}(F.getName().str()));

  LLVMContext &Ctx = F.getContext();
  Type *I32Ty = Type::getInt32Ty(Ctx);

  // Step 1: Demote all PHI nodes and cross-block values to stack
  demoteRegisters(F);

  // Step 2: Split the entry block - keep allocas in entry, rest becomes a case
  BasicBlock *EntryBB = &F.getEntryBlock();

  // Find the first non-alloca, non-PHI instruction in the entry block
  BasicBlock::iterator SplitIt = EntryBB->begin();
  while (SplitIt != EntryBB->end() &&
         (isa<AllocaInst>(&*SplitIt) || isa<PHINode>(&*SplitIt)))
    ++SplitIt;

  // If entry only has allocas + terminator, no need to split
  BasicBlock *FirstBB = nullptr;
  if (SplitIt != EntryBB->end() && !SplitIt->isTerminator()) {
    FirstBB = EntryBB->splitBasicBlock(&*SplitIt, "entry.split");
  } else if (SplitIt != EntryBB->end() && SplitIt->isTerminator()) {
    // Entry block only has allocas and a terminator (e.g., a branch)
    // The terminator's successor becomes the first block
    if (auto *BI = dyn_cast<BranchInst>(EntryBB->getTerminator())) {
      if (BI->isUnconditional()) {
        FirstBB = BI->getSuccessor(0);
      } else {
        // Split right before the terminator
        FirstBB = EntryBB->splitBasicBlock(&*SplitIt, "entry.split");
      }
    } else {
      FirstBB = EntryBB->splitBasicBlock(&*SplitIt, "entry.split");
    }
  } else {
    return PreservedAnalyses::all();
  }

  // Step 3: Collect all basic blocks except the entry block
  SmallVector<BasicBlock *, 16> OrigBlocks;
  for (auto &BB : F)
    if (&BB != EntryBB)
      OrigBlocks.push_back(&BB);

  if (OrigBlocks.empty())
    return PreservedAnalyses::all();

  // Step 4: Assign each block a unique random ID
  DenseMap<BasicBlock *, uint32_t> BlockIDs;
  for (auto *BB : OrigBlocks)
    BlockIDs[BB] = RNG();
  // Ensure no duplicate IDs
  SmallDenseSet<uint32_t, 16> UsedIDs;
  for (auto &Pair : BlockIDs) {
    while (UsedIDs.count(Pair.second))
      Pair.second = RNG();
    UsedIDs.insert(Pair.second);
  }

  // Step 5: Remove the entry block's terminator and create the switch variable
  EntryBB->getTerminator()->eraseFromParent();
  IRBuilder<> EntryBuilder(EntryBB);
  AllocaInst *SwitchVar =
      EntryBuilder.CreateAlloca(I32Ty, nullptr, "switchVar");
  EntryBuilder.CreateStore(ConstantInt::get(I32Ty, BlockIDs[FirstBB]),
                           SwitchVar);

  // Step 6: Create the dispatcher structure
  BasicBlock *DispatcherBB = BasicBlock::Create(Ctx, "dispatcher", &F, FirstBB);
  BasicBlock *DispatchEndBB = BasicBlock::Create(Ctx, "dispatchEnd", &F);
  BasicBlock *DefaultBB = BasicBlock::Create(Ctx, "defaultCase", &F);

  // Entry branches to dispatcher
  EntryBuilder.CreateBr(DispatcherBB);

  // Dispatcher: load switchVar, create switch
  IRBuilder<> DispBuilder(DispatcherBB);
  LoadInst *StateVal = DispBuilder.CreateLoad(I32Ty, SwitchVar, "state");
  SwitchInst *DispSwitch =
      DispBuilder.CreateSwitch(StateVal, DefaultBB, OrigBlocks.size());

  // DispatchEnd: branch back to dispatcher
  IRBuilder<>(DispatchEndBB).CreateBr(DispatcherBB);

  // DefaultBB: branch to dispatchEnd (unreachable in practice)
  IRBuilder<>(DefaultBB).CreateBr(DispatchEndBB);

  // Step 7: Add each block as a switch case
  for (auto *BB : OrigBlocks)
    DispSwitch->addCase(
        ConstantInt::get(cast<IntegerType>(I32Ty), BlockIDs[BB]), BB);

  // Step 8: Rewrite terminators of each block
  for (auto *BB : OrigBlocks) {
    Instruction *Term = BB->getTerminator();

    if (auto *BI = dyn_cast<BranchInst>(Term)) {
      IRBuilder<> B(Term);
      if (BI->isUnconditional()) {
        BasicBlock *Succ = BI->getSuccessor(0);
        if (BlockIDs.count(Succ)) {
          B.CreateStore(ConstantInt::get(I32Ty, BlockIDs[Succ]), SwitchVar);
          B.CreateBr(DispatchEndBB);
          Term->eraseFromParent();
        }
      } else {
        BasicBlock *TrueBB = BI->getSuccessor(0);
        BasicBlock *FalseBB = BI->getSuccessor(1);
        if (BlockIDs.count(TrueBB) && BlockIDs.count(FalseBB)) {
          Value *Cond = BI->getCondition();
          Value *TrueID = ConstantInt::get(I32Ty, BlockIDs[TrueBB]);
          Value *FalseID = ConstantInt::get(I32Ty, BlockIDs[FalseBB]);
          Value *Selected = B.CreateSelect(Cond, TrueID, FalseID);
          B.CreateStore(Selected, SwitchVar);
          B.CreateBr(DispatchEndBB);
          Term->eraseFromParent();
        }
      }
    } else if (isa<ReturnInst>(Term)) {
      // Leave return instructions alone
    } else if (auto *SI = dyn_cast<SwitchInst>(Term)) {
      IRBuilder<> B(Term);
      // Build the equivalent series of selects
      Value *Result =
          ConstantInt::get(I32Ty, BlockIDs.count(SI->getDefaultDest())
                                      ? BlockIDs[SI->getDefaultDest()]
                                      : 0);
      for (auto Case : SI->cases()) {
        if (BlockIDs.count(Case.getCaseSuccessor())) {
          Value *CmpVal =
              B.CreateICmpEQ(SI->getCondition(), Case.getCaseValue());
          Result = B.CreateSelect(
              CmpVal,
              ConstantInt::get(I32Ty, BlockIDs[Case.getCaseSuccessor()]),
              Result);
        }
      }
      B.CreateStore(Result, SwitchVar);
      B.CreateBr(DispatchEndBB);
      Term->eraseFromParent();
    }
    // Other terminators (unreachable, etc.) are left as-is
  }

  ++NumFlattened;
  return PreservedAnalyses::none();
}

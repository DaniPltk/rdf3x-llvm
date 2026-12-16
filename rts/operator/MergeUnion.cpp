#include "rts/operator/MergeUnion.hpp"
#include "cts/codegen/PipelineScope.hpp"
#include "rts/operator/PlanPrinter.hpp"
#include "rts/runtime/Runtime.hpp"
//---------------------------------------------------------------------------
// RDF-3X
// (c) 2008 Thomas Neumann. Web site: http://www.mpi-inf.mpg.de/~neumann/rdf3x
//
// This work is licensed under the Creative Commons
// Attribution-Noncommercial-Share Alike 3.0 Unported License. To view a copy
// of this license, visit http://creativecommons.org/licenses/by-nc-sa/3.0/
// or send a letter to Creative Commons, 171 Second Street, Suite 300,
// San Francisco, California, 94105, USA.
//---------------------------------------------------------------------------
MergeUnion::MergeUnion(Register *result, Operator *left, Register *leftReg,
                       Operator *right, Register *rightReg,
                       double expectedOutputCardinality)
    : Operator(expectedOutputCardinality), left(left), right(right),
      leftReg(leftReg), rightReg(rightReg), result(result)
// Constructor
{}
//---------------------------------------------------------------------------
MergeUnion::~MergeUnion()
// Destructor
{
  delete left;
  delete right;
}
//---------------------------------------------------------------------------
unsigned MergeUnion::first()
// Produce the first tuple
{
  observedOutputCardinality = 0;

  // Read the first tuple on the left side
  if ((leftCount = left->first()) == 0) {
    if ((rightCount = right->first()) == 0) {
      state = done;
      return false;
    }
    result->value = rightReg->value;
    state = leftEmpty;
    observedOutputCardinality += rightCount;
    return rightCount;
  }
  leftValue = leftReg->value;

  // Read the first tuple on the right side
  if ((rightCount = right->first()) == 0) {
    result->value = leftReg->value;
    state = rightEmpty;
    observedOutputCardinality += leftCount;
    return leftCount;
  }
  rightValue = rightReg->value;

  // Handle the cases
  if (leftValue < rightValue) {
    result->value = leftValue;
    state = stepLeft;
    observedOutputCardinality += leftCount;
    return leftCount;
  } else if (leftValue > rightValue) {
    result->value = rightValue;
    state = stepRight;
    observedOutputCardinality += rightCount;
    return rightCount;
  } else {
    result->value = leftValue;
    state = stepBoth;

    unsigned count = leftCount + rightCount;
    observedOutputCardinality += count;
    return count;
  }
}
//---------------------------------------------------------------------------
unsigned MergeUnion::next()
// Produce the next tuple
{
  switch (state) {
  case done:
    return false;
  case stepLeft:
  case stepBoth:
    if ((leftCount = left->next()) == 0) {
      result->value = rightValue;
      state = leftEmpty;
      observedOutputCardinality += rightCount;
      return rightCount;
    }
    leftValue = leftReg->value;
    // Fallthrough
  case stepRight:
    if (state != stepLeft) {
      if ((rightCount = right->next()) == 0) {
        result->value = leftValue;
        state = rightEmpty;
        observedOutputCardinality += leftCount;
        return leftCount;
      }
      rightValue = rightReg->value;
    }
    // Handle the cases
    if (leftValue < rightValue) {
      result->value = leftValue;
      state = stepLeft;
      observedOutputCardinality += leftCount;
      return leftCount;
    } else if (leftValue > rightValue) {
      result->value = rightValue;
      state = stepRight;
      observedOutputCardinality += rightCount;
      return rightCount;
    } else {
      result->value = leftValue;
      state = stepBoth;

      unsigned count = leftCount + rightCount;
      observedOutputCardinality += count;
      return count;
    }
  case leftEmpty:
    if ((rightCount = right->next()) == 0) {
      state = done;
      return false;
    }
    result->value = rightReg->value;
    observedOutputCardinality += rightCount;
    return rightCount;
  case rightEmpty:
    if ((leftCount = left->next()) == 0) {
      state = done;
      return false;
    }
    result->value = leftReg->value;
    observedOutputCardinality += leftCount;
    return leftCount;
  }
  return false;
}
//---------------------------------------------------------------------------
void MergeUnion::print(PlanPrinter &out)
// Print the operator tree. Debugging only.
{
  out.beginOperator("MergeUnion", expectedOutputCardinality,
                    observedOutputCardinality);
  out.addEqualPredicateAnnotation(result, leftReg);
  out.addEqualPredicateAnnotation(result, rightReg);
  left->print(out);
  right->print(out);
  out.endOperator();
}
//---------------------------------------------------------------------------
void MergeUnion::addMergeHint(Register *reg1, Register *reg2)
// Add a merge join hint
{
  left->addMergeHint(reg1, reg2);
  right->addMergeHint(reg1, reg2);
}
//---------------------------------------------------------------------------
void MergeUnion::getAsyncInputCandidates(Scheduler &scheduler)
// Register parts of the tree that can be executed asynchronous
{
  left->getAsyncInputCandidates(scheduler);
  right->getAsyncInputCandidates(scheduler);
}
//---------------------------------------------------------------------------
void MergeUnion::produce(IRCompilationContext &ctx) {
  auto &B = ctx.B;

  auto *i64Ty = llvm::Type::getInt64Ty(ctx.llvmCtx);
  selfPtr = B.CreateIntToPtr(
      llvm::ConstantInt::get(i64Ty, reinterpret_cast<uintptr_t>(this)),
      ctx.ptr(), "munion_self");

  auto *fnClear = ctx.declare("rdf3x_munion_clear", ctx.voidT(), {ctx.ptr()});
  auto *fnBase = ctx.declare("rdf3x_munion_base", ctx.ptr(), {ctx.ptr()});
  auto *fnSize = ctx.declare("rdf3x_munion_size", ctx.i32(), {ctx.ptr()});

  B.CreateCall(fnClear, {selfPtr});

  // --- Pipeline 1 (the only breaker): materialize the left side ---
  {
    PipelineScope leftPipe(ctx, ctx.fresh({"munion_left_done"})[0]);
    phase = BuildLeft;
    left->produce(ctx);

    B.SetInsertPoint(leftPipe.doneBB);
  } // ctx.exitBB restored

  // Everything bound during pipeline 1 is dead SSA from here on.
  ctx.values.clear();
  ctx.tuple_count = nullptr;

  // Buffer is complete; the data pointer is stable now (no more push_back).
  leftBase = B.CreateCall(fnBase, {selfPtr}, "munion_lbase");
  leftSizeV = B.CreateCall(fnSize, {selfPtr}, "munion_lsize");

  // Cursor into the left buffer. Persistent: it only ever moves forward across
  // the whole right stream (both inputs are sorted).
  cursor = ctx.allocaInEntry(ctx.i32(), "munion_i");
  B.CreateStore(B.getInt32(0), cursor);

  auto *rightDone = llvm::BasicBlock::Create(
      ctx.llvmCtx, ctx.fresh({"munion_right_done"})[0], ctx.queryFn);
  llvm::BasicBlock *savedExit = ctx.exitBB;
  ctx.exitBB = rightDone;

  phase = StreamRight;
  right->produce(ctx);

  ctx.exitBB = savedExit;
  B.SetInsertPoint(rightDone);

  // Right stream exhausted: emit whatever is left in the buffer, then exit.
  // ~0u is an upper bound on any unsigned key, so this drains the remainder.
  drainLeft(ctx, B.getInt32(~0u));
  B.CreateBr(ctx.exitBB);
}
//---------------------------------------------------------------------------
void MergeUnion::drainLeft(IRCompilationContext &ctx, llvm::Value *bound)
// Emit every buffered left tuple whose value is <= bound, advancing the
// shared cursor. Loads/stores go through the cursor alloca so the loop
// survives parent->consume splitting the current block.
{
  auto &B = ctx.B;
  auto *fn = ctx.queryFn;

  auto L = ctx.fresh({"munion_dl_head", "munion_dl_check", "munion_dl_body",
                      "munion_dl_latch", "munion_dl_done"});
  auto *head = llvm::BasicBlock::Create(ctx.llvmCtx, L[0], fn);
  auto *check = llvm::BasicBlock::Create(ctx.llvmCtx, L[1], fn);
  auto *body = llvm::BasicBlock::Create(ctx.llvmCtx, L[2], fn);
  auto *latch = llvm::BasicBlock::Create(ctx.llvmCtx, L[3], fn);
  auto *done = llvm::BasicBlock::Create(ctx.llvmCtx, L[4], fn);

  B.CreateBr(head);

  // Buffer exhausted?
  B.SetInsertPoint(head);
  auto *i = B.CreateLoad(ctx.i32(), cursor, "i");
  B.CreateCondBr(B.CreateICmpULT(i, leftSizeV), check, done);

  // left[i].value <= bound?  buffer layout is (count,value) with stride 2.
  B.SetInsertPoint(check);
  auto *base = B.CreateMul(i, B.getInt32(2));
  auto *lval =
      B.CreateLoad(ctx.i32(),
                   B.CreateInBoundsGEP(ctx.i32(), leftBase,
                                       B.CreateAdd(base, B.getInt32(1))),
                   "munion_lvalue");
  B.CreateCondBr(B.CreateICmpULE(lval, bound), body, done);

  // Emit the left tuple into the result register.
  B.SetInsertPoint(body);
  auto *base2 = B.CreateMul(B.CreateLoad(ctx.i32(), cursor), B.getInt32(2));
  ctx.tuple_count =
      B.CreateLoad(ctx.i32(), B.CreateInBoundsGEP(ctx.i32(), leftBase, base2),
                   "munion_lcount");
  ctx.values[result] =
      B.CreateLoad(ctx.i32(),
                   B.CreateInBoundsGEP(ctx.i32(), leftBase,
                                       B.CreateAdd(base2, B.getInt32(1))),
                   "munion_lvalue2");

  parent->consume(ctx);

  // parent->consume may have moved/terminated the insert point.
  if (!B.GetInsertBlock()->getTerminator())
    B.CreateBr(latch);

  B.SetInsertPoint(latch);
  B.CreateStore(B.CreateAdd(B.CreateLoad(ctx.i32(), cursor), B.getInt32(1)),
                cursor);
  B.CreateBr(head);

  B.SetInsertPoint(done);
}

void MergeUnion::consume(IRCompilationContext &ctx) {
  auto &B = ctx.B;

  // Build phase: append the current left (count,value) to the buffer.
  if (phase == BuildLeft) {
    auto *fnAppend = ctx.declare("rdf3x_munion_append", ctx.voidT(),
                                 {ctx.ptr(), ctx.i32(), ctx.i32()});
    llvm::Value *count = ctx.tuple_count ? ctx.tuple_count : B.getInt32(1);
    B.CreateCall(fnAppend, {selfPtr, count, ctx.values[leftReg]});
    return;
  }

  // Stream phase: one right tuple arrived. To keep the merged stream sorted,
  // first flush all buffered left tuples <= this right value, then emit the
  // right tuple itself. The cursor is not rewound, so the total work over the
  // whole right stream is a single linear pass of the buffer.
  llvm::Value *rval = ctx.values[rightReg];
  llvm::Value *rcount = ctx.tuple_count ? ctx.tuple_count : B.getInt32(1);

  drainLeft(ctx, rval);

  // Emit the right tuple. result and leftReg are the same register, so bind
  // the value explicitly here.
  ctx.tuple_count = rcount;
  ctx.values[result] = rval;
  parent->consume(ctx);
}

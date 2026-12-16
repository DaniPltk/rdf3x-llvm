#include "rts/operator/NestedLoopJoin.hpp"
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
NestedLoopJoin::NestedLoopJoin(Operator* left,Operator* right,double expectedOutputCardinality)
   : Operator(expectedOutputCardinality),left(left),right(right),
     selfPtr(nullptr),base(nullptr),size(nullptr),scratch(nullptr),cursor(nullptr),scratchTy(nullptr)
   // Constructor
{
}
//---------------------------------------------------------------------------
NestedLoopJoin::~NestedLoopJoin()
   // Destructor
{
   delete left;
   delete right;
}
//---------------------------------------------------------------------------
unsigned NestedLoopJoin::first()
   // Produce the first tuple
{
   observedOutputCardinality=0;

   // Read the first tuple on the left side
   if ((leftCount=left->first())==0)
      return false;

   // Look for tuples on the right side
   unsigned rightCount;
   while ((rightCount=right->first())==0) {
      if ((leftCount=left->next())==0)
         return false;
   }

   unsigned count=leftCount*rightCount;
   observedOutputCardinality+=count;
   return count;
}
//---------------------------------------------------------------------------
unsigned NestedLoopJoin::next()
   // Produce the next tuple
{
   // A simple match?
   unsigned rightCount;
   if ((rightCount=right->next())!=0) {
      unsigned count=leftCount*rightCount;
      observedOutputCardinality+=count;
      return count;
   }

   // No, do we have more tuples on the left hand side?
   if ((leftCount=left->next())==0)
      return false;

   // Yes, look for tuples on the right side
   while ((rightCount=right->first())==0) {
      if ((leftCount=left->next())==0)
         return false;
   }

   unsigned count=leftCount*rightCount;
   observedOutputCardinality+=count;
   return count;
}
//---------------------------------------------------------------------------
void NestedLoopJoin::print(PlanPrinter& out)
   // Print the operator tree. Debugging only.
{
   out.beginOperator("NestedLoopJoin",expectedOutputCardinality,observedOutputCardinality);
   left->print(out);
   right->print(out);
   out.endOperator();
}
//---------------------------------------------------------------------------
void NestedLoopJoin::addMergeHint(Register* reg1,Register* reg2)
   // Add a merge join hint
{
   left->addMergeHint(reg1,reg2);
}
//---------------------------------------------------------------------------
void NestedLoopJoin::getAsyncInputCandidates(Scheduler& scheduler)
   // Register parts of the tree that can be executed asynchronous
{
   left->getAsyncInputCandidates(scheduler);
   right->getAsyncInputCandidates(scheduler);
}
//---------------------------------------------------------------------------
void NestedLoopJoin::produce(IRCompilationContext &ctx)
   // A cross product: materialize the left side into a buffer, then stream the
   // right side and emit every buffered left tuple for each right tuple. This
   // mirrors the interpreted first()/next(), whose output multiplicity is the
   // product leftCount*rightCount, but as two push pipelines.
{
   auto &B = ctx.B;

   // this-pointer constant so the runtime helpers can reach our buffer.
   auto *i64Ty = llvm::Type::getInt64Ty(ctx.llvmCtx);
   selfPtr = B.CreateIntToPtr(
       llvm::ConstantInt::get(i64Ty, reinterpret_cast<uintptr_t>(this)),
       ctx.ptr(), "nlj_self");

   // Registers already bound by enclosing scopes: everything the left side adds
   // on top of these is what we have to materialize. Captured lazily in
   // consumeBuild once the concrete set is known.
   buildSnapshot.clear();
   for (const auto &kv : ctx.values)
      buildSnapshot.insert(kv.first);

   auto *fnClear = ctx.declare("rdf3x_nlj_clear", ctx.voidT(), {ctx.ptr()});
   B.CreateCall(fnClear, {selfPtr});

   // --- Pipeline 1: materialize the left side ---
   {
      PipelineScope leftPipe(ctx, ctx.fresh({"nlj_build_done"})[0]);
      phase = Build;
      left->produce(ctx);

      B.SetInsertPoint(leftPipe.doneBB);
   } // ctx.exitBB restored

   // Everything bound during pipeline 1 is dead SSA from here on.
   ctx.values.clear();
   ctx.tuple_count = nullptr;

   // Buffer is complete; the data pointer is stable now (no more push_back).
   auto *fnBase = ctx.declare("rdf3x_nlj_base", ctx.ptr(), {ctx.ptr()});
   auto *fnSize = ctx.declare("rdf3x_nlj_size", ctx.i32(), {ctx.ptr()});
   base = B.CreateCall(fnBase, {selfPtr}, "nlj_base");
   size = B.CreateCall(fnSize, {selfPtr}, "nlj_size");

   // --- Pipeline 2: stream the right side ---
   phase = Probe;
   right->produce(ctx);
}

void NestedLoopJoin::consume(IRCompilationContext &ctx) {
   if (phase == Build)
      consumeBuild(ctx);
   else
      consumeProbe(ctx);
}
//---------------------------------------------------------------------------
void NestedLoopJoin::consumeBuild(IRCompilationContext &ctx)
   // Build side: append (count, values...) for one left tuple into the buffer.
{
   auto &B = ctx.B;

   // First tuple: the registers the left side introduced (beyond the enclosing
   // scope) are exactly what we materialize, in a fixed order for the whole run.
   if (!scratch) {
      for (const auto &kv : ctx.values)
         if (!buildSnapshot.count(kv.first))
            leftRegs.push_back(kv.first);
      scratchTy = llvm::ArrayType::get(ctx.i32(), leftRegs.size());
      scratch   = ctx.allocaInEntry(scratchTy, "nlj_scratch");
   }

   llvm::Value *valuesPtr;
   if (leftRegs.empty()) {
      valuesPtr = llvm::ConstantPointerNull::get(llvm::cast<llvm::PointerType>(ctx.ptr()));
   } else {
      for (unsigned i = 0, n = leftRegs.size(); i < n; i++) {
         auto *gep = B.CreateConstInBoundsGEP2_32(scratchTy, scratch, 0, i);
         B.CreateStore(ctx.values[leftRegs[i]], gep);
      }
      valuesPtr = B.CreateConstInBoundsGEP2_32(scratchTy, scratch, 0, 0);
   }

   llvm::Value *count = ctx.tuple_count ? ctx.tuple_count : B.getInt32(1);
   auto *fnAppend = ctx.declare("rdf3x_nlj_append", ctx.voidT(),
                                {ctx.ptr(), ctx.i32(), ctx.ptr()});
   B.CreateCall(fnAppend, {selfPtr, count, valuesPtr});
}
//---------------------------------------------------------------------------
void NestedLoopJoin::consumeProbe(IRCompilationContext &ctx)
   // Probe side: emitted once, but lives INSIDE the right pipeline's loop. For
   // the current right tuple, replay every buffered left tuple and emit the
   // cross product, with the product of the two multiplicities.
{
   auto &B = ctx.B;
   auto *fn = ctx.queryFn;
   const unsigned stride = 1 + leftRegs.size();

   llvm::Value *rCount = ctx.tuple_count ? ctx.tuple_count : B.getInt32(1);

   auto L = ctx.fresh({"nlj_head", "nlj_body", "nlj_latch", "nlj_done"});
   auto *head  = llvm::BasicBlock::Create(ctx.llvmCtx, L[0], fn);
   auto *body  = llvm::BasicBlock::Create(ctx.llvmCtx, L[1], fn);
   auto *latch = llvm::BasicBlock::Create(ctx.llvmCtx, L[2], fn);
   auto *done  = llvm::BasicBlock::Create(ctx.llvmCtx, L[3], fn);

   // Persistent cursor over the left buffer (survives parent->consume, which
   // may split the current block).
   if (!cursor)
      cursor = ctx.allocaInEntry(ctx.i32(), "nlj_i");
   B.CreateStore(B.getInt32(0), cursor);
   B.CreateBr(head);

   B.SetInsertPoint(head);
   auto *i = B.CreateLoad(ctx.i32(), cursor, "nlj_cur");
   B.CreateCondBr(B.CreateICmpULT(i, size), body, done);

   B.SetInsertPoint(body);
   auto *tupleBase = B.CreateMul(i, B.getInt32(stride));
   auto *lCount = B.CreateLoad(ctx.i32(),
       B.CreateInBoundsGEP(ctx.i32(), base, tupleBase), "nlj_lcount");
   // Rebind the left registers from the buffer — pipeline 2 owns them now.
   for (unsigned j = 0, n = leftRegs.size(); j < n; j++) {
      auto *off = B.CreateAdd(tupleBase, B.getInt32(1 + j));
      ctx.values[leftRegs[j]] = B.CreateLoad(
          ctx.i32(), B.CreateInBoundsGEP(ctx.i32(), base, off));
   }
   // Output multiplicity is the product, like count=leftCount*rightCount.
   ctx.tuple_count = B.CreateMul(lCount, rCount, "nlj_count");

   parent->consume(ctx);

   // parent->consume may have moved (or terminated) the insert point.
   if (!B.GetInsertBlock()->getTerminator())
      B.CreateBr(latch);

   B.SetInsertPoint(latch);
   auto *next = B.CreateAdd(B.CreateLoad(ctx.i32(), cursor), B.getInt32(1));
   B.CreateStore(next, cursor);
   B.CreateBr(head);

   // Leave the insert point in done so the right pipeline can continue its loop.
   B.SetInsertPoint(done);
   ctx.tuple_count = rCount;   // hygiene: don't leak our product downstream
}
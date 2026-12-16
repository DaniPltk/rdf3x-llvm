#include "rts/operator/MergeJoin.hpp"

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
MergeJoin::MergeJoin(Operator* left,Register* leftValue,const std::vector<Register*>& leftTail,Operator* right,Register* rightValue,const std::vector<Register*>& rightTail,double expectedOutputCardinality)
   : Operator(expectedOutputCardinality),left(left),right(right),leftValue(leftValue),rightValue(rightValue),
     leftTail(leftTail),rightTail(rightTail),scanState(empty)
   // Constructor
{
   leftShadow.resize(leftTail.size()+2);
   rightShadow.resize(rightTail.size()+2);

   left->addMergeHint(leftValue,rightValue);
   right->addMergeHint(leftValue,rightValue);
}
//---------------------------------------------------------------------------
MergeJoin::~MergeJoin()
   // Destructor
{
   delete left;
   delete right;
}
//---------------------------------------------------------------------------
unsigned MergeJoin::first()
   // Produce the first tuple
{
   observedOutputCardinality=0;

   // Read the first tuples
   if ((leftCount=left->first())==0)
      return false;
   if ((rightCount=right->first())==0)
      return false;

   // The rest is done by next
   scanState=scanHasBoth;
   return next();
}
//---------------------------------------------------------------------------
void MergeJoin::copyLeft()
   // Copy the left tuple into its shadow
{
   leftShadow[0]=leftCount;
   leftShadow[1]=leftValue->value;
   for (unsigned index=0,limit=leftTail.size();index<limit;index++)
      leftShadow[2+index]=leftTail[index]->value;
}
//---------------------------------------------------------------------------
void MergeJoin::swapLeft()
   // Swap the left tuple with its shadow
{
   std::swap(leftCount,leftShadow[0]);
   std::swap(leftValue->value,leftShadow[1]);
   for (unsigned index=0,limit=leftTail.size();index<limit;index++)
      std::swap(leftTail[index]->value,leftShadow[index+2]);
}
//---------------------------------------------------------------------------
void MergeJoin::copyRight()
   // Copy the right tuple into its shadow
{
   rightShadow[0]=rightCount;
   rightShadow[1]=rightValue->value;
   for (unsigned index=0,limit=rightTail.size();index<limit;index++)
      rightShadow[2+index]=rightTail[index]->value;
}
//---------------------------------------------------------------------------
void MergeJoin::swapRight()
   // Swap the right tuple with its shadow
{
   std::swap(rightCount,rightShadow[0]);
   std::swap(rightValue->value,rightShadow[1]);
   for (unsigned index=0,limit=rightTail.size();index<limit;index++)
      std::swap(rightTail[index]->value,rightShadow[index+2]);
}
//---------------------------------------------------------------------------
void MergeJoin::handleNM()
   // Handle the n:m case
{
   // Reset the buffer
   buffer.clear();
   bool hasCurrent=true;
   swapRight();

   // The second tuple is the copy
   leftInCopy=true;

   // Spool the right hande side into the buffer
   while (true) {
      // Materialize
      if (hasCurrent) {
         for (std::vector<unsigned>::const_iterator iter=rightShadow.begin(),limit=rightShadow.end();iter!=limit;++iter)
            buffer.push_back(*iter);
      } else {
         buffer.push_back(rightCount);
         buffer.push_back(rightValue->value);
         for (std::vector<Register*>::const_iterator iter=rightTail.begin(),limit=rightTail.end();iter!=limit;++iter)
            buffer.push_back((*iter)->value);
      }

      // Fetch the next tuple
      if (hasCurrent) {
         hasCurrent=false;
      } else {
         if ((rightCount=right->next())==0) {
            bufferIter=buffer.begin();
            scanState=loopSpooledRightEmpty;
            return;
         }
      }

      // End of the block?
      if (rightValue->value!=rightShadow[1]) {
         swapRight();
         bufferIter=buffer.begin();
         scanState=loopSpooledRightHasData;
         return;
      }
   }
}
//---------------------------------------------------------------------------
unsigned MergeJoin::next()
   // Produce the next tuple
{
   // Repeat until a match is found
   while (true) {
      switch (scanState) {
         case empty: return false;
         case scanHasBothSwapped:
            // Move the copies back in
            swapLeft();
            swapRight();
            // Fallthrough...
         case scanStepLeft: case scanStepBoth:
            // Left side
            if (scanState>scanHasBothSwapped) {
               if ((leftCount=left->next())==0)
                  return false;
            }
            // Fallthrough...
         case scanStepRight:
            // Right side...
            if (scanState>scanStepLeft) {
               if ((rightCount=right->next())==0)
                  return false;
            }
            // Fallthrough...
         case scanHasBoth:
            // Compare
            {
               unsigned l=leftValue->value,r=rightValue->value;
               if (l<r) {
                  scanState=scanStepLeft;
                  continue;
               }
               if (l>r) {
                  scanState=scanStepRight;
                  continue;
               }
            }
            // Match. Store the current values and examine the next tuples
            copyLeft();
            if ((leftCount=left->next())==0) {
               swapLeft();
               scanState=loopEmptyLeft;

               unsigned count=leftCount*rightCount;
               observedOutputCardinality+=count;
               return count;
            }
            swapLeft();
            copyRight();
            if ((rightCount=right->next())==0) {
               swapRight();
               scanState=loopEmptyRightHasData;

               unsigned count=leftCount*rightCount;
               observedOutputCardinality+=count;
               return count;
            }
            swapRight();
            // Match. Is this a 1:n or n:m join?
            if (leftValue->value==leftShadow[1]) {
               if (rightValue->value==rightShadow[1]) {
                  handleNM();
                  continue;
               } else {
                  scanState=loopEqualLeftHasData;

                  unsigned count=leftCount*rightCount;
                  observedOutputCardinality+=count;
                  return count;
               }
            } else if (rightValue->value==rightShadow[1]) {
               scanState=loopEqualRightHasData;

               unsigned count=leftCount*rightCount;
               observedOutputCardinality+=count;
               return count;
            }
            // No, just a single match
            scanState=scanHasBothSwapped;
            { unsigned count=leftCount*rightCount;
            observedOutputCardinality+=count;
            return count; }
         case loopEmptyLeft:
            // Left side is empty, compare with the right side
            if ((rightCount=right->next())==0) {
               scanState=empty;
               return false;
            }
            { unsigned l=leftValue->value,r=rightValue->value;
            if (l<r) {
               if (Operator::disableSkipping) {
                  while (right->next()) ;
               }
               scanState=empty;
               return false;
            }
            if (l==r) {
               unsigned count=leftCount*rightCount;
               observedOutputCardinality+=count;
               return count;
            }}
            continue;
         case loopEmptyRight:
            // Right side is empty, compare with the right side
            if ((leftCount=left->next())==0) {
               scanState=empty;
               return false;
            }
            // Fallthrough...
         case loopEmptyRightHasData:
            if (scanState==loopEmptyRightHasData)
               swapLeft();
            scanState=loopEmptyRight;
            { unsigned l=leftValue->value,r=rightValue->value;
            if (l>r) {
               if (Operator::disableSkipping) {
                  while (left->next()) ;
               }
               scanState=empty;
               return false;
            }
            if (l==r) {
               unsigned count=leftCount*rightCount;
               observedOutputCardinality+=count;
               return count;
            }}
            continue;
         case loopEqualLeftHasData:
            // Reuse the copy
            swapLeft(); // fallthrough
         case loopEqualLeft:
            // Block on the left hand side
            if (scanState==loopEqualLeft) {
               if ((leftCount=left->next())==0) {
                  if (Operator::disableSkipping) {
                     while (right->next()) ;
                  }
                  scanState=empty;
                  continue;
               }
            } else scanState=loopEqualLeft;
            // End of block?
            if (leftValue->value!=leftShadow[1]) {
               swapRight();
               scanState=scanHasBoth;
               continue;
            }
            { unsigned count=leftCount*rightCount;
            observedOutputCardinality+=count;
            return count; }
         case loopEqualRightHasData:
            // Reuse the copy
            swapRight();
            // Fallthrough
         case loopEqualRight:
            // Block on the right hand side
            if (scanState==loopEqualRight) {
               if ((rightCount=right->next())==0) {
                  if (Operator::disableSkipping) {
                     while (left->next()) ;
                  }
                  scanState=empty;
                  continue;
               }
            } else scanState=loopEqualRight;
            // End of block?
            if (rightValue->value!=rightShadow[1]) {
               swapLeft();
               scanState=scanHasBoth;
               continue;
            }
            { unsigned count=leftCount*rightCount;
            observedOutputCardinality+=count;
            return count; }
         case loopSpooledRightEmpty:
         case loopSpooledRightHasData:
            // The right hand side is spooled into the buffer...
            if (bufferIter!=buffer.end()) {
               rightCount=*bufferIter; ++bufferIter;
               rightValue->value=*bufferIter; ++bufferIter;
               for (std::vector<Register*>::iterator iter=rightTail.begin(),limit=rightTail.end();iter!=limit;++iter,++bufferIter)
                  (*iter)->value=*bufferIter;
               unsigned count=leftCount*rightCount;
               observedOutputCardinality+=count;
               return count;
            } else {
               // More tuples available on the left hand side?
               if (leftInCopy) {
                  swapLeft();
                  leftInCopy=false;
               } else {
                  if ((leftCount=left->next())==0) {
                     if (Operator::disableSkipping) {
                        while (right->next()) ;
                     }
                     scanState=empty;
                     return false;
                  }
               }
               // Yes. Still within the block?
               if (leftValue->value==leftShadow[1]) {
                  // Yes, continue scanning
                  bufferIter=buffer.begin();
                  continue;
               } else {
                  // No, right hand side empty?
                  if (scanState==loopSpooledRightEmpty) {
                     if (Operator::disableSkipping) {
                        while (left->next()) ;
                     }
                     scanState=empty;
                     return false;
                  } else {
                     swapRight();
                     scanState=scanHasBoth;
                     continue;
                  }
               }
            }
      }
   }
}
//---------------------------------------------------------------------------
void MergeJoin::print(PlanPrinter& out)
   // Print the operator tree. Debugging only.
{
   out.beginOperator("MergeJoin",expectedOutputCardinality,observedOutputCardinality);
   out.addEqualPredicateAnnotation(leftValue,rightValue);
   out.addMaterializationAnnotation(leftTail);
   out.addMaterializationAnnotation(rightTail);
   left->print(out);
   right->print(out);
   out.endOperator();
}
//---------------------------------------------------------------------------
void MergeJoin::addMergeHint(Register* reg1,Register* reg2)
   // Add a merge join hint
{
   left->addMergeHint(reg1,reg2);
   right->addMergeHint(reg1,reg2);
}
//---------------------------------------------------------------------------
void MergeJoin::getAsyncInputCandidates(Scheduler& scheduler)
   // Register parts of the tree that can be executed asynchronous
{
   left->getAsyncInputCandidates(scheduler);
   right->getAsyncInputCandidates(scheduler);
}
//---------------------------------------------------------------------------
namespace {
//---------------------------------------------------------------------------
/// A cursor over the materialized build side.
///
/// When neither child is a sorted scan the build side has to be materialized
/// behind a pipeline breaker. Presenting that buffer as a cursor too means the
/// probe has exactly one implementation, instead of one loop that walks a
/// cursor and a near-identical one that indexes a buffer.
struct BufferCursorEmitter : CursorEmitter {
   /// The operator owning the buffer, as an IR constant
   llvm::Value* selfPtr = nullptr;
   /// Registers of the buffered tail, in buffer column order
   std::vector<Register*> tail;
   /// Buffer base and tuple count, read once after the build completes
   llvm::Value* base = nullptr;
   llvm::Value* size = nullptr;
   /// Current index
   llvm::AllocaInst* idx = nullptr;

   unsigned stride() const { return 2+tail.size(); }

   void destroy(IRCompilationContext&,CompiledCursor&) override {}

   void open(IRCompilationContext& ctx,CompiledCursor& cur) override {
      auto& B=ctx.B;
      // The build pipeline has finished, so the data pointer is stable now
      base=B.CreateCall(ctx.fnBase,{selfPtr},"buf_base");
      size=B.CreateCall(ctx.fnSize,{selfPtr,B.getInt32(stride())},"buf_size");

      cur.valid=ctx.allocaInEntry(ctx.i1(),"buf_valid");
      cur.key=ctx.allocaInEntry(ctx.i32(),"buf_key");
      cur.count=ctx.allocaInEntry(ctx.i32(),"buf_count");
      cur.tail.clear();
      for (Register* r: tail)
         cur.tail.push_back({r,ctx.allocaInEntry(ctx.i32(),"buf_col")});
      idx=ctx.allocaInEntry(ctx.i32(),"buf_idx");
      // A materialized side cannot skip; nothing reads this, but keep it null
      cur.seekTarget=nullptr;

      // Keep key/count defined even for an empty buffer: the probe reads the
      // key branchlessly alongside the valid flag.
      B.CreateStore(B.getInt32(0),cur.key);
      B.CreateStore(B.getInt32(0),cur.count);
      B.CreateStore(B.getInt32(0),idx);
      emitLoad(ctx,cur);
   }

   void step(IRCompilationContext& ctx,CompiledCursor& cur) override {
      auto& B=ctx.B;
      B.CreateStore(B.CreateAdd(B.CreateLoad(ctx.i32(),idx),B.getInt32(1)),idx);
      emitLoad(ctx,cur);
   }

private:
   /// Load the tuple at idx, or clear valid when past the end
   void emitLoad(IRCompilationContext& ctx,CompiledCursor& cur) {
      auto& B=ctx.B;
      auto L=ctx.fresh({"buf_load","buf_end","buf_done"});
      auto* fn=ctx.queryFn;
      auto* loadBB=llvm::BasicBlock::Create(ctx.llvmCtx,L[0],fn);
      auto* endBB=llvm::BasicBlock::Create(ctx.llvmCtx,L[1],fn);
      auto* doneBB=llvm::BasicBlock::Create(ctx.llvmCtx,L[2],fn);

      auto* i=B.CreateLoad(ctx.i32(),idx);
      B.CreateCondBr(B.CreateICmpULT(i,size),loadBB,endBB);

      B.SetInsertPoint(loadBB);
      auto* off=B.CreateMul(i,B.getInt32(stride()));
      B.CreateStore(B.CreateLoad(ctx.i32(),
                       B.CreateInBoundsGEP(ctx.i32(),base,off)),cur.count);
      B.CreateStore(B.CreateLoad(ctx.i32(),
                       B.CreateInBoundsGEP(ctx.i32(),base,
                          B.CreateAdd(off,B.getInt32(1)))),cur.key);
      for (unsigned j=0,n=tail.size();j<n;j++)
         B.CreateStore(B.CreateLoad(ctx.i32(),
                          B.CreateInBoundsGEP(ctx.i32(),base,
                             B.CreateAdd(off,B.getInt32(2+j)))),cur.tail[j].second);
      B.CreateStore(B.getInt1(true),cur.valid);
      B.CreateBr(doneBB);

      B.SetInsertPoint(endBB);
      B.CreateStore(B.getInt1(false),cur.valid);
      B.CreateBr(doneBB);

      B.SetInsertPoint(doneBB);
   }
};
}
//---------------------------------------------------------------------------
void MergeJoin::produce(IRCompilationContext &ctx) {
   auto &B = ctx.B;

   auto *i64Ty = llvm::Type::getInt64Ty(ctx.llvmCtx);
   selfPtr = B.CreateIntToPtr(
       llvm::ConstantInt::get(i64Ty, reinterpret_cast<uintptr_t>(this)),
       ctx.ptr(), "mj_self");

   probeSkipSlot = nullptr;

   Operator* probeSide;
   cursorKey = leftValue;  probeKey = rightValue;
   cursorTail = &leftTail; probeSide = right;

   const bool noCursor = getenv("RDF3X_NO_CURSOR") != nullptr;
   if (!noCursor) {
      if ((cursorEmitter = left->makeCursor(ctx, leftValue, leftTail))) {
         cursorKey = leftValue;  probeKey = rightValue;
         cursorTail = &leftTail; probeSide = right;
      } else if ((cursorEmitter = right->makeCursor(ctx, rightValue, rightTail))) {
         cursorKey = rightValue;  probeKey = leftValue;
         cursorTail = &rightTail; probeSide = left;
      }
   }

   scratchTy  = llvm::ArrayType::get(ctx.i32(), cursorTail->size());
   scratch    = ctx.allocaInEntry(scratchTy, "mj_scratch");
   matchIdx   = ctx.allocaInEntry(ctx.i32(), "mj_i");
   groupKey   = ctx.allocaInEntry(ctx.i32(), "mj_group_key");
   groupCount = ctx.allocaInEntry(ctx.i32(), "mj_group_count");
   groupBase  = ctx.allocaInEntry(ctx.ptr(), "mj_group_base_slot");

   B.CreateCall(ctx.fnGClear, {selfPtr});
   B.CreateStore(B.getInt32(0), groupCount);
   B.CreateStore(B.getInt32(0), groupKey);
   B.CreateStore(llvm::Constant::getNullValue(ctx.ptr()), groupBase);

   // No child is a sorted scan: materialize the left side behind a pipeline
   // breaker and then drive *that* as a cursor, so the probe below does not
   // need to know which case it is in.
   if (!cursorEmitter) {
      B.CreateCall(ctx.fnClear, {selfPtr});
      {
         PipelineScope leftPipe(ctx, ctx.fresh({"mj_left_done"})[0]);
         phase = BuildLeft;
         left->produce(ctx);
         B.SetInsertPoint(leftPipe.doneBB);
      } // ctx.exitBB restored

      // Everything bound during pipeline 1 is dead SSA from here on. Fail
      // loudly on stale reads instead of generating dominance-broken IR:
      ctx.values.clear();
      ctx.tuple_count = nullptr;

      auto bufCursor = std::make_unique<BufferCursorEmitter>();
      bufCursor->selfPtr = selfPtr;
      bufCursor->tail = leftTail;
      cursorEmitter = std::move(bufCursor);
   }

   cursorEmitter->open(ctx, cursor);

   // If the probe side can skip, take its slot: when a probe tuple has no
   // partner we can tell it to jump straight to the cursor's key. Without
   // this the probe streams every page, which is where the push model
   // otherwise loses to the interpreted merge hint.
   probeSkipSlot = probeSide->makeMergeSkipSlot(ctx, probeKey);
   // Clear it where the probe is opened, so a pipeline that gets re-entered
   // under an outer loop cannot inherit the previous run's target.
   if (probeSkipSlot)
      B.CreateStore(B.getInt32(0), probeSkipSlot);

   // Single pipeline from here: the probe side streams, consume() joins.
   phase = ProbeRight;
   probeSide->produce(ctx);

   // The probe pipeline is complete; free the cursor on its exit path.
   B.SetInsertPoint(ctx.exitBB);
   cursorEmitter->destroy(ctx, cursor);
}
//---------------------------------------------------------------------------
void MergeJoin::consume(IRCompilationContext &ctx) {
   if (phase == BuildLeft)
      consumeLeft(ctx);
   else
      consumeProbe(ctx);
}
//---------------------------------------------------------------------------
void MergeJoin::emitSkipRaise(IRCompilationContext &ctx, llvm::Value *value)
{
   if (!probeSkipSlot)
      return;
   auto &B = ctx.B;
   auto *cur = B.CreateLoad(ctx.i32(), probeSkipSlot, "mj_skip_cur");
   B.CreateStore(B.CreateSelect(B.CreateICmpUGT(value, cur), value, cur,
                                "mj_skip_max"),
                 probeSkipSlot);
}
//---------------------------------------------------------------------------
llvm::Value* MergeJoin::makeMergeSkipSlot(IRCompilationContext &ctx, Register *key)
{
   if ((key != leftValue) && (key != rightValue))
      return 0;

   if (left->makeCursor(ctx, leftValue, leftTail))
      return right->makeMergeSkipSlot(ctx, rightValue);
   if (right->makeCursor(ctx, rightValue, rightTail))
      return left->makeMergeSkipSlot(ctx, leftValue);

   return right->makeMergeSkipSlot(ctx, rightValue);
}

//---------------------------------------------------------------------------
void MergeJoin::consumeLeft(IRCompilationContext &ctx)
   // Build side: append (count, key, tail...) to the buffer.
   // Tuples arrive sorted by key, so no sorting is needed.
{
   auto &B = ctx.B;

   for (unsigned i = 0, n = cursorTail->size(); i < n; i++) {
      auto *gep = B.CreateConstInBoundsGEP2_32(scratchTy, scratch, 0, i);
      B.CreateStore(ctx.values[(*cursorTail)[i]], gep);
   }
   auto *tailPtr = B.CreateConstInBoundsGEP2_32(scratchTy, scratch, 0, 0);

   llvm::Value *count = ctx.tuple_count ? ctx.tuple_count : B.getInt32(1);
   B.CreateCall(ctx.fnAppend, {selfPtr, count, ctx.values[cursorKey], tailPtr,
                               B.getInt32(cursorTail->size())});
}
//---------------------------------------------------------------------------
void MergeJoin::consumeProbe(IRCompilationContext &ctx)
   // The probe. Emitted once inside the probe pipeline's loop, and the only
   // probe implementation -- the build side is a cursor either way, over a
   // sorted scan or over the materialized buffer.
   //
   // Per probe tuple: reuse the buffered group if its key still matches,
   // otherwise advance the cursor to the probe key (with B-tree skips via the
   // seek hint, when the cursor has one) and collect the new group. Duplicate
   // probe keys rescan the group buffer -- that is the whole n:m case, and it
   // is why the group has to be buffered at all: a cursor cannot rewind.
{
   auto &B = ctx.B;
   const unsigned stride = 2 + cursorTail->size();

   llvm::Value *rKey   = ctx.values[probeKey];
   llvm::Value *rCount = ctx.tuple_count ? ctx.tuple_count : B.getInt32(1);

   auto L = ctx.fresh({"mj_check_group", "mj_refill",
                       "mj_adv_head", "mj_adv_check", "mj_adv_step",
                       "mj_adv_done", "mj_no_match",
                       "mj_collect_init", "mj_collect_head",
                       "mj_collect_body", "mj_collect_done",
                       "mj_emit_init", "mj_emit_head", "mj_emit_body",
                       "mj_done"});
   auto *fn = ctx.queryFn;
   auto *checkGroup  = llvm::BasicBlock::Create(ctx.llvmCtx, L[0], fn);
   auto *refill      = llvm::BasicBlock::Create(ctx.llvmCtx, L[1], fn);
   auto *advHead     = llvm::BasicBlock::Create(ctx.llvmCtx, L[2], fn);
   auto *advCheck    = llvm::BasicBlock::Create(ctx.llvmCtx, L[3], fn);
   auto *advStep     = llvm::BasicBlock::Create(ctx.llvmCtx, L[4], fn);
   auto *advDone     = llvm::BasicBlock::Create(ctx.llvmCtx, L[5], fn);
   auto *noMatch     = llvm::BasicBlock::Create(ctx.llvmCtx, L[6], fn);
   auto *collectInit = llvm::BasicBlock::Create(ctx.llvmCtx, L[7], fn);
   auto *collectHead = llvm::BasicBlock::Create(ctx.llvmCtx, L[8], fn);
   auto *collectBody = llvm::BasicBlock::Create(ctx.llvmCtx, L[9], fn);
   auto *collectDone = llvm::BasicBlock::Create(ctx.llvmCtx, L[10], fn);
   auto *emitInit    = llvm::BasicBlock::Create(ctx.llvmCtx, L[11], fn);
   auto *emitHead    = llvm::BasicBlock::Create(ctx.llvmCtx, L[12], fn);
   auto *emitBody    = llvm::BasicBlock::Create(ctx.llvmCtx, L[13], fn);
   auto *done        = llvm::BasicBlock::Create(ctx.llvmCtx, L[14], fn);

   B.CreateBr(checkGroup);

   // ---- is the buffered group still the current one? ----
   // A non-empty group keyed on this probe key. groupCount doubles as the
   // validity flag: collect always appends at least one tuple, and refill
   // resets it to zero. Probe keys arrive sorted, so a non-matching group can
   // only be stale (groupKey < rKey), never ahead of the probe.
   B.SetInsertPoint(checkGroup);
   auto *gc = B.CreateLoad(ctx.i32(), groupCount, "mj_gc");
   auto *gk = B.CreateLoad(ctx.i32(), groupKey, "mj_gk");
   B.CreateCondBr(B.CreateAnd(B.CreateICmpNE(gc, B.getInt32(0)),
                              B.CreateICmpEQ(gk, rKey)),
                  emitInit, refill);

   // ---- group is stale: move the cursor to the probe key ----
   // The group buffer is NOT cleared here. Most probe tuples never match (on
   // yago-b1, 606 of 126097), and clearing is a store through the operator
   // pointer that makes the optimizer forget every other load in the loop.
   // groupCount=0 already makes the stale contents unreachable, and the
   // collect path clears before it appends.
   B.SetInsertPoint(refill);
   B.CreateStore(B.getInt32(0), groupCount);
   // Arm the seek hint, so a page miss during the advance re-descends the
   // B-tree to rKey instead of walking pages linearly. Unconditional: the
   // hint only ever raises and rKey is non-decreasing, so arming it when the
   // cursor already sits at or past rKey is a no-op. Testing first cost two
   // extra blocks and measured as noise. A cursor over the materialized
   // buffer has nothing to seek and supplies no slot.
   if (cursor.seekTarget)
      B.CreateStore(rKey, cursor.seekTarget);
   auto *rcValid = B.CreateLoad(ctx.i1(), cursor.valid, "mj_cur_valid0");
   // Cursor exhausted with nothing buffered: both inputs are sorted, so no
   // future probe tuple can match either -- leave the pipeline. This is the
   // compiled analog of "return false" and composes under outer breakers.
   B.CreateCondBr(rcValid, advHead, ctx.exitBB);

   // ---- advance the cursor while its key is below the probe key ----
   B.SetInsertPoint(advHead);
   auto *valid = B.CreateLoad(ctx.i1(), cursor.valid, "mj_cur_valid");
   B.CreateCondBr(valid, advCheck, ctx.exitBB);

   B.SetInsertPoint(advCheck);
   auto *lKey = B.CreateLoad(ctx.i32(), cursor.key, "mj_cur_key");
   B.CreateCondBr(B.CreateICmpULT(lKey, rKey), advStep, advDone);

   B.SetInsertPoint(advStep);
   cursorEmitter->step(ctx, cursor);
   B.CreateBr(advHead);

   B.SetInsertPoint(advDone);
   auto *lKey2 = B.CreateLoad(ctx.i32(), cursor.key);
   // lKey2 > rKey: this probe tuple has no partner
   B.CreateCondBr(B.CreateICmpEQ(lKey2, rKey), collectInit, noMatch);

   // ---- no partner for this probe tuple ----
   B.SetInsertPoint(noMatch);
   // The cursor sits at lKey2 > rKey, so no probe tuple below lKey2 can match:
   // let the probe side B-tree over everything in between. Both inputs are
   // sorted and the cursor only moves forward, so this only ever raises.
   emitSkipRaise(ctx, lKey2);
   B.CreateBr(done);

   // ---- collect the equal-key group into the group buffer ----
   B.SetInsertPoint(collectInit);
   B.CreateCall(ctx.fnGClear, {selfPtr});
   B.CreateBr(collectHead);

   // Both exits of the old two-block test went to collectDone, so it folds
   // into one branchless condition. cursor.key stays defined once the cursor
   // has been opened, including after it runs out.
   B.SetInsertPoint(collectHead);
   auto *cv = B.CreateLoad(ctx.i1(), cursor.valid);
   auto *ck = B.CreateLoad(ctx.i32(), cursor.key);
   B.CreateCondBr(B.CreateAnd(cv, B.CreateICmpEQ(ck, rKey)),
                  collectBody, collectDone);

   B.SetInsertPoint(collectBody);
   for (unsigned i = 0, n = cursorTail->size(); i < n; i++) {
      llvm::AllocaInst *src = nullptr;
      for (auto &entry: cursor.tail)
         if (entry.first == (*cursorTail)[i])
            src = entry.second;
      auto *gep = B.CreateConstInBoundsGEP2_32(scratchTy, scratch, 0, i);
      B.CreateStore(B.CreateLoad(ctx.i32(), src), gep);
   }
   auto *tailPtr = B.CreateConstInBoundsGEP2_32(scratchTy, scratch, 0, 0);
   llvm::Value *lCount = cursor.count
       ? (llvm::Value*)B.CreateLoad(ctx.i32(), cursor.count, "mj_cur_count")
       : (llvm::Value*)B.getInt32(1);
   B.CreateCall(ctx.fnGAppend, {selfPtr, lCount, rKey, tailPtr,
                                B.getInt32(cursorTail->size())});
   // We know the group size exactly, so the emit path never needs the
   // runtime's size helper (which divides by a runtime stride).
   B.CreateStore(B.CreateAdd(B.CreateLoad(ctx.i32(), groupCount), B.getInt32(1)),
                 groupCount);
   cursorEmitter->step(ctx, cursor);
   B.CreateBr(collectHead);

   B.SetInsertPoint(collectDone);
   B.CreateStore(rKey, groupKey);
   // The data pointer is stable until the next collect, so cache it once per
   // group instead of re-reading the vector on every probe tuple.
   B.CreateStore(B.CreateCall(ctx.fnGBase, {selfPtr}, "mj_group_base"), groupBase);
   B.CreateBr(emitInit);

   // ---- emit one output per buffered build tuple ----
   B.SetInsertPoint(emitInit);
   auto *base = B.CreateLoad(ctx.ptr(), groupBase, "mj_base");
   auto *size = B.CreateLoad(ctx.i32(), groupCount, "mj_group_size");
   B.CreateStore(B.getInt32(0), matchIdx);
   B.CreateBr(emitHead);

   B.SetInsertPoint(emitHead);
   auto *i = B.CreateLoad(ctx.i32(), matchIdx, "mj_i");
   B.CreateCondBr(B.CreateICmpULT(i, size), emitBody, done);

   B.SetInsertPoint(emitBody);
   auto *off    = B.CreateMul(i, B.getInt32(stride));
   auto *lCnt   = B.CreateLoad(ctx.i32(),
                      B.CreateInBoundsGEP(ctx.i32(), base, off), "l_count");
   // Rebind the build side from the buffer for downstream consumers
   ctx.values[cursorKey] = rKey;                    // keys are equal on a match
   for (unsigned j = 0, n = cursorTail->size(); j < n; j++) {
      auto *colOff = B.CreateAdd(off, B.getInt32(2 + j));
      ctx.values[(*cursorTail)[j]] = B.CreateLoad(
          ctx.i32(), B.CreateInBoundsGEP(ctx.i32(), base, colOff));
   }
   // Count protocol: output multiplicity is the product, exactly like
   // count=leftCount*rightCount in the interpreted next().
   ctx.tuple_count = B.CreateMul(lCnt, rCount, "mj_count");

   parent->consume(ctx);

   // parent->consume may have moved the insert point -- continue from there.
   auto *i2 = B.CreateLoad(ctx.i32(), matchIdx);
   B.CreateStore(B.CreateAdd(i2, B.getInt32(1)), matchIdx);
   B.CreateBr(emitHead);

   B.SetInsertPoint(done);
   ctx.tuple_count = rCount;   // hygiene: don't leak our product downstream
}

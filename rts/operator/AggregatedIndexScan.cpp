#include "rts/operator/AggregatedIndexScan.hpp"
#include "cts/codegen/CompiledCursor.hpp"
#include "rts/operator/PlanPrinter.hpp"
#include "rts/runtime/Runtime.hpp"
#include <cassert>
#include <iostream>
//---------------------------------------------------------------------------
/// Emit the creation of a skipping-enabled AggregatedFactsSegment::Scan.
/// See emitScanCreate in IndexScan.cpp.
static llvm::Value* emitAggregatedScanCreate(IRCompilationContext& ctx,AggregatedIndexScan* op)
{
   auto* i64Ty=llvm::Type::getInt64Ty(ctx.llvmCtx);
   auto* self=ctx.B.CreateIntToPtr(
       llvm::ConstantInt::get(i64Ty,reinterpret_cast<uintptr_t>(op)),
       ctx.ptr(),"agg_scan_self");
   return ctx.B.CreateCall(ctx.fn_createAggregated_hinted,{self},"scan");
}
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
/// Implementation
class AggregatedIndexScan::Scan : public AggregatedIndexScan {
   public:
   /// Constructor
   Scan(Database& db,Database::DataOrder order,Register* value1,bool bound1,Register* value2,bool bound2,double expectedOutputCardinality) : AggregatedIndexScan(db,order,value1,bound1,value2,bound2,expectedOutputCardinality) {}

   /// First tuple
   unsigned first();
   /// Next tuple
   unsigned next();

   void produce(IRCompilationContext& ctx);

   void consume(IRCompilationContext& ctx);
};
//---------------------------------------------------------------------------
/// Implementation
class AggregatedIndexScan::ScanFilter2 : public AggregatedIndexScan {
   public:
   /// The filter value
   unsigned filter;

   public:
   /// Constructor
   ScanFilter2(Database& db,Database::DataOrder order,Register* value1,bool bound1,Register* value2,bool bound2,double expectedOutputCardinality) : AggregatedIndexScan(db,order,value1,bound1,value2,bound2,expectedOutputCardinality) {}

   /// First tuple
   unsigned first();
   /// Next tuple
   unsigned next();

   void produce(IRCompilationContext& ctx);

   void consume(IRCompilationContext& ctx);
};
//---------------------------------------------------------------------------
/// Implementation
class AggregatedIndexScan::ScanPrefix1 : public AggregatedIndexScan {
   private:
   /// The stop condition
   unsigned stop1;

   public:
   /// Constructor
   ScanPrefix1(Database& db,Database::DataOrder order,Register* value1,bool bound1,Register* value2,bool bound2,double expectedOutputCardinality) : AggregatedIndexScan(db,order,value1,bound1,value2,bound2,expectedOutputCardinality) {}

   /// First tuple
   unsigned first();
   /// Next tuple
   unsigned next();

   void produce(IRCompilationContext& ctx);

   void consume(IRCompilationContext& ctx);
};
//---------------------------------------------------------------------------
/// Implementation
class AggregatedIndexScan::ScanPrefix12 : public AggregatedIndexScan {
   private:
   /// The stop condition
   unsigned stop1,stop2;

   public:
   /// Constructor
   ScanPrefix12(Database& db,Database::DataOrder order,Register* value1,bool bound1,Register* value2,bool bound2,double expectedOutputCardinality) : AggregatedIndexScan(db,order,value1,bound1,value2,bound2,expectedOutputCardinality) {}

   /// First tuple
   unsigned first();
   /// Next tuple
   unsigned next();

   void produce(IRCompilationContext& ctx);

   void consume(IRCompilationContext& ctx);
};
//---------------------------------------------------------------------------
AggregatedIndexScan::Hint::Hint(AggregatedIndexScan& scan)
   : scan(scan)
   // Constructor
{
}
//---------------------------------------------------------------------------
AggregatedIndexScan::Hint::~Hint()
   // Destructor
{
}
//---------------------------------------------------------------------------
void AggregatedIndexScan::Hint::next(unsigned& value1,unsigned& value2)
   // Scanning hint
{
   // First value
   if (scan.bound1) {
      unsigned v=scan.value1->value;
      if ((~v)&&(v>value1)) {
         value1=v;
         value2=0;
      }
   }
   for (std::vector<Register*>::const_iterator iter=scan.merge1.begin(),limit=scan.merge1.end();iter!=limit;++iter) {
      unsigned v=(*iter)->value;
      if ((~v)&&(v>value1)) {
         value1=v;
         value2=0;
      }
   }
   if (scan.value1->domain) {
      unsigned v=scan.value1->domain->nextCandidate(value1);
      if (v>value1) {
         value1=v;
         value2=0;
      }
   }

   // Second value
   if (scan.bound2) {
      unsigned v=scan.value2->value;
      if ((~v)&&(v>value2)) {
         value2=v;
      }
   }
   for (std::vector<Register*>::const_iterator iter=scan.merge2.begin(),limit=scan.merge2.end();iter!=limit;++iter) {
      unsigned v=(*iter)->value;
      if ((~v)&&(v>value2)) {
         value2=v;
      }
   }
   if (scan.value2->domain) {
      unsigned v=scan.value2->domain->nextCandidate(value2);
      if (v>value2) {
         value2=v;
      }
   }
}
//---------------------------------------------------------------------------
AggregatedIndexScan::CgHint::CgHint(AggregatedIndexScan& scan)
   : scan(scan),mergeTarget(0)
   // Constructor
{
}
//---------------------------------------------------------------------------
AggregatedIndexScan::CgHint::~CgHint()
   // Destructor
{
}
//---------------------------------------------------------------------------
void AggregatedIndexScan::CgHint::next(unsigned& value1,unsigned& value2)
   // Scanning hint for generated code: bound values, domains, and a merge
   // join's probe-side skip target. Still no merge-hint *registers* (see
   // IndexScan::CgHint for why) -- mergeTarget is written explicitly by the
   // generated code instead, so it is always in sync with the pipeline.
{
   // The skip target applies to the sort key, i.e. the first unbound column
   unsigned skip1=scan.bound1?0:mergeTarget;
   unsigned skip2=(scan.bound1&&!scan.bound2)?mergeTarget:0;

   // First value
   if (scan.bound1) {
      unsigned v=scan.value1->value;
      if ((~v)&&(v>value1)) {
         value1=v;
         value2=0;
      }
   }
   if (skip1>value1) {
      value1=skip1;
      value2=0;
   }
   if (scan.value1->domain) {
      unsigned v=scan.value1->domain->nextCandidate(value1);
      if (v>value1) {
         value1=v;
         value2=0;
      }
   }

   // Second value
   if (scan.bound2) {
      unsigned v=scan.value2->value;
      if ((~v)&&(v>value2)) {
         value2=v;
      }
   }
   if (skip2>value2) {
      value2=skip2;
   }
   if (scan.value2->domain) {
      unsigned v=scan.value2->domain->nextCandidate(value2);
      if (v>value2) {
         value2=v;
      }
   }
}
//---------------------------------------------------------------------------
llvm::Value* AggregatedIndexScan::makeMergeSkipSlot(IRCompilationContext& ctx,Register* key)
   // Codegen: hand out the CgHint's skip slot when `key` is our sort key
{
   Register* sortKey=bound1?(bound2?0:value2):value1;
   if ((!sortKey)||(sortKey!=key))
      return 0;
   return ctx.B.CreateIntToPtr(
      llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx.llvmCtx),
                             reinterpret_cast<uintptr_t>(&cgHint.mergeTarget)),
      ctx.ptr(),"ais_skip_slot");
}
//---------------------------------------------------------------------------
AggregatedIndexScan::AggregatedIndexScan(Database& db,Database::DataOrder order,Register* value1,bool bound1,Register* value2,bool bound2,double expectedOutputCardinality)
   : Operator(expectedOutputCardinality),value1(value1),value2(value2),bound1(bound1),bound2(bound2),facts(db.getAggregatedFacts(order)),order(order),
     scan(disableSkipping?0:&hint),hint(*this),cgHint(*this)
   // Constructor
{
}
//---------------------------------------------------------------------------
AggregatedIndexScan::~AggregatedIndexScan()
   // Destructor
{
}
//---------------------------------------------------------------------------
void AggregatedIndexScan::print(PlanPrinter& out)
   // Print the operator tree. Debugging only.
{
   const char* scanType = "";
   switch (order) {
      case Database::Order_Subject_Predicate_Object: scanType="SubjectPredicate"; break;
      case Database::Order_Subject_Object_Predicate: scanType="SubjectObject"; break;
      case Database::Order_Object_Predicate_Subject: scanType="ObjectPredicate"; break;
      case Database::Order_Object_Subject_Predicate: scanType="ObjectSubject"; break;
      case Database::Order_Predicate_Subject_Object: scanType="PredicateSubject"; break;
      case Database::Order_Predicate_Object_Subject: scanType="PredicateObject"; break;
   }
   out.beginOperator("AggregatedIndexScan",expectedOutputCardinality,observedOutputCardinality);
   out.addArgumentAnnotation(scanType);
   out.addScanAnnotation(value1,bound1);
   out.addScanAnnotation(value2,bound2);
   out.endOperator();
}
//---------------------------------------------------------------------------
static void handleHints(Register* reg1,Register* reg2,Register* result,std::vector<Register*>& merges)
   // Add hints
{
   bool has1=false,has2=false;
   for (std::vector<Register*>::const_iterator iter=merges.begin(),limit=merges.end();iter!=limit;++iter) {
      if ((*iter)==reg1) has1=true;
      if ((*iter)==reg2) has2=true;
   }
   if (reg1==result) has1=true;
   if (reg2==result) has2=true;

   if (has1&&(!has2)) merges.push_back(reg2);
   if (has2&&(!has1)) merges.push_back(reg1);
}
//---------------------------------------------------------------------------
void AggregatedIndexScan::addMergeHint(Register* reg1,Register* reg2)
   // Add a merge join hint
{
   handleHints(reg1,reg2,value1,merge1);
   handleHints(reg1,reg2,value2,merge2);
}
//---------------------------------------------------------------------------
void AggregatedIndexScan::getAsyncInputCandidates(Scheduler& /*scheduler*/)
   // Register parts of the tree that can be executed asynchronous
{
}
//---------------------------------------------------------------------------
std::unique_ptr<CursorEmitter> AggregatedIndexScan::makeCursor(IRCompilationContext& ctx,Register* key,const std::vector<Register*>& tail)
   // Codegen: drive this scan as an inlined cursor (cursor-mode MergeJoin)
{
   auto emitter=std::make_unique<ScanCursorEmitter>();
   emitter->columns=2;
   emitter->hasCount=true;
   Register* regs[2]={value1,value2};
   bool bounds[2]={bound1,bound2};
   for (unsigned c=0;c<2;c++) {
      emitter->regs[c]=regs[c];
      emitter->bound[c]=bounds[c];
      emitter->boundVal[c]=bounds[c]?regs[c]->value:0;
   }
   if (!emitter->supports(key,tail))
      return nullptr;

   emitter->fnGetFacts=ctx.fn_getAggregatedFacts;
   emitter->orderVal=IRCompilationContext::orderEnumValue(order);
   emitter->fnCreateHinted=ctx.declare("rdf3x_hinted_aggregated_scan_create",ctx.ptr(),{ctx.ptr(),ctx.ptr()});
   emitter->fnDestroyHinted=ctx.declare("rdf3x_hinted_aggregated_scan_destroy",ctx.voidT(),{ctx.ptr()});
   emitter->fnHintedScan=ctx.declare("rdf3x_hinted_aggregated_scan_scan",ctx.ptr(),{ctx.ptr()});
   emitter->fnHintedTargets=ctx.declare("rdf3x_hinted_aggregated_scan_targets",ctx.ptr(),{ctx.ptr()});
   emitter->fnFirstWithBounds=ctx.fn_aggregatedFirstWithBounds;
   emitter->fnReadNextPage=ctx.fn_readNextPageAggregated;
   emitter->fnGetPos=ctx.fn_getPosAggregatedFactSegment;
   emitter->fnGetPosLimit=ctx.fn_getPosLimitAggregatedFactSegment;
   return emitter;
}
//---------------------------------------------------------------------------
AggregatedIndexScan* AggregatedIndexScan::create(Database& db,Database::DataOrder order,Register* subject,bool subjectBound,Register* predicate,bool predicateBound,Register* object,bool objectBound,double expectedOutputCardinality)
   // Constructor
{
   // Setup the slot bindings
   Register* value1=0,*value2=0;
   bool bound1=false,bound2=false;
   switch (order) {
      case Database::Order_Subject_Predicate_Object:
         value1=subject; value2=predicate;
         bound1=subjectBound; bound2=predicateBound;
         assert(!object);
         break;
      case Database::Order_Subject_Object_Predicate:
         value1=subject; value2=object;
         bound1=subjectBound; bound2=objectBound;
         assert(!predicate);
         break;
      case Database::Order_Object_Predicate_Subject:
         value1=object; value2=predicate;
         bound1=objectBound; bound2=predicateBound;
         assert(!subject);
         break;
      case Database::Order_Object_Subject_Predicate:
         value1=object; value2=subject;
         bound1=objectBound; bound2=subjectBound;
         assert(!predicate);
         break;
      case Database::Order_Predicate_Subject_Object:
         value1=predicate; value2=subject;
         bound1=predicateBound; bound2=subjectBound;
         assert(!object);
         break;
      case Database::Order_Predicate_Object_Subject:
         value1=predicate; value2=object;
         bound1=predicateBound; bound2=objectBound;
         assert(!subject);
         break;
   }

   // Construct the proper operator
   AggregatedIndexScan* result;
   if (!bound1) {
      if (bound2)
         result=new ScanFilter2(db,order,value1,bound1,value2,bound2,expectedOutputCardinality); else
         result=new Scan(db,order,value1,bound1,value2,bound2,expectedOutputCardinality);
   } else {
      if (!bound2)
         result=new ScanPrefix1(db,order,value1,bound1,value2,bound2,expectedOutputCardinality); else
         result=new ScanPrefix12(db,order,value1,bound1,value2,bound2,expectedOutputCardinality);
   }

   return result;
}
//---------------------------------------------------------------------------
unsigned AggregatedIndexScan::Scan::first()
   // Produce the first tuple
{
   observedOutputCardinality=0;

   if (!scan.first(facts))
      return false;
   value1->value=scan.getValue1();
   value2->value=scan.getValue2();

   unsigned count=scan.getCount();
   observedOutputCardinality+=count;
   return count;
}
//---------------------------------------------------------------------------
unsigned AggregatedIndexScan::Scan::next()
   // Produce the next tuple
{
   if (!scan.next())
      return false;
   value1->value=scan.getValue1();
   value2->value=scan.getValue2();

   unsigned count=scan.getCount();
   observedOutputCardinality+=count;
   return count;
}
void AggregatedIndexScan::Scan::produce(IRCompilationContext &ctx) {
   auto &B = ctx.B;

    // getFacts
    auto *facts = B.CreateCall(ctx.fn_getAggregatedFacts,
                               {ctx.dbReference, B.getInt32(ctx.orderEnumValue(order))}, "facts");

    // FactsSegment::Scan* scan = rdf3x_scan_create()
    auto *scan = emitAggregatedScanCreate(ctx, this);

    // if (scan->first(facts))
    auto *didFirst = B.CreateCall(ctx.fn_aggregatedFirst, {scan, facts}, "did_first");

    auto *ifCheckBB = llvm::BasicBlock::Create(ctx.llvmCtx, "if.check.scan", ctx.queryFn);
    auto *innerLoopBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.loop.scan", ctx.queryFn);
    auto *innerLatchBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.latch.scan", ctx.queryFn);
    auto *nextPageBB = llvm::BasicBlock::Create(ctx.llvmCtx, "next.page.scan", ctx.queryFn);

    B.CreateBr(ifCheckBB);

    // --- if (didFirst): get initial pos/posLimit BEFORE branching ---
    B.SetInsertPoint(ifCheckBB);
    auto *initPos = B.CreateCall(ctx.fn_getPosAggregatedFactSegment, {scan}, "init_pos");
    auto *initPosLimit = B.CreateCall(ctx.fn_getPosLimitAggregatedFactSegment, {scan}, "init_pos_limit");
    B.CreateCondBr(didFirst, innerLoopBB, ctx.exitBB);

    // --- inner loop header ---
    B.SetInsertPoint(innerLoopBB);
    auto *posPtr = B.CreatePHI(ctx.ptr(), 3, "pos");
    auto *posLimitPtr = B.CreatePHI(ctx.ptr(), 3, "pos_limit");

    // incoming from ifCheckBB (first iteration)
    posPtr->addIncoming(initPos, ifCheckBB);
    posLimitPtr->addIncoming(initPosLimit, ifCheckBB);

    // --- load values directly from pos ---
    ctx.values[value1] = B.CreateLoad(ctx.i32(),
                                      B.CreateGEP(ctx.i32(), posPtr, B.getInt32(0), "ptr.v1"), "v1");
    ctx.values[value2] = B.CreateLoad(ctx.i32(),
                                      B.CreateGEP(ctx.i32(), posPtr, B.getInt32(1), "ptr.v2"), "v2");
    ctx.tuple_count = B.CreateLoad(ctx.i32(),
       B.CreateGEP(ctx.i32(), posPtr, B.getInt32(2), "ptr.count"), "count");

    parent->consume(ctx);

    if (!B.GetInsertBlock()->getTerminator())
        B.CreateBr(innerLatchBB);

    // --- inner latch: advance by 3 i32s (= sizeof(Triple) = 12 bytes) ---
    B.SetInsertPoint(innerLatchBB);
    auto *nextPos = B.CreateGEP(ctx.i32(), posPtr, B.getInt32(3), "pos.next");
    auto *pageExhausted = B.CreateICmpUGE(nextPos, posLimitPtr, "page_exhausted");
    B.CreateCondBr(pageExhausted, nextPageBB, innerLoopBB);

    // incoming from innerLatchBB (normal increment, posLimit unchanged)
    posPtr->addIncoming(nextPos, innerLatchBB);
    posLimitPtr->addIncoming(posLimitPtr, innerLatchBB);

    // --- next page: reload pos/posLimit after page flip ---
    B.SetInsertPoint(nextPageBB);
    auto *hasMore = B.CreateCall(ctx.fn_readNextPageAggregated, {scan}, "has_more");
    auto *newPos = B.CreateCall(ctx.fn_getPosAggregatedFactSegment, {scan}, "pos.new");
    auto *newPosLimit = B.CreateCall(ctx.fn_getPosLimitAggregatedFactSegment, {scan}, "pos_limit.new");

    // incoming from nextPageBB (after page flip)
    posPtr->addIncoming(newPos, nextPageBB);
    posLimitPtr->addIncoming(newPosLimit, nextPageBB);

    B.CreateCondBr(hasMore, innerLoopBB, ctx.exitBB);

    // --- exit ---
    B.SetInsertPoint(ctx.exitBB);
    B.CreateCall(ctx.fn_destroyAggregated, {scan});
}

void AggregatedIndexScan::Scan::consume(IRCompilationContext &ctx) {}
//---------------------------------------------------------------------------
unsigned AggregatedIndexScan::ScanFilter2::first()
   // Produce the first tuple
{
   observedOutputCardinality=0;
   filter=value2->value;

   if (!scan.first(facts))
      return false;
   if (scan.getValue2()!=filter)
      return next();
   value1->value=scan.getValue1();

   unsigned count=scan.getCount();
   observedOutputCardinality+=count;
   return count;
}
//---------------------------------------------------------------------------
unsigned AggregatedIndexScan::ScanFilter2::next()
   // Produce the next tuple
{
   while (true) {
      if (!scan.next())
         return false;
      if (scan.getValue2()!=filter)
         continue;
      value1->value=scan.getValue1();

      unsigned count=scan.getCount();
      observedOutputCardinality+=count;
      return count;
   }
}
void AggregatedIndexScan::ScanFilter2::produce(IRCompilationContext &ctx) {
   auto &B = ctx.B;

   llvm::Value *filter2 = B.getInt32(value2->value);

   auto *facts = B.CreateCall(ctx.fn_getAggregatedFacts,
                              {ctx.dbReference, B.getInt32(ctx.orderEnumValue(order))}, "facts");
   auto *scan = emitAggregatedScanCreate(ctx, this);
   auto *didFirst = B.CreateCall(ctx.fn_aggregatedFirst, {scan, facts}, "did_first");

   auto *ifCheckBB = llvm::BasicBlock::Create(ctx.llvmCtx, "if.check.scan", ctx.queryFn);
   auto *innerLoopBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.loop.scan", ctx.queryFn);
   auto *filterMatchBB = llvm::BasicBlock::Create(ctx.llvmCtx, "filter.match", ctx.queryFn);
   auto *innerLatchBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.latch.scan", ctx.queryFn);
   auto *nextPageBB = llvm::BasicBlock::Create(ctx.llvmCtx, "next.page.scan", ctx.queryFn);

   B.CreateBr(ifCheckBB);

   B.SetInsertPoint(ifCheckBB);
   auto *initPos = B.CreateCall(ctx.fn_getPosAggregatedFactSegment, {scan}, "init_pos");
   auto *initPosLimit = B.CreateCall(ctx.fn_getPosLimitAggregatedFactSegment, {scan}, "init_pos_limit");
   B.CreateCondBr(didFirst, innerLoopBB, ctx.exitBB);

   B.SetInsertPoint(innerLoopBB);
   auto *posPtr = B.CreatePHI(ctx.ptr(), 3, "pos");
   auto *posLimitPtr = B.CreatePHI(ctx.ptr(), 3, "pos_limit");
   posPtr->addIncoming(initPos, ifCheckBB);
   posLimitPtr->addIncoming(initPosLimit, ifCheckBB);

   auto *v2 = B.CreateLoad(ctx.i32(), B.CreateGEP(ctx.i32(), posPtr, B.getInt32(1), "ptr.v2"), "v2");
   B.CreateCondBr(B.CreateICmpEQ(v2, filter2, "filter2_ok"), filterMatchBB, innerLatchBB);

   B.SetInsertPoint(filterMatchBB);
   ctx.values[value1] = B.CreateLoad(ctx.i32(), B.CreateGEP(ctx.i32(), posPtr, B.getInt32(0), "ptr.v1"), "v1");
   ctx.tuple_count = B.CreateLoad(ctx.i32(), B.CreateGEP(ctx.i32(), posPtr, B.getInt32(2), "ptr.count"), "count");

   parent->consume(ctx);

   if (!B.GetInsertBlock()->getTerminator())
      B.CreateBr(innerLatchBB);

   B.SetInsertPoint(innerLatchBB);
   auto *nextPos = B.CreateGEP(ctx.i32(), posPtr, B.getInt32(3), "pos.next");
   auto *pageExhausted = B.CreateICmpUGE(nextPos, posLimitPtr, "page_exhausted");
   B.CreateCondBr(pageExhausted, nextPageBB, innerLoopBB);

   posPtr->addIncoming(nextPos, innerLatchBB);
   posLimitPtr->addIncoming(posLimitPtr, innerLatchBB);

   B.SetInsertPoint(nextPageBB);
   auto *hasMore = B.CreateCall(ctx.fn_readNextPageAggregated, {scan}, "has_more");
   auto *newPos = B.CreateCall(ctx.fn_getPosAggregatedFactSegment, {scan}, "pos.new");
   auto *newPosLimit = B.CreateCall(ctx.fn_getPosLimitAggregatedFactSegment, {scan}, "pos_limit.new");
   posPtr->addIncoming(newPos, nextPageBB);
   posLimitPtr->addIncoming(newPosLimit, nextPageBB);

   B.CreateCondBr(hasMore, innerLoopBB, ctx.exitBB);

   B.SetInsertPoint(ctx.exitBB);
   B.CreateCall(ctx.fn_destroyAggregated, {scan});
}

void AggregatedIndexScan::ScanFilter2::consume(IRCompilationContext &ctx) {}
//---------------------------------------------------------------------------
unsigned AggregatedIndexScan::ScanPrefix1::first()
   // Produce the first tuple
{
   observedOutputCardinality=0;
   stop1=value1->value;
   if (!scan.first(facts,stop1,0))
      return false;
   if (scan.getValue1()>stop1)
      return false;
   value2->value=scan.getValue2();

   unsigned count=scan.getCount();
   observedOutputCardinality+=count;
   return count;
}
//---------------------------------------------------------------------------
unsigned AggregatedIndexScan::ScanPrefix1::next()
   // Produce the next tuple
{
   if (!scan.next())
      return false;
   if (scan.getValue1()>stop1)
      return false;
   value2->value=scan.getValue2();

   unsigned count=scan.getCount();
   observedOutputCardinality+=count;
   return count;
}
void AggregatedIndexScan::ScanPrefix1::produce(IRCompilationContext &ctx) {
   auto &B = ctx.B;

   llvm::Value *stop1 = B.getInt32(value1->value);

   auto *facts = B.CreateCall(ctx.fn_getAggregatedFacts,
                              {ctx.dbReference, B.getInt32(ctx.orderEnumValue(order))}, "facts");
   auto *scan = emitAggregatedScanCreate(ctx, this);
   auto *didFirst = B.CreateCall(ctx.fn_aggregatedFirstWithBounds, {scan, facts, stop1, B.getInt32(0)},
                                 "did_first");

   auto *ifCheckBB = llvm::BasicBlock::Create(ctx.llvmCtx, "if.check.scan", ctx.queryFn);
   auto *innerLoopBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.loop.scan", ctx.queryFn);
   auto *ifFalseBB = llvm::BasicBlock::Create(ctx.llvmCtx, "if.false", ctx.queryFn);
   auto *innerLatchBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.latch.scan", ctx.queryFn);
   auto *nextPageBB = llvm::BasicBlock::Create(ctx.llvmCtx, "next.page.scan", ctx.queryFn);

   B.CreateBr(ifCheckBB);

   B.SetInsertPoint(ifCheckBB);
   auto *initPos = B.CreateCall(ctx.fn_getPosAggregatedFactSegment, {scan}, "init_pos");
   auto *initPosLimit = B.CreateCall(ctx.fn_getPosLimitAggregatedFactSegment, {scan}, "init_pos_limit");
   B.CreateCondBr(didFirst, innerLoopBB, ctx.exitBB);

   B.SetInsertPoint(innerLoopBB);
   auto *posPtr = B.CreatePHI(ctx.ptr(), 3, "pos");
   auto *posLimitPtr = B.CreatePHI(ctx.ptr(), 3, "pos_limit");
   posPtr->addIncoming(initPos, ifCheckBB);
   posLimitPtr->addIncoming(initPosLimit, ifCheckBB);

   auto *v1 = B.CreateLoad(ctx.i32(), posPtr, "v1");
   B.CreateCondBr(B.CreateICmpUGT(v1, stop1, "v1_gt_stop1"), ctx.exitBB, ifFalseBB);

   B.SetInsertPoint(ifFalseBB);
   ctx.values[value2] = B.CreateLoad(ctx.i32(), B.CreateGEP(ctx.i32(), posPtr, B.getInt32(1), "ptr.v2"), "v2");
   ctx.tuple_count = B.CreateLoad(ctx.i32(), B.CreateGEP(ctx.i32(), posPtr, B.getInt32(2), "ptr.count"), "count");

   parent->consume(ctx);

   if (!B.GetInsertBlock()->getTerminator())
      B.CreateBr(innerLatchBB);

   B.SetInsertPoint(innerLatchBB);
   auto *nextPos = B.CreateGEP(ctx.i32(), posPtr, B.getInt32(3), "pos.next");
   auto *pageExhausted = B.CreateICmpUGE(nextPos, posLimitPtr, "page_exhausted");
   B.CreateCondBr(pageExhausted, nextPageBB, innerLoopBB);

   posPtr->addIncoming(nextPos, innerLatchBB);
   posLimitPtr->addIncoming(posLimitPtr, innerLatchBB);

   B.SetInsertPoint(nextPageBB);
   auto *hasMore = B.CreateCall(ctx.fn_readNextPageAggregated, {scan}, "has_more");
   auto *newPos = B.CreateCall(ctx.fn_getPosAggregatedFactSegment, {scan}, "pos.new");
   auto *newPosLimit = B.CreateCall(ctx.fn_getPosLimitAggregatedFactSegment, {scan}, "pos_limit.new");
   posPtr->addIncoming(newPos, nextPageBB);
   posLimitPtr->addIncoming(newPosLimit, nextPageBB);

   B.CreateCondBr(hasMore, innerLoopBB, ctx.exitBB);

   B.SetInsertPoint(ctx.exitBB);
   B.CreateCall(ctx.fn_destroyAggregated, {scan});
}

void AggregatedIndexScan::ScanPrefix1::consume(IRCompilationContext &ctx) {}
//---------------------------------------------------------------------------
unsigned AggregatedIndexScan::ScanPrefix12::first()
   // Produce the first tuple
{
   observedOutputCardinality=0;
   stop1=value1->value; stop2=value2->value;
   if (!scan.first(facts,stop1,stop2))
      return false;
   if ((scan.getValue1()>stop1)||((scan.getValue1()==stop1)&&(scan.getValue2()>stop2)))
      return false;

   unsigned count=scan.getCount();
   observedOutputCardinality+=count;
   return count;
}
//---------------------------------------------------------------------------
unsigned AggregatedIndexScan::ScanPrefix12::next()
   // Produce the next tuple
{
   if (!scan.next())
      return false;
   if ((scan.getValue1()>stop1)||((scan.getValue1()==stop1)&&(scan.getValue2()>stop2)))
      return false;

   unsigned count=scan.getCount();
   observedOutputCardinality+=count;
   return count;
}
void AggregatedIndexScan::ScanPrefix12::produce(IRCompilationContext &ctx) {
   auto &B = ctx.B;

   llvm::Value *stop1 = B.getInt32(value1->value);
   llvm::Value *stop2 = B.getInt32(value2->value);

   auto *facts = B.CreateCall(ctx.fn_getAggregatedFacts,
                              {ctx.dbReference, B.getInt32(ctx.orderEnumValue(order))}, "facts");
   auto *scan = emitAggregatedScanCreate(ctx, this);
   auto *didFirst = B.CreateCall(ctx.fn_aggregatedFirstWithBounds, {scan, facts, stop1, stop2},
                                 "did_first");

   auto *ifCheckBB = llvm::BasicBlock::Create(ctx.llvmCtx, "if.check.scan", ctx.queryFn);
   auto *innerLoopBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.loop.scan", ctx.queryFn);
   auto *ifFalseBB = llvm::BasicBlock::Create(ctx.llvmCtx, "if.false", ctx.queryFn);
   auto *innerLatchBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.latch.scan", ctx.queryFn);
   auto *nextPageBB = llvm::BasicBlock::Create(ctx.llvmCtx, "next.page.scan", ctx.queryFn);

   B.CreateBr(ifCheckBB);

   B.SetInsertPoint(ifCheckBB);
   auto *initPos = B.CreateCall(ctx.fn_getPosAggregatedFactSegment, {scan}, "init_pos");
   auto *initPosLimit = B.CreateCall(ctx.fn_getPosLimitAggregatedFactSegment, {scan}, "init_pos_limit");
   B.CreateCondBr(didFirst, innerLoopBB, ctx.exitBB);

   B.SetInsertPoint(innerLoopBB);
   auto *posPtr = B.CreatePHI(ctx.ptr(), 3, "pos");
   auto *posLimitPtr = B.CreatePHI(ctx.ptr(), 3, "pos_limit");
   posPtr->addIncoming(initPos, ifCheckBB);
   posLimitPtr->addIncoming(initPosLimit, ifCheckBB);

   // v1>stop1 || (v1==stop1 && v2>stop2)
   auto *v1 = B.CreateLoad(ctx.i32(), posPtr, "v1");
   auto *v2 = B.CreateLoad(ctx.i32(), B.CreateGEP(ctx.i32(), posPtr, B.getInt32(1), "ptr.v2"), "v2");
   llvm::Value *v1GTstop1 = B.CreateICmpUGT(v1, stop1, "v1_gt_stop1");
   llvm::Value *v1EQstop1 = B.CreateICmpEQ(v1, stop1, "v1_eq_stop1");
   llvm::Value *v2GTstop2 = B.CreateICmpUGT(v2, stop2, "v2_gt_stop2");
   llvm::Value *outOfBounds = B.CreateOr(v1GTstop1, B.CreateAnd(v1EQstop1, v2GTstop2), "out_of_bounds");
   B.CreateCondBr(outOfBounds, ctx.exitBB, ifFalseBB);

   B.SetInsertPoint(ifFalseBB);
   ctx.tuple_count = B.CreateLoad(ctx.i32(), B.CreateGEP(ctx.i32(), posPtr, B.getInt32(2), "ptr.count"), "count");

   parent->consume(ctx);

   if (!B.GetInsertBlock()->getTerminator())
      B.CreateBr(innerLatchBB);

   B.SetInsertPoint(innerLatchBB);
   auto *nextPos = B.CreateGEP(ctx.i32(), posPtr, B.getInt32(3), "pos.next");
   auto *pageExhausted = B.CreateICmpUGE(nextPos, posLimitPtr, "page_exhausted");
   B.CreateCondBr(pageExhausted, nextPageBB, innerLoopBB);

   posPtr->addIncoming(nextPos, innerLatchBB);
   posLimitPtr->addIncoming(posLimitPtr, innerLatchBB);

   B.SetInsertPoint(nextPageBB);
   auto *hasMore = B.CreateCall(ctx.fn_readNextPageAggregated, {scan}, "has_more");
   auto *newPos = B.CreateCall(ctx.fn_getPosAggregatedFactSegment, {scan}, "pos.new");
   auto *newPosLimit = B.CreateCall(ctx.fn_getPosLimitAggregatedFactSegment, {scan}, "pos_limit.new");
   posPtr->addIncoming(newPos, nextPageBB);
   posLimitPtr->addIncoming(newPosLimit, nextPageBB);

   B.CreateCondBr(hasMore, innerLoopBB, ctx.exitBB);

   B.SetInsertPoint(ctx.exitBB);
   B.CreateCall(ctx.fn_destroyAggregated, {scan});
}

void AggregatedIndexScan::ScanPrefix12::consume(IRCompilationContext &ctx) {}
//---------------------------------------------------------------------------
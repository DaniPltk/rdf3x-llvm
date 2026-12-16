#include "rts/operator/FullyAggregatedIndexScan.hpp"
#include "cts/codegen/CompiledCursor.hpp"
#include "rts/operator/PlanPrinter.hpp"
#include "rts/runtime/Runtime.hpp"
#include <cassert>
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
/// Bake the operator address in as a constant so the scan can reach our
/// CgHint; the operator tree outlives the generated code. See
/// emitScanCreate in IndexScan.cpp.
static llvm::Value *emitFullyAggregatedScanSelf(IRCompilationContext &ctx,
                                                FullyAggregatedIndexScan *op)
{
   return ctx.B.CreateIntToPtr(
      llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx.llvmCtx),
                             reinterpret_cast<uintptr_t>(op)),
      ctx.ptr(), "scan_self");
}
//---------------------------------------------------------------------------
/// Implementation
class FullyAggregatedIndexScan::Scan : public FullyAggregatedIndexScan {
   public:
   /// Constructor
   Scan(Database& db,Database::DataOrder order,Register* value1,bool bound1,double expectedOutputCardinality) : FullyAggregatedIndexScan(db,order,value1,bound1,expectedOutputCardinality) {}

   /// First tuple
   unsigned first();
   /// Next tuple
   unsigned next();

   void produce(IRCompilationContext& ctx);

   void consume(IRCompilationContext& ctx);
};
//---------------------------------------------------------------------------
/// Implementation
class FullyAggregatedIndexScan::ScanPrefix1 : public FullyAggregatedIndexScan {
   private:
   /// The stop condition
   unsigned stop1;

   public:
   /// Constructor
   ScanPrefix1(Database& db,Database::DataOrder order,Register* value1,bool bound1,double expectedOutputCardinality) : FullyAggregatedIndexScan(db,order,value1,bound1,expectedOutputCardinality) {}

   /// First tuple
   unsigned first();
   /// Next tuple
   unsigned next();

   void produce(IRCompilationContext& ctx);

   void consume(IRCompilationContext& ctx);
};
//---------------------------------------------------------------------------
FullyAggregatedIndexScan::Hint::Hint(FullyAggregatedIndexScan& scan)
   : scan(scan)
   // Constructor
{
}
//---------------------------------------------------------------------------
FullyAggregatedIndexScan::Hint::~Hint()
   // Destructor
{
}
//---------------------------------------------------------------------------
void FullyAggregatedIndexScan::Hint::next(unsigned& value1)
   // Scanning hint
{
   // First value
   if (scan.bound1) {
      unsigned v=scan.value1->value;
      if ((~v)&&(v>value1)) {
         value1=v;
      }
   }
   for (std::vector<Register*>::const_iterator iter=scan.merge1.begin(),limit=scan.merge1.end();iter!=limit;++iter) {
      unsigned v=(*iter)->value;
      if ((~v)&&(v>value1)) {
         value1=v;
      }
   }
   if (scan.value1->domain) {
      unsigned v=scan.value1->domain->nextCandidate(value1);
      if (v>value1) {
         value1=v;
      }
   }
}
//---------------------------------------------------------------------------
FullyAggregatedIndexScan::CgHint::CgHint(FullyAggregatedIndexScan& scan)
   : scan(scan),mergeTarget(0)
   // Constructor
{
}
//---------------------------------------------------------------------------
FullyAggregatedIndexScan::CgHint::~CgHint()
   // Destructor
{
}
//---------------------------------------------------------------------------
void FullyAggregatedIndexScan::CgHint::next(unsigned& value1)
   // Scanning hint for generated code: bound value, domain, and a merge join's
   // probe-side skip target. Still no merge-hint *registers* (see the class
   // comment); mergeTarget is written explicitly by the generated code instead,
   // so it is always in sync with the pipeline.
{
   // The skip target applies to the sort key, i.e. the first unbound column
   unsigned skip1=scan.bound1?0:mergeTarget;

   if (scan.bound1) {
      unsigned v=scan.value1->value;
      if ((~v)&&(v>value1)) {
         value1=v;
      }
   }
   if (skip1>value1) {
      value1=skip1;
   }
   if (scan.value1->domain) {
      unsigned v=scan.value1->domain->nextCandidate(value1);
      if (v>value1) {
         value1=v;
      }
   }
}
//---------------------------------------------------------------------------
llvm::Value* FullyAggregatedIndexScan::makeMergeSkipSlot(IRCompilationContext& ctx,Register* key)
   // Codegen: hand out the CgHint's skip slot when `key` is our sort key
{
   if (bound1||(value1!=key))
      return 0;
   return ctx.B.CreateIntToPtr(
      llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx.llvmCtx),
                             reinterpret_cast<uintptr_t>(&cgHint.mergeTarget)),
      ctx.ptr(),"fais_skip_slot");
}
//---------------------------------------------------------------------------
FullyAggregatedIndexScan::FullyAggregatedIndexScan(Database& db,Database::DataOrder order,Register* value1,bool bound1,double expectedOutputCardinality)
   : Operator(expectedOutputCardinality),value1(value1),bound1(bound1),facts(db.getFullyAggregatedFacts(order)),order(order),
     scan(disableSkipping?0:&hint),hint(*this),cgHint(*this)
   // Constructor
{
}
//---------------------------------------------------------------------------
FullyAggregatedIndexScan::~FullyAggregatedIndexScan()
   // Destructor
{
}
//---------------------------------------------------------------------------
void FullyAggregatedIndexScan::print(PlanPrinter& out)
   // Print the operator tree. Debugging only.
{
   const char* scanType="";
   switch (order) {
      case Database::Order_Subject_Predicate_Object: scanType="Subject"; break;
      case Database::Order_Subject_Object_Predicate: scanType="Subject"; break;
      case Database::Order_Object_Predicate_Subject: scanType="Object"; break;
      case Database::Order_Object_Subject_Predicate: scanType="Object"; break;
      case Database::Order_Predicate_Subject_Object: scanType="Predicate"; break;
      case Database::Order_Predicate_Object_Subject: scanType="Predicate"; break;
   }
   out.beginOperator("FullyAggregatedIndexScan",expectedOutputCardinality,observedOutputCardinality);
   out.addArgumentAnnotation(scanType);
   out.addScanAnnotation(value1,bound1);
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
void FullyAggregatedIndexScan::addMergeHint(Register* reg1,Register* reg2)
   // Add a merge join hint
{
   handleHints(reg1,reg2,value1,merge1);
}
//---------------------------------------------------------------------------
void FullyAggregatedIndexScan::getAsyncInputCandidates(Scheduler& /*scheduler*/)
   // Register parts of the tree that can be executed asynchronous
{
}
//---------------------------------------------------------------------------
std::unique_ptr<CursorEmitter> FullyAggregatedIndexScan::makeCursor(IRCompilationContext& ctx,Register* key,const std::vector<Register*>& tail)
   // Codegen: drive this scan as an inlined cursor (cursor-mode MergeJoin)
{
   auto emitter=std::make_unique<ScanCursorEmitter>();
   emitter->columns=1;
   emitter->hasCount=true;
   emitter->regs[0]=value1;
   emitter->bound[0]=bound1;
   emitter->boundVal[0]=bound1?value1->value:0;
   if (!emitter->supports(key,tail))
      return nullptr;

   emitter->fnGetFacts=ctx.fn_getFullyAggregatedFacts;
   emitter->orderVal=IRCompilationContext::orderEnumValue(order);
   emitter->fnCreateHinted=ctx.declare("rdf3x_hinted_fully_aggregated_scan_create",ctx.ptr(),{ctx.ptr()});
   emitter->fnDestroyHinted=ctx.declare("rdf3x_hinted_fully_aggregated_scan_destroy",ctx.voidT(),{ctx.ptr()});
   emitter->fnHintedScan=ctx.declare("rdf3x_hinted_fully_aggregated_scan_scan",ctx.ptr(),{ctx.ptr()});
   emitter->fnHintedTargets=ctx.declare("rdf3x_hinted_fully_aggregated_scan_targets",ctx.ptr(),{ctx.ptr()});
   emitter->fnFirstWithBounds=ctx.fn_fullyAggregatedFirstWithBounds;
   emitter->fnReadNextPage=ctx.fn_readNextPageFullyAggregated;
   emitter->fnGetPos=ctx.fn_getPosFullyAggregatedFactSegment;
   emitter->fnGetPosLimit=ctx.fn_getPosLimitFullyAggregatedFactSegment;
   return emitter;
}
//---------------------------------------------------------------------------
FullyAggregatedIndexScan* FullyAggregatedIndexScan::create(Database& db,Database::DataOrder order,Register* subject,bool subjectBound,Register* predicate,bool predicateBound,Register* object,bool objectBound,double expectedOutputCardinality)
   // Constructor
{
   // Setup the slot bindings
   Register* value1=0;
   bool bound1=false;
   switch (order) {
      case Database::Order_Subject_Predicate_Object:
         value1=subject;
         bound1=subjectBound;
         assert(!predicate);
         assert(!object);
         break;
      case Database::Order_Subject_Object_Predicate:
         value1=subject;
         bound1=subjectBound;
         assert(!object);
         assert(!predicate);
         break;
      case Database::Order_Object_Predicate_Subject:
         value1=object;
         bound1=objectBound;
         assert(!predicate);
         assert(!subject);
         break;
      case Database::Order_Object_Subject_Predicate:
         value1=object;
         bound1=objectBound;
         assert(!subject);
         assert(!predicate);
         break;
      case Database::Order_Predicate_Subject_Object:
         value1=predicate;
         bound1=predicateBound;
         assert(!subject);
         assert(!object);
         break;
      case Database::Order_Predicate_Object_Subject:
         value1=predicate;
         bound1=predicateBound;
         assert(!object);
         assert(!subject);
         break;
   }

   // Construct the proper operator
   FullyAggregatedIndexScan* result;
   if (!bound1) {
      result=new Scan(db,order,value1,bound1,expectedOutputCardinality);
   } else {
      result=new ScanPrefix1(db,order,value1,bound1,expectedOutputCardinality);
   }

   return result;
}
//---------------------------------------------------------------------------
unsigned FullyAggregatedIndexScan::Scan::first()
   // Produce the first tuple
{
   observedOutputCardinality=0;
   if (!scan.first(facts))
      return false;
   value1->value=scan.getValue1();

   unsigned count=scan.getCount();
   observedOutputCardinality+=count;
   return count;
}
//---------------------------------------------------------------------------
unsigned FullyAggregatedIndexScan::Scan::next()
   // Produce the next tuple
{
   if (!scan.next())
      return false;
   value1->value=scan.getValue1();

   unsigned count=scan.getCount();
   observedOutputCardinality+=count;
   return count;
}
void FullyAggregatedIndexScan::Scan::produce(IRCompilationContext &ctx) {
   auto &B = ctx.B;

   // getFacts
   auto *facts = B.CreateCall(ctx.fn_getFullyAggregatedFacts,
                              {ctx.dbReference, B.getInt32(ctx.orderEnumValue(order))}, "facts");

   // FactsSegment::Scan* scan = rdf3x_scan_create()
   auto *scan = B.CreateCall(ctx.fn_createFullyAggregated_hinted,
                             {emitFullyAggregatedScanSelf(ctx, this)}, "scan");

   // if (scan->first(facts))
   auto *didFirst = B.CreateCall(ctx.fn_fullyAggregatedFirst, {scan, facts}, "did_first");

   auto *ifCheckBB = llvm::BasicBlock::Create(ctx.llvmCtx, "if.check.scan", ctx.queryFn);
   auto *innerLoopBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.loop.scan", ctx.queryFn);
   auto *innerLatchBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.latch.scan", ctx.queryFn);
   auto *nextPageBB = llvm::BasicBlock::Create(ctx.llvmCtx, "next.page.scan", ctx.queryFn);

   B.CreateBr(ifCheckBB);

   // --- if (didFirst): get initial pos/posLimit BEFORE branching ---
   B.SetInsertPoint(ifCheckBB);
   auto *initPos = B.CreateCall(ctx.fn_getPosFullyAggregatedFactSegment, {scan}, "init_pos");
   auto *initPosLimit = B.CreateCall(ctx.fn_getPosLimitFullyAggregatedFactSegment, {scan}, "init_pos_limit");
   B.CreateCondBr(didFirst, innerLoopBB, ctx.exitBB);

   // --- inner loop header ---
   B.SetInsertPoint(innerLoopBB);
   auto *posPtr = B.CreatePHI(ctx.ptr(), 3, "pos");
   auto *posLimitPtr = B.CreatePHI(ctx.ptr(), 3, "pos_limit");

   // incoming from ifCheckBB (first iteration)
   posPtr->addIncoming(initPos, ifCheckBB);
   posLimitPtr->addIncoming(initPosLimit, ifCheckBB);

   // --- load values directly from pos ---
   ctx.values[value1] = B.CreateLoad(ctx.i32(), posPtr, "v1");
   ctx.tuple_count = B.CreateLoad(ctx.i32(),
                                  B.CreateGEP(ctx.i32(), posPtr, B.getInt32(1), "ptr.count"), "count");

   parent->consume(ctx);

   if (!B.GetInsertBlock()->getTerminator())
      B.CreateBr(innerLatchBB);

   // --- inner latch: advance by 3 i32s (= sizeof(Triple) = 12 bytes) ---
   B.SetInsertPoint(innerLatchBB);
   auto *nextPos = B.CreateGEP(ctx.i32(), posPtr, B.getInt32(2), "pos.next");
   auto *pageExhausted = B.CreateICmpUGE(nextPos, posLimitPtr, "page_exhausted");
   B.CreateCondBr(pageExhausted, nextPageBB, innerLoopBB);

   // incoming from innerLatchBB (normal increment, posLimit unchanged)
   posPtr->addIncoming(nextPos, innerLatchBB);
   posLimitPtr->addIncoming(posLimitPtr, innerLatchBB);

   // --- next page: reload pos/posLimit after page flip ---
   B.SetInsertPoint(nextPageBB);
   auto *hasMore = B.CreateCall(ctx.fn_readNextPageFullyAggregated, {scan}, "has_more");
   auto *newPos = B.CreateCall(ctx.fn_getPosFullyAggregatedFactSegment, {scan}, "pos.new");
   auto *newPosLimit = B.CreateCall(ctx.fn_getPosLimitFullyAggregatedFactSegment, {scan}, "pos_limit.new");

   // incoming from nextPageBB (after page flip)
   posPtr->addIncoming(newPos, nextPageBB);
   posLimitPtr->addIncoming(newPosLimit, nextPageBB);

   B.CreateCondBr(hasMore, innerLoopBB, ctx.exitBB);

   // --- exit ---
   B.SetInsertPoint(ctx.exitBB);
   B.CreateCall(ctx.fn_destroyFullyAggregated, {scan});
}

void FullyAggregatedIndexScan::Scan::consume(IRCompilationContext &ctx) {}
//---------------------------------------------------------------------------
unsigned FullyAggregatedIndexScan::ScanPrefix1::first()
   // Produce the first tuple
{
   observedOutputCardinality=0;

   stop1=value1->value;
   if (!scan.first(facts,stop1))
      return false;
   if (scan.getValue1()>stop1)
      return false;

   unsigned count=scan.getCount();
   observedOutputCardinality+=count;
   return count;
}
//---------------------------------------------------------------------------
unsigned FullyAggregatedIndexScan::ScanPrefix1::next()
   // Produce the next tuple
{
   if (!scan.next())
      return false;
   if (scan.getValue1()>stop1)
      return false;

   unsigned count=scan.getCount();
   observedOutputCardinality+=count;
   return count;
}
//---------------------------------------------------------------------------
void FullyAggregatedIndexScan::ScanPrefix1::produce(IRCompilationContext &ctx) {
   auto &B = ctx.B;

   llvm::Value* stop1 = B.getInt32(value1->value);

   // getFacts
   auto *facts = B.CreateCall(ctx.fn_getFullyAggregatedFacts,
                              {ctx.dbReference, B.getInt32(ctx.orderEnumValue(order))}, "facts");

   // FactsSegment::Scan* scan = rdf3x_scan_create()
   auto *scan = B.CreateCall(ctx.fn_createFullyAggregated_hinted,
                             {emitFullyAggregatedScanSelf(ctx, this)}, "scan");

   // if (scan->first(facts))
   auto *didFirst = B.CreateCall(ctx.fn_fullyAggregatedFirstWithBounds, {scan, facts, stop1}, "did_first");

   auto *ifCheckBB = llvm::BasicBlock::Create(ctx.llvmCtx, "if.check.scan", ctx.queryFn);
   auto *innerLoopBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.loop.scan", ctx.queryFn);
   auto *ifFalse = llvm::BasicBlock::Create(ctx.llvmCtx, "if.false", ctx.queryFn);
   auto *innerLatchBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.latch.scan", ctx.queryFn);
   auto *nextPageBB = llvm::BasicBlock::Create(ctx.llvmCtx, "next.page.scan", ctx.queryFn);

   B.CreateBr(ifCheckBB);

   // --- if (didFirst): get initial pos/posLimit BEFORE branching ---
   B.SetInsertPoint(ifCheckBB);
   auto *initPos = B.CreateCall(ctx.fn_getPosFullyAggregatedFactSegment, {scan}, "init_pos");
   auto *initPosLimit = B.CreateCall(ctx.fn_getPosLimitFullyAggregatedFactSegment, {scan}, "init_pos_limit");
   B.CreateCondBr(didFirst, innerLoopBB, ctx.exitBB);

   // --- inner loop header ---
   B.SetInsertPoint(innerLoopBB);
   auto *posPtr = B.CreatePHI(ctx.ptr(), 3, "pos");
   auto *posLimitPtr = B.CreatePHI(ctx.ptr(), 3, "pos_limit");

   // incoming from ifCheckBB (first iteration)
   posPtr->addIncoming(initPos, ifCheckBB);
   posLimitPtr->addIncoming(initPosLimit, ifCheckBB);

   B.CreateCondBr(B.CreateICmpUGT(B.CreateLoad(ctx.i32(), posPtr), stop1, "v1_gt_stop1"), ctx.exitBB, ifFalse);

   B.SetInsertPoint(ifFalse);
   // --- load values directly from pos ---
   ctx.values[value1] = B.CreateLoad(ctx.i32(), posPtr, "v1");
   ctx.tuple_count = B.CreateLoad(ctx.i32(),
                                  B.CreateGEP(ctx.i32(), posPtr, B.getInt32(1), "ptr.count"), "count");

   parent->consume(ctx);

   if (!B.GetInsertBlock()->getTerminator())
      B.CreateBr(innerLatchBB);

   // --- inner latch: advance by 3 i32s (= sizeof(Triple) = 12 bytes) ---
   B.SetInsertPoint(innerLatchBB);
   auto *nextPos = B.CreateGEP(ctx.i32(), posPtr, B.getInt32(2), "pos.next");
   auto *pageExhausted = B.CreateICmpUGE(nextPos, posLimitPtr, "page_exhausted");
   B.CreateCondBr(pageExhausted, nextPageBB, innerLoopBB);

   // incoming from innerLatchBB (normal increment, posLimit unchanged)
   posPtr->addIncoming(nextPos, innerLatchBB);
   posLimitPtr->addIncoming(posLimitPtr, innerLatchBB);

   // --- next page: reload pos/posLimit after page flip ---
   B.SetInsertPoint(nextPageBB);
   auto *hasMore = B.CreateCall(ctx.fn_readNextPageFullyAggregated, {scan}, "has_more");
   auto *newPos = B.CreateCall(ctx.fn_getPosFullyAggregatedFactSegment, {scan}, "pos.new");
   auto *newPosLimit = B.CreateCall(ctx.fn_getPosLimitFullyAggregatedFactSegment, {scan}, "pos_limit.new");

   // incoming from nextPageBB (after page flip)
   posPtr->addIncoming(newPos, nextPageBB);
   posLimitPtr->addIncoming(newPosLimit, nextPageBB);

   B.CreateCondBr(hasMore, innerLoopBB, ctx.exitBB);

   // --- exit ---
   B.SetInsertPoint(ctx.exitBB);
   B.CreateCall(ctx.fn_destroyFullyAggregated, {scan});
}

void FullyAggregatedIndexScan::ScanPrefix1::consume(IRCompilationContext &ctx) {}
//---------------------------------------------------------------------------
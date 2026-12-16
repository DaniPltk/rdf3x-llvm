#include "rts/operator/Sort.hpp"
#include "infra/util/Type.hpp"
#include "rts/database/Database.hpp"
#include "rts/operator/PlanPrinter.hpp"
#include "rts/runtime/Runtime.hpp"
#include "rts/segment/DictionarySegment.hpp"
#include "cts/codegen/PipelineScope.hpp"
#include <algorithm>
//---------------------------------------------------------------------------
// RDF-3X
// (c) 2009 Thomas Neumann. Web site: http://www.mpi-inf.mpg.de/~neumann/rdf3x
//
// This work is licensed under the Creative Commons
// Attribution-Noncommercial-Share Alike 3.0 Unported License. To view a copy
// of this license, visit http://creativecommons.org/licenses/by-nc-sa/3.0/
// or send a letter to Creative Commons, 171 Second Street, Suite 300,
// San Francisco, California, 94105, USA.
//---------------------------------------------------------------------------
using namespace std;
//---------------------------------------------------------------------------
/// Comparator
class Sort::Sorter
{
   private:
   /// The dictionary
   DictionarySegment& dict;
   /// The sort order
   const vector<Order>& order;

   public:
   /// Constructor
   Sorter(DictionarySegment& dict,const vector<Order>& order) : dict(dict),order(order) {}

   /// Compare
   bool operator()(const Tuple* a,const Tuple* b);
};
//---------------------------------------------------------------------------
bool Sort::Sorter::operator()(const Tuple* a,const Tuple* b)
   // Compare
{
   for (vector<Order>::const_iterator iter=order.begin(),limit=order.end();iter!=limit;++iter) {
      unsigned slot=(*iter).slot;
      if (~slot) {
         // Access values
         unsigned v1,v2;
         if ((*iter).descending) {
            v1=b->values[slot];
            v2=a->values[slot];
         } else {
            v1=a->values[slot];
            v2=b->values[slot];
         }

         // Equal?
         if (v1==v2) continue;

         // Null values
         if (!~v1) return true;
         if (!~v2) return false;

         // Load the strings
         const char* start1,*stop1,*start2,*stop2;
         Type::ID type1,type2; unsigned subType1,subType2;
         if (!dict.lookupById(v1,start1,stop1,type1,subType1)) continue;
         if (!dict.lookupById(v2,start2,stop2,type2,subType2)) continue;

         // Compare
         if (type1<type2) return true;
         if (type1>type2) return false;
         if (Type::hasSubType(type1)) {
            if (subType1<subType2) return true;
            if (subType1>subType2) return false;
         }
         int c=memcmp(start1,start2,min(stop1-start1,stop2-start2));
         if (c<0) return true;
         if (c>0) return false;
         if ((stop1-start1)<(stop2-start2)) return true;
         if ((stop1-start1)>(stop2-start2)) return false;

         // Tie breaker. Should not be necessary...
         if (v1<v2) return true;
         if (v1>v2) return false;
      } else {
         // Sort by count
         if ((*iter).descending) {
            if (a->count>b->count) return true;
            if (a->count<b->count) return false;
         } else {
            if (a->count<b->count) return true;
            if (a->count>b->count) return false;
         }
      }
   }
   return false;
}
//---------------------------------------------------------------------------
Sort::Sort(Database& db,Operator* input,const vector<Register*>& values,const vector<pair<Register*,bool> >& registerOrder,double expectedOutputCardinality)
   : Operator(expectedOutputCardinality),values(values),input(input),tuplesPool(values.size()*sizeof(unsigned)),dict(db.getDictionary())
   // Constructor
{
   for (vector<pair<Register*,bool> >::const_iterator iter=registerOrder.begin(),limit=registerOrder.end();iter!=limit;++iter) {
      if (!(*iter).first) {
         Order o; o.slot=~0u; o.descending=(*iter).second;
         order.push_back(o);
      } else {
         unsigned slot=~0u;
         for (unsigned index=0;index<values.size();index++)
            if ((*iter).first==values[index]) {
               slot=index;
               break;
            }
         if (~slot) {
            Order o; o.slot=slot; o.descending=(*iter).second;
            order.push_back(o);
         }
      }
   }
}
//---------------------------------------------------------------------------
Sort::~Sort()
   // Destructor
{
   delete input;
}
//---------------------------------------------------------------------------
void Sort::sortBuffer()
   // Sort the materialized codegen buffer in place
{
   // The buffer layout per tuple ([count, values...]) matches Tuple exactly,
   // so we can reuse the interpreted comparator over flat-buffer offsets.
   const unsigned stride=1+values.size();
   const unsigned n=stride?buffer.size()/stride:0;

   std::vector<Tuple*> ptrs;
   ptrs.reserve(n);
   for (unsigned i=0;i<n;i++)
      ptrs.push_back(reinterpret_cast<Tuple*>(&buffer[i*stride]));

   Sorter sorter(dict,order);
   sort(ptrs.begin(),ptrs.end(),sorter);

   // Materialize the sorted order into a fresh buffer
   std::vector<unsigned> sorted;
   sorted.reserve(buffer.size());
   for (vector<Tuple*>::const_iterator iter=ptrs.begin(),limit=ptrs.end();iter!=limit;++iter) {
      sorted.push_back((*iter)->count);
      for (unsigned index=0,vlimit=values.size();index<vlimit;index++)
         sorted.push_back((*iter)->values[index]);
   }
   buffer.swap(sorted);
}
//---------------------------------------------------------------------------
unsigned Sort::first()
   // Produce the first tuple
{
   observedOutputCardinality=0;

   // Collect the input
   tuples.clear();
   tuplesPool.freeAll();
   for (unsigned count=input->first();count;count=input->next()) {
      Tuple* t=tuplesPool.alloc();
      t->count=count;
      for (unsigned index=0,limit=values.size();index<limit;index++)
         t->values[index]=values[index]->value;
      tuples.push_back(t);
   }

   // Sort it
   Sorter sorter(dict,order);
   sort(tuples.begin(),tuples.end(),sorter);

   // Return the first one
   tuplesIter=tuples.begin();
   return next();
}
//---------------------------------------------------------------------------
unsigned Sort::next()
   // Produce the next tuple
{
   // End of input
   if (tuplesIter==tuples.end())
      return 0;

   // Produce the next tuple
   const Tuple& t=**tuplesIter;
   for (unsigned index=0,limit=values.size();index<limit;index++)
      values[index]->value=t.values[index];
   unsigned count=t.count;
   ++tuplesIter;

   observedOutputCardinality+=count;
   return count;
}
//---------------------------------------------------------------------------
void Sort::print(PlanPrinter& out)
   // Print the operator tree. Debugging only.
{
   out.beginOperator("Sort",expectedOutputCardinality,observedOutputCardinality);
   string o="[";
   for (unsigned index=0,limit=order.size();index<limit;index++) {
      if (index) o+=" ";
      if (~order[index].slot)
         o+=out.formatRegister(values[order[index].slot]); else
         o+="count";
      if (order[index].descending)
         o+=" desc";
   }
   o+="]";
   out.addGenericAnnotation(o);
   out.addMaterializationAnnotation(values);
   input->print(out);
   out.endOperator();
}
//---------------------------------------------------------------------------
void Sort::addMergeHint(Register* /*reg1*/,Register* /*reg2*/)
   // Add a merge join hint
{
   // Do not propagate as we break the pipeline
}
//---------------------------------------------------------------------------
void Sort::getAsyncInputCandidates(Scheduler& scheduler)
   // Register parts of the tree that can be executed asynchronous
{
   input->getAsyncInputCandidates(scheduler);
}
//---------------------------------------------------------------------------
void Sort::produce(IRCompilationContext &ctx) {
   auto &B = ctx.B;

   auto *i64Ty = llvm::Type::getInt64Ty(ctx.llvmCtx);
   selfPtr = B.CreateIntToPtr(
       llvm::ConstantInt::get(i64Ty, reinterpret_cast<uintptr_t>(this)),
       ctx.ptr(), "sort_self");

   // Entry-block allocas: mem2reg promotes them later.
   scratchTy = llvm::ArrayType::get(ctx.i32(), values.size());
   scratch = ctx.allocaInEntry(scratchTy, "sort_scratch");
   cursor = ctx.allocaInEntry(ctx.i32(), "sort_i");

   B.CreateCall(ctx.fnSortClear, {selfPtr});

   // --- Pipeline 1: materialize the input ---
   {
      PipelineScope buildPipe(ctx, ctx.fresh({"sort_build_done"})[0]);
      input->produce(ctx);

      B.SetInsertPoint(buildPipe.doneBB);
   } // ctx.exitBB restored

   // Everything bound during pipeline 1 is dead SSA from here on.
   ctx.values.clear();
   ctx.tuple_count = nullptr;

   // Sort the materialized buffer in place; the data pointer is stable after.
   B.CreateCall(ctx.fnSortRun, {selfPtr});
   base = B.CreateCall(ctx.fnSortBase, {selfPtr}, "sort_base");
   size = B.CreateCall(ctx.fnSortSize, {selfPtr}, "sort_size");

   // --- Pipeline 2: stream the sorted tuples to the parent ---
   const unsigned stride = 1 + values.size();
   auto L= ctx.fresh({"sort_head", "sort_body", "sort_latch", "sort_done"});
   auto *fn= ctx.queryFn;
   auto *head = llvm::BasicBlock::Create(ctx.llvmCtx, L[0], fn);
   auto *body = llvm::BasicBlock::Create(ctx.llvmCtx, L[1], fn);
   auto *latch= llvm::BasicBlock::Create(ctx.llvmCtx, L[2], fn);
   auto *done = llvm::BasicBlock::Create(ctx.llvmCtx, L[3], fn);

   B.CreateStore(B.getInt32(0), cursor);
   B.CreateBr(head);

   B.SetInsertPoint(head);
   auto *i = B.CreateLoad(ctx.i32(), cursor, "i");
   B.CreateCondBr(B.CreateICmpULT(i, size), body, done);

   B.SetInsertPoint(body);
   auto *tupleBase = B.CreateMul(i, B.getInt32(stride));
   ctx.tuple_count = B.CreateLoad(ctx.i32(),
       B.CreateInBoundsGEP(ctx.i32(), base, tupleBase), "sort_count");
   for (unsigned j = 0, n = values.size(); j < n; j++) {
      auto *off = B.CreateAdd(tupleBase, B.getInt32(1 + j));
      ctx.values[values[j]] = B.CreateLoad(
          ctx.i32(), B.CreateInBoundsGEP(ctx.i32(), base, off));
   }

   parent->consume(ctx);

   // parent->consume may have moved (or terminated) the insert point.
   if (!B.GetInsertBlock()->getTerminator())
      B.CreateBr(latch);

   B.SetInsertPoint(latch);
   auto *next = B.CreateAdd(B.CreateLoad(ctx.i32(), cursor), B.getInt32(1));
   B.CreateStore(next, cursor);
   B.CreateBr(head);

   B.SetInsertPoint(done);
   B.CreateBr(ctx.exitBB);
}

void Sort::consume(IRCompilationContext &ctx) {
   // Build side: append (count, values...) to the buffer.
   auto &B = ctx.B;

   for (unsigned i = 0, n = values.size(); i < n; i++) {
      auto *gep = B.CreateConstInBoundsGEP2_32(scratchTy, scratch, 0, i);
      B.CreateStore(ctx.values[values[i]], gep);
   }
   auto *valuesPtr = B.CreateConstInBoundsGEP2_32(scratchTy, scratch, 0, 0);

   llvm::Value *count = ctx.tuple_count ? ctx.tuple_count : B.getInt32(1);
   B.CreateCall(ctx.fnSortAppend, {selfPtr, count, valuesPtr});
}
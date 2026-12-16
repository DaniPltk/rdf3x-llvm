#include "rts/operator/HashGroupify.hpp"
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
/// Helper
class HashGroupify::Rehasher {
   private:
   /// The hash table
   std::vector<Group*>& hashTable;

   public:
   /// Constructor
   Rehasher(std::vector<Group*>& hashTable) : hashTable(hashTable) {}

   /// Rehash
   void operator()(Group* g) {
      Group*& slot=hashTable[g->hash&(hashTable.size()-1)];
      g->next=slot;
      slot=g;
   }
};
//---------------------------------------------------------------------------
/// Helper
class HashGroupify::Chainer {
   private:
   /// The chain
   Group* head,*tail;

   public:
   /// Constructor
   Chainer() : head(0),tail(0) {}

   /// Get the head
   Group* getHead() const { return head; }

   /// Rehash
   void operator()(Group* g) {
      if (tail)
         tail->next=g; else
         head=g;
      g->next=0;
      tail=g;
   }
};
//---------------------------------------------------------------------------
HashGroupify::HashGroupify(Operator* input,const std::vector<Register*>& values,double expectedOutputCardinality)
   : Operator(expectedOutputCardinality),values(values),input(input),groups(0),groupsPool(values.size()*sizeof(unsigned))
   // Constructor
{
}
//---------------------------------------------------------------------------
HashGroupify::~HashGroupify()
   // Destructor
{
   delete input;
}
//---------------------------------------------------------------------------
static inline unsigned groupHash(unsigned hash,unsigned value)
   // Fold one aggregation value into the hash
   //
   // The previous rotate-xor (`(hash<<15|hash>>17)^value`) lost the leading
   // values for the slot index: with two columns it is rot15(v0)^v1, and
   // dictionary ids are small, so every bit of v0 lands above bit 15 while the
   // slot is picked from the low bits. Measured on yago-a3: 57,589 groups
   // reached only 4,578 of 131,072 slots (3.5%), giving chains of 73 where the
   // load factor was 0.44.
{
   return (hash^value)*2654435761u;
}
//---------------------------------------------------------------------------
static inline unsigned groupHashFinal(unsigned hash)
   // Mix the high bits down, since the slot index uses the low ones
{
   return hash^(hash>>16);
}
//---------------------------------------------------------------------------
unsigned HashGroupify::first()
   // Produce the first tuple
{
   observedOutputCardinality=0;

   // Aggregate the input
   std::vector<Group*> hashTable;
   unsigned hashTableSize=64,load=0,maxLoad=static_cast<unsigned>(0.8*hashTableSize);
   hashTable.resize(hashTableSize);
   groupsPool.freeAll();

   for (unsigned count=input->first();count;count=input->next()) {
      // Hash the aggregation values
      unsigned hash=0;
      for (std::vector<Register*>::const_iterator iter=values.begin(),limit=values.end();iter!=limit;++iter)
         hash=groupHash(hash,(*iter)->value);
      hash=groupHashFinal(hash);

      // Scan the hash table for existing values
      Group*& slot=hashTable[hash&(hashTableSize-1)];
      bool match=false;
      for (Group* iter=slot;iter;iter=iter->next) {
         // The stored hash was never consulted here, so every chain member
         // paid a full value-array comparison. One integer test rejects the
         // ones that cannot match.
         if (iter->hash!=hash)
            continue;
         match=true;
         for (unsigned index=0,limit=values.size();index<limit;index++)
            if (iter->values[index]!=values[index]->value)
               { match=false; break; }
         if (match) {
            iter->count+=count;
            break;
         }
      }
      if (match) continue;

      // Create a new group
      Group* g=groupsPool.alloc();
      g->next=slot;
      g->hash=hash;
      g->count=count;
      for (unsigned index=0,limit=values.size();index<limit;index++)
         g->values[index]=values[index]->value;
      slot=g;

      // Rehash if necessary
      if ((++load)>=maxLoad) {
         hashTable.clear();
         hashTableSize*=2;
         maxLoad=static_cast<unsigned>(0.8*hashTableSize);
         hashTable.resize(hashTableSize);
         Rehasher rehasher(hashTable);
         groupsPool.enumAll(rehasher);
      }
   }

   // Form a chain out of the groups
   Chainer chainer;
   groupsPool.enumAll(chainer);

   groups=chainer.getHead();
   groupsIter=groups;

   return next();
}
//---------------------------------------------------------------------------
unsigned HashGroupify::next()
   // Produce the next tuple
{
   // End of input?
   if (!groupsIter)
      return 0;

   // Produce the next group
   for (unsigned index=0,limit=values.size();index<limit;index++)
      values[index]->value=groupsIter->values[index];
   unsigned count=groupsIter->count;
   groupsIter=groupsIter->next;

   observedOutputCardinality+=count;
   return count;
}
//---------------------------------------------------------------------------
void HashGroupify::print(PlanPrinter& out)
   // Print the operator tree. Debugging only.
{
   out.beginOperator("HashGroupify",expectedOutputCardinality,observedOutputCardinality);
   out.addMaterializationAnnotation(values);
   input->print(out);
   out.endOperator();
}
//---------------------------------------------------------------------------
void HashGroupify::addMergeHint(Register* /*reg1*/,Register* /*reg2*/)
   // Add a merge join hint
{
   // Do not propagate as we break the pipeline
}
//---------------------------------------------------------------------------
void HashGroupify::getAsyncInputCandidates(Scheduler& scheduler)
   // Register parts of the tree that can be executed asynchronous
{
   input->getAsyncInputCandidates(scheduler);
}
//---------------------------------------------------------------------------
void HashGroupify::cgClear()
   // Reset the hash table before aggregating
{
   cgHashTableSize=64;
   cgLoad=0;
   cgMaxLoad=static_cast<unsigned>(0.8*cgHashTableSize);
   cgHashTable.clear();
   cgHashTable.resize(cgHashTableSize);
   groupsPool.freeAll();
   groups=0;
}
//---------------------------------------------------------------------------
void HashGroupify::cgAppend(unsigned count,const unsigned* vals)
   // Aggregate one input tuple into the hash table. Mirrors the per-tuple body
   // of first(), so duplicates fold into their count just like the interpreted
   // aggregation.
{
   // Hash the aggregation values
   unsigned hash=0;
   for (unsigned index=0,limit=values.size();index<limit;index++)
      hash=groupHash(hash,vals[index]);
   hash=groupHashFinal(hash);

   // Scan the hash table for an existing group
   Group*& slot=cgHashTable[hash&(cgHashTableSize-1)];
   bool match=false;
   for (Group* iter=slot;iter;iter=iter->next) {
      // See the interpreted path: the stored hash rejects non-matches in one
      // integer test instead of a full value-array comparison.
      if (iter->hash!=hash)
         continue;
      match=true;
      for (unsigned index=0,limit=values.size();index<limit;index++)
         if (iter->values[index]!=vals[index])
            { match=false; break; }
      if (match) {
         iter->count+=count;
         break;
      }
   }
   if (match) return;

   // Create a new group
   Group* g=groupsPool.alloc();
   g->next=slot;
   g->hash=hash;
   g->count=count;
   for (unsigned index=0,limit=values.size();index<limit;index++)
      g->values[index]=vals[index];
   slot=g;

   // Rehash if necessary
   if ((++cgLoad)>=cgMaxLoad) {
      cgHashTable.clear();
      cgHashTableSize*=2;
      cgMaxLoad=static_cast<unsigned>(0.8*cgHashTableSize);
      cgHashTable.resize(cgHashTableSize);
      Rehasher rehasher(cgHashTable);
      groupsPool.enumAll(rehasher);
   }
}
//---------------------------------------------------------------------------
void HashGroupify::cgFinalize()
   // Form a chain out of the groups once the build pipeline is done
{
   Chainer chainer;
   groupsPool.enumAll(chainer);
   groups=chainer.getHead();
}
//---------------------------------------------------------------------------
const void* HashGroupify::cgHead()
   // Head of the group chain (or null)
{
   return groups;
}
//---------------------------------------------------------------------------
const void* HashGroupify::cgGroupNext(const void* g)
   // Next group in the chain
{
   return static_cast<const Group*>(g)->next;
}
//---------------------------------------------------------------------------
unsigned HashGroupify::cgGroupCount(const void* g)
   // Aggregated count of a group
{
   return static_cast<const Group*>(g)->count;
}
//---------------------------------------------------------------------------
const unsigned* HashGroupify::cgGroupValues(const void* g)
   // The grouped values of a group
{
   return static_cast<const Group*>(g)->values;
}
//---------------------------------------------------------------------------
void HashGroupify::produce(IRCompilationContext &ctx) {
   auto &B = ctx.B;

   // this-pointer constant so the runtime helpers can reach our hash table
   auto *i64Ty = llvm::Type::getInt64Ty(ctx.llvmCtx);
   selfPtr = B.CreateIntToPtr(
       llvm::ConstantInt::get(i64Ty, reinterpret_cast<uintptr_t>(this)),
       ctx.ptr(), "groupify_self");

   // Scratch buffer for one tuple's values (mem2reg promotes it later).
   scratchTy = llvm::ArrayType::get(ctx.i32(), values.size());
   scratch   = ctx.allocaInEntry(scratchTy, "groupify_scratch");

   auto *fnClear = ctx.declare("rdf3x_groupify_clear", ctx.voidT(), {ctx.ptr()});
   B.CreateCall(fnClear, {selfPtr});

   // --- Pipeline 1: aggregate the input ---
   {
      PipelineScope buildPipe(ctx, ctx.fresh({"groupify_build_done"})[0]);
      input->produce(ctx);

      B.SetInsertPoint(buildPipe.doneBB);
   } // ctx.exitBB restored

   // Everything bound during pipeline 1 is dead SSA from here on.
   ctx.values.clear();
   ctx.tuple_count = nullptr;

   // Form the group chain; the head pointer is stable afterwards.
   auto *fnRun = ctx.declare("rdf3x_groupify_run", ctx.voidT(), {ctx.ptr()});
   B.CreateCall(fnRun, {selfPtr});

   // --- Pipeline 2: stream the aggregated groups to the parent ---
   auto *fnHead   = ctx.declare("rdf3x_groupify_head", ctx.ptr(), {ctx.ptr()});
   auto *fnNext   = ctx.declare("rdf3x_groupify_group_next", ctx.ptr(), {ctx.ptr()});
   auto *fnCount  = ctx.declare("rdf3x_groupify_group_count", ctx.i32(), {ctx.ptr()});
   auto *fnValues = ctx.declare("rdf3x_groupify_group_values", ctx.ptr(), {ctx.ptr()});

   auto *fn = ctx.queryFn;
   auto L = ctx.fresh({"groupify_head", "groupify_body", "groupify_latch", "groupify_done"});
   auto *head  = llvm::BasicBlock::Create(ctx.llvmCtx, L[0], fn);
   auto *body  = llvm::BasicBlock::Create(ctx.llvmCtx, L[1], fn);
   auto *latch = llvm::BasicBlock::Create(ctx.llvmCtx, L[2], fn);
   auto *done  = llvm::BasicBlock::Create(ctx.llvmCtx, L[3], fn);

   // Persistent cursor over the group chain (survives parent->consume, which
   // may split the current block).
   auto *cursor = ctx.allocaInEntry(ctx.ptr(), "groupify_g");
   B.CreateStore(B.CreateCall(fnHead, {selfPtr}), cursor);
   B.CreateBr(head);

   auto *nullPtr = llvm::ConstantPointerNull::get(llvm::cast<llvm::PointerType>(ctx.ptr()));

   B.SetInsertPoint(head);
   auto *g = B.CreateLoad(ctx.ptr(), cursor, "groupify_g_cur");
   B.CreateCondBr(B.CreateICmpEQ(g, nullPtr), done, body);

   B.SetInsertPoint(body);
   ctx.tuple_count = B.CreateCall(fnCount, {g}, "groupify_count");
   auto *vals = B.CreateCall(fnValues, {g}, "groupify_vals");
   for (unsigned j = 0, n = values.size(); j < n; j++)
      ctx.values[values[j]] = B.CreateLoad(
          ctx.i32(), B.CreateInBoundsGEP(ctx.i32(), vals, B.getInt32(j)));

   parent->consume(ctx);

   // parent->consume may have moved (or terminated) the insert point.
   if (!B.GetInsertBlock()->getTerminator())
      B.CreateBr(latch);

   B.SetInsertPoint(latch);
   auto *g2 = B.CreateLoad(ctx.ptr(), cursor);
   B.CreateStore(B.CreateCall(fnNext, {g2}), cursor);
   B.CreateBr(head);

   B.SetInsertPoint(done);
   B.CreateBr(ctx.exitBB);
}

void HashGroupify::consume(IRCompilationContext &ctx) {
   // Build side: append (values...) with its multiplicity into the hash table.
   auto &B = ctx.B;

   for (unsigned i = 0, n = values.size(); i < n; i++) {
      auto *gep = B.CreateConstInBoundsGEP2_32(scratchTy, scratch, 0, i);
      B.CreateStore(ctx.values[values[i]], gep);
   }
   auto *valuesPtr = B.CreateConstInBoundsGEP2_32(scratchTy, scratch, 0, 0);

   llvm::Value *count = ctx.tuple_count ? ctx.tuple_count : B.getInt32(1);
   auto *fnAppend = ctx.declare("rdf3x_groupify_append", ctx.voidT(),
                                {ctx.ptr(), ctx.i32(), ctx.ptr()});
   B.CreateCall(fnAppend, {selfPtr, count, valuesPtr});
}
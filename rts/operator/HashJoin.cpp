#include "rts/operator/HashJoin.hpp"
#include "rts/operator/HashGroupify.hpp"
#include "rts/operator/ResultsPrinter.hpp"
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
using namespace std;
//---------------------------------------------------------------------------
static inline unsigned hash1(unsigned key,unsigned hashTableSize) { return key&(hashTableSize-1); }
static inline unsigned hash2(unsigned key,unsigned hashTableSize) { return hashTableSize+((key^(key>>3))&(hashTableSize-1)); }
//---------------------------------------------------------------------------
void HashJoin::BuildHashTable::run()
   // Build the hash table
{
   if (done) return; // XXX support repeated executions under nested loop joins etc!

   // Prepare relevant domain informations
   Register* leftValue=join.leftValue;
   vector<Register*> domainRegs;
   if (leftValue->domain)
      domainRegs.push_back(leftValue);
   for (vector<Register*>::const_iterator iter=join.leftTail.begin(),limit=join.leftTail.end();iter!=limit;++iter)
      if ((*iter)->domain)
         domainRegs.push_back(*iter);
   vector<ObservedDomainDescription> observedDomains;
   observedDomains.resize(domainRegs.size());

   // Build the hash table from the left side
   join.aggregationNeeded=join.aggregationObservable();
   unsigned hashTableSize = 1024;
   unsigned tailLength=join.leftTail.size();
   join.hashTable.clear();
   join.hashTable.resize(2*hashTableSize);
   for (unsigned leftCount=join.left->first();leftCount;leftCount=join.left->next()) {
      // Check the domain first
      bool joinCandidate=true;
      for (unsigned index=0,limit=domainRegs.size();index<limit;++index) {
         if (!domainRegs[index]->domain->couldQualify(domainRegs[index]->value)) {
            joinCandidate=false;
            break;
         }
         observedDomains[index].add(domainRegs[index]->value);
      }
      if (!joinCandidate)
         continue;
      // Compute the slots
      unsigned leftKey=leftValue->value;
      unsigned slot1=hash1(leftKey,hashTableSize),slot2=hash2(leftKey,hashTableSize);

      // Scan if the entry already exists
      Entry* e=join.hashTable[slot1];
      if ((!e)||(e->key!=leftKey))
         e=join.hashTable[slot2];
      if (e&&(e->key==leftKey)) {
         unsigned ofs=(e==join.hashTable[slot1])?slot1:slot2;
         bool match=false;
         if (join.aggregationNeeded)
         for (Entry* iter=e;iter;iter=iter->next)
            if (leftKey==iter->key) {
               // Tuple already in the table?
               match=true;
               for (unsigned index2=0;index2<tailLength;index2++)
                  if (join.leftTail[index2]->value!=iter->values[index2]) {
                     match=false;
                     break;
                  }
               // Then aggregate
               if (match) {
                  iter->count+=leftCount;
                  break;
               }
            }
         if (match)
            continue;

         // Append to the current bucket
         e=join.entryPool.alloc();
         e->next=join.hashTable[ofs];
         join.hashTable[ofs]=e;
         e->key=leftKey;
         e->count=leftCount;
         for (unsigned index2=0;index2<tailLength;index2++)
            e->values[index2]=join.leftTail[index2]->value;
         continue;
      }

      // Create a new tuple
      e=join.entryPool.alloc();
      e->next=0;
      e->key=leftKey;
      e->count=leftCount;
      for (unsigned index2=0;index2<tailLength;index2++)
         e->values[index2]=join.leftTail[index2]->value;

      // And insert it
      join.insert(e);
      hashTableSize=join.hashTable.size()/2;
   }

   // Update the domains
   for (unsigned index=0,limit=domainRegs.size();index<limit;++index)
      domainRegs[index]->domain->restrictTo(observedDomains[index]);

   done=true;
}
//---------------------------------------------------------------------------
void HashJoin::ProbePeek::run()
   // Produce the first tuple from the probe side
{
   if (done) return; // XXX support repeated executions under nested loop joins etc!

   count=join.right->first();
   done=true;
}
//---------------------------------------------------------------------------
HashJoin::HashJoin(Operator* left,Register* leftValue,const vector<Register*>& leftTail,Operator* right,Register* rightValue,const vector<Register*>& rightTail,double hashPriority,double probePriority,double expectedOutputCardinality)
   : Operator(expectedOutputCardinality),left(left),right(right),leftValue(leftValue),rightValue(rightValue),
     leftTail(leftTail),rightTail(rightTail),aggregationNeeded(1),entryPool(leftTail.size()*sizeof(unsigned)),
     buildHashTableTask(*this),probePeekTask(*this),hashPriority(hashPriority),probePriority(probePriority)
   // Constructor
{
}
//---------------------------------------------------------------------------
HashJoin::~HashJoin()
   // Destructor
{
   delete left;
   delete right;
}
//---------------------------------------------------------------------------
bool HashJoin::aggregationObservable()
{
   for (Operator* op=getParent();op;op=op->getParent()) {
      if (dynamic_cast<HashGroupify*>(op))
         return false;
      if (ResultsPrinter* printer=dynamic_cast<ResultsPrinter*>(op))
         return printer->getDuplicateHandling()!=ResultsPrinter::ExpandDuplicates;
   }
   return true;
}
//---------------------------------------------------------------------------
void HashJoin::insert(Entry* e)
   // Insert into the hash table
{
   unsigned hashTableSize=hashTable.size()/2;
   // Try to insert
   bool firstTable=true;
   for (unsigned index=0;index<hashTableSize;index++) {
      unsigned slot=firstTable?hash1(e->key,hashTableSize):hash2(e->key,hashTableSize);
      swap(e,hashTable[slot]);
      if (!e)
         return;
      firstTable=!firstTable;
   }

   // No place found, rehash
   vector<Entry*> oldTable;
   oldTable.resize(4*hashTableSize);
   swap(hashTable,oldTable);
   for (vector<Entry*>::const_iterator iter=oldTable.begin(),limit=oldTable.end();iter!=limit;++iter)
      if (*iter)
         insert(*iter);
   insert(e);
}
//---------------------------------------------------------------------------
HashJoin::Entry* HashJoin::lookup(unsigned key)
   // Search an entry in the hash table
{
   unsigned hashTableSize=hashTable.size()/2;
   Entry* e=hashTable[hash1(key,hashTableSize)];
   if (e&&(e->key==key))
      return e;
   e=hashTable[hash2(key,hashTableSize)];
   if (e&&(e->key==key))
      return e;
   return 0;
}
//---------------------------------------------------------------------------
unsigned HashJoin::first()
   // Produce the first tuple
{
   observedOutputCardinality=0;
   // Build the hash table if not already done
   buildHashTableTask.run();

   // Read the first tuple from the right side
   probePeekTask.run();
   if ((rightCount=probePeekTask.count)==0)
      return false;

   // Setup the lookup
   hashTableIter=lookup(rightValue->value);

   return next();
}
//---------------------------------------------------------------------------
unsigned HashJoin::next()
   // Produce the next tuple
{
   // Repeat until a match is found
   while (true) {
      // Still scanning the hash table?
      for (;hashTableIter;hashTableIter=hashTableIter->next) {
         unsigned leftCount=hashTableIter->count;
         leftValue->value=hashTableIter->key;
         for (unsigned index=0,limit=leftTail.size();index<limit;++index)
            leftTail[index]->value=hashTableIter->values[index];
         hashTableIter=hashTableIter->next;

         unsigned count=leftCount*rightCount;
         observedOutputCardinality+=count;
         return count;
      }

      // Read the next tuple from the right
      if ((rightCount=right->next())==0)
         return false;
      hashTableIter=lookup(rightValue->value);
   }
}
//---------------------------------------------------------------------------
void HashJoin::print(PlanPrinter& out)
   // Print the operator tree. Debugging only.
{
   out.beginOperator("HashJoin",expectedOutputCardinality,observedOutputCardinality);
   out.addEqualPredicateAnnotation(leftValue,rightValue);
   out.addMaterializationAnnotation(leftTail);
   out.addMaterializationAnnotation(rightTail);
   left->print(out);
   right->print(out);
   out.endOperator();
}
//---------------------------------------------------------------------------
void HashJoin::addMergeHint(Register* /*reg1*/,Register* /*reg2*/)
   // Add a merge join hint
{
   // Do not propagate as we break the pipeline
}
//---------------------------------------------------------------------------
void HashJoin::getAsyncInputCandidates(Scheduler& scheduler)
   // Register parts of the tree that can be executed asynchronous
{
   unsigned p1=scheduler.getRegisteredPoints();
   left->getAsyncInputCandidates(scheduler);
   scheduler.registerAsyncPoint(buildHashTableTask,0,hashPriority,p1);

   unsigned p2=scheduler.getRegisteredPoints();
   right->getAsyncInputCandidates(scheduler);
   scheduler.registerAsyncPoint(probePeekTask,1,probePriority,p2);
}
//---------------------------------------------------------------------------
void HashJoin::cgBuildClear()
   // Reset the hash table before the build pipeline runs
{
   aggregationNeeded=aggregationObservable();
   hashTable.clear();
   hashTable.resize(2*1024);

   // Same domain preparation as the head of BuildHashTable::run, but recorded
   // as (register,slot) so cgBuildAppend can find each value in its arguments
   // instead of reading Register::value -- generated code keeps tuples in SSA
   // registers and never writes them back.
   cgDomainRegs.clear();
   if (leftValue->domain)
      cgDomainRegs.push_back(std::make_pair(leftValue,-1));
   for (unsigned index=0,limit=leftTail.size();index<limit;index++)
      if (leftTail[index]->domain)
         cgDomainRegs.push_back(std::make_pair(leftTail[index],static_cast<int>(index)));
   cgObservedDomains.clear();
   cgObservedDomains.resize(cgDomainRegs.size());
}
//---------------------------------------------------------------------------
void HashJoin::cgBuildAppend(unsigned count,unsigned key,const unsigned* tail)
   // Insert a single left tuple into the hash table. Mirrors the per-tuple body
   // of BuildHashTable::run, so duplicates are aggregated into their count just
   // like the interpreted build.
{
   // Check the domain first, exactly as the interpreted build does: a tuple
   // outside the potential domain can never join, and the values that do pass
   // are what cgBuildDone() hands to the probe side as a skip filter.
   for (unsigned index=0,limit=cgDomainRegs.size();index<limit;index++) {
      int slot=cgDomainRegs[index].second;
      unsigned value=(slot<0)?key:tail[slot];
      if (!cgDomainRegs[index].first->domain->couldQualify(value))
         return;
      cgObservedDomains[index].add(value);
   }

   unsigned hashTableSize=hashTable.size()/2;
   unsigned tailLength=leftTail.size();
   unsigned slot1=hash1(key,hashTableSize),slot2=hash2(key,hashTableSize);

   // Does the key already exist?
   Entry* e=hashTable[slot1];
   if ((!e)||(e->key!=key))
      e=hashTable[slot2];
   if (e&&(e->key==key)) {
      unsigned ofs=(e==hashTable[slot1])?slot1:slot2;
      // Identical tuple already in the table? Then just aggregate.
      if (aggregationNeeded)
         for (Entry* iter=e;iter;iter=iter->next)
            if (key==iter->key) {
               bool match=true;
               for (unsigned index=0;index<tailLength;index++)
                  if (tail[index]!=iter->values[index]) { match=false; break; }
               if (match) { iter->count+=count; return; }
            }
      // Otherwise append to the bucket
      e=entryPool.alloc();
      e->next=hashTable[ofs];
      hashTable[ofs]=e;
      e->key=key;
      e->count=count;
      for (unsigned index=0;index<tailLength;index++)
         e->values[index]=tail[index];
      return;
   }

   // A brand new key
   e=entryPool.alloc();
   e->next=0;
   e->key=key;
   e->count=count;
   for (unsigned index=0;index<tailLength;index++)
      e->values[index]=tail[index];
   insert(e);
}
//---------------------------------------------------------------------------
void HashJoin::cgBuildDone()
   // Publish the observed domains, mirroring the tail of BuildHashTable::run.
   // Registers of one variable share a single PotentialDomainDescription
   // (CodeGen.cpp assigns one per register class), so this narrows the probe
   // side's registers too -- that is what lets its scan skip pages.
{
   for (unsigned index=0,limit=cgDomainRegs.size();index<limit;index++)
      cgDomainRegs[index].first->domain->restrictTo(cgObservedDomains[index]);
}
//---------------------------------------------------------------------------
const void* HashJoin::cgLookup(unsigned key)
   // Look up the matching bucket chain head for a probe key
{
   return lookup(key);
}
//---------------------------------------------------------------------------
const void* HashJoin::cgEntryNext(const void* e)
   // Next entry in the bucket chain
{
   return static_cast<const Entry*>(e)->next;
}
//---------------------------------------------------------------------------
unsigned HashJoin::cgEntryCount(const void* e)
   // Multiplicity stored in an entry
{
   return static_cast<const Entry*>(e)->count;
}
//---------------------------------------------------------------------------
const unsigned* HashJoin::cgEntryValues(const void* e)
   // The materialized tail values of an entry
{
   return static_cast<const Entry*>(e)->values;
}
//---------------------------------------------------------------------------
void HashJoin::produce(IRCompilationContext &ctx) {
   auto &B = ctx.B;

   // this-pointer constant so the runtime helpers can reach our hash table
   auto *i64Ty = llvm::Type::getInt64Ty(ctx.llvmCtx);
   selfPtr = B.CreateIntToPtr(
       llvm::ConstantInt::get(i64Ty, reinterpret_cast<uintptr_t>(this)),
       ctx.ptr(), "hj_self");

   // Scratch buffer for one tuple's tail (mem2reg promotes it later).
   scratchTy = llvm::ArrayType::get(ctx.i32(), leftTail.size());
   scratch   = ctx.allocaInEntry(scratchTy, "hj_scratch");

   auto *fnClear = ctx.declare("rdf3x_hj_clear", ctx.voidT(), {ctx.ptr()});
   B.CreateCall(fnClear, {selfPtr});

   // --- Pipeline 1: build the hash table from the left side ---
   {
      PipelineScope leftPipe(ctx, ctx.fresh({"hj_build_done"})[0]);
      phase = Build;
      left->produce(ctx);

      B.SetInsertPoint(leftPipe.doneBB);

      // The build is complete, so the observed domains are final. Publishing
      // them here (before pipeline 2 opens its scans) is what gives the probe
      // side something to skip on -- see cgBuildDone().
      auto *fnBuildDone = ctx.declare("rdf3x_hj_build_done", ctx.voidT(), {ctx.ptr()});
      B.CreateCall(fnBuildDone, {selfPtr});
   } // ctx.exitBB restored

   // Everything bound during pipeline 1 is dead SSA from here on.
   ctx.values.clear();
   ctx.tuple_count = nullptr;

   // --- Pipeline 2: stream the right (probe) side ---
   phase = Probe;
   right->produce(ctx);
}

void HashJoin::consume(IRCompilationContext &ctx) {
   if (phase == Build)
      consumeBuild(ctx);
   else
      consumeProbe(ctx);
}
//---------------------------------------------------------------------------
void HashJoin::consumeBuild(IRCompilationContext &ctx)
   // Build side: append (count, key, tail...) into the hash table.
{
   auto &B = ctx.B;

   for (unsigned i = 0, n = leftTail.size(); i < n; i++) {
      auto *gep = B.CreateConstInBoundsGEP2_32(scratchTy, scratch, 0, i);
      B.CreateStore(ctx.values[leftTail[i]], gep);
   }
   auto *tailPtr = B.CreateConstInBoundsGEP2_32(scratchTy, scratch, 0, 0);

   llvm::Value *count = ctx.tuple_count ? ctx.tuple_count : B.getInt32(1);
   auto *fnAppend = ctx.declare("rdf3x_hj_append", ctx.voidT(),
                                {ctx.ptr(), ctx.i32(), ctx.i32(), ctx.ptr()});
   B.CreateCall(fnAppend, {selfPtr, count, ctx.values[leftValue], tailPtr});
}
//---------------------------------------------------------------------------
void HashJoin::consumeProbe(IRCompilationContext &ctx)
   // Probe side: emitted once, but lives INSIDE the right pipeline's loop.
   // For the current right tuple, look up the bucket chain and emit one output
   // per matching left tuple, with the product of the two multiplicities. The
   // chain is homogeneous in key, exactly as the interpreted next() assumes.
{
   auto &B = ctx.B;
   auto *fn = ctx.queryFn;

   auto *fnLookup = ctx.declare("rdf3x_hj_lookup", ctx.ptr(), {ctx.ptr(), ctx.i32()});
   auto *fnNext   = ctx.declare("rdf3x_hj_entry_next", ctx.ptr(), {ctx.ptr()});
   auto *fnCount  = ctx.declare("rdf3x_hj_entry_count", ctx.i32(), {ctx.ptr()});
   auto *fnValues = ctx.declare("rdf3x_hj_entry_values", ctx.ptr(), {ctx.ptr()});

   llvm::Value *rKey   = ctx.values[rightValue];
   llvm::Value *rCount = ctx.tuple_count ? ctx.tuple_count : B.getInt32(1);

   auto L = ctx.fresh({"hj_probe_head", "hj_probe_body", "hj_probe_done"});
   auto *head = llvm::BasicBlock::Create(ctx.llvmCtx, L[0], fn);
   auto *body = llvm::BasicBlock::Create(ctx.llvmCtx, L[1], fn);
   auto *done = llvm::BasicBlock::Create(ctx.llvmCtx, L[2], fn);

   // Persistent cursor over the bucket chain (survives parent->consume, which
   // may split the current block).
   auto *cursor = ctx.allocaInEntry(ctx.ptr(), "hj_entry");
   B.CreateStore(B.CreateCall(fnLookup, {selfPtr, rKey}), cursor);
   B.CreateBr(head);

   auto *nullPtr = llvm::ConstantPointerNull::get(llvm::cast<llvm::PointerType>(ctx.ptr()));

   B.SetInsertPoint(head);
   auto *e = B.CreateLoad(ctx.ptr(), cursor, "hj_e");
   B.CreateCondBr(B.CreateICmpEQ(e, nullPtr), done, body);

   B.SetInsertPoint(body);
   // Rebind the left registers from the entry — pipeline 2 owns them now.
   ctx.values[leftValue] = rKey;                 // keys are equal on a match
   auto *vals = B.CreateCall(fnValues, {e}, "hj_vals");
   for (unsigned j = 0, n = leftTail.size(); j < n; j++)
      ctx.values[leftTail[j]] = B.CreateLoad(
          ctx.i32(), B.CreateInBoundsGEP(ctx.i32(), vals, B.getInt32(j)));

   // Output multiplicity is the product, like count=leftCount*rightCount.
   auto *lCount = B.CreateCall(fnCount, {e}, "hj_lcount");
   ctx.tuple_count = B.CreateMul(lCount, rCount, "hj_count");

   parent->consume(ctx);

   // parent->consume may have moved the insert point — advance from here.
   auto *e2 = B.CreateLoad(ctx.ptr(), cursor);
   B.CreateStore(B.CreateCall(fnNext, {e2}), cursor);
   B.CreateBr(head);

   B.SetInsertPoint(done);
   ctx.tuple_count = rCount;   // hygiene: don't leak our product downstream
}
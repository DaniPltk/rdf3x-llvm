#ifndef H_rts_operator_HashJoin
#define H_rts_operator_HashJoin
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
#include "rts/operator/Operator.hpp"
#include "rts/operator/Scheduler.hpp"
#include "rts/runtime/DomainDescription.hpp"
#include "infra/util/VarPool.hpp"
#include <utility>
#include <vector>
//---------------------------------------------------------------------------
class Register;
//---------------------------------------------------------------------------
/// A memory based hash join
class HashJoin : public Operator
{
   private:
   /// A hash table entry
   struct Entry {
      /// The next entry
      Entry* next;
      /// The key
      unsigned key;
      /// The count
      unsigned count;
      /// Further values
      unsigned values[];
   };
   /// Hash table task
   class BuildHashTable : public Scheduler::AsyncPoint {
      private:
      /// The operator
      HashJoin& join;
      /// Already done?
      bool done;

      public:
      /// Constructor
      BuildHashTable(HashJoin& join) : join(join),done(false) {}
      /// Perform the task
      void run();
   };
   friend class BuildHashTable;
   /// Probe peek task
   class ProbePeek : public Scheduler::AsyncPoint {
      private:
      /// The operator
      HashJoin& join;
      /// The count
      unsigned count;
      /// Already done?
      bool done;

      friend class HashJoin;

      public:
      /// Constructor
      ProbePeek(HashJoin& join) : join(join),count(0),done(false) {}
      /// Perform the task
      void run();
   };
   friend class ProbePeek;

   /// The input
   Operator* left,*right;
   /// The join attributes
   Register* leftValue,*rightValue;
   /// The non-join attributes
   std::vector<Register*> leftTail,rightTail;
   /// The pool of hash entry
   VarPool<Entry> entryPool;
   /// The hash table
   std::vector<Entry*> hashTable;
   /// The current iter
   Entry* hashTableIter;
   /// The tuple count from the right side
   unsigned rightCount;
   /// Task
   BuildHashTable buildHashTableTask;
   /// Task
   ProbePeek probePeekTask;
   /// Task priorities
   double hashPriority,probePriority;

   /// Is build-side duplicate aggregation observable downstream?
   bool aggregationObservable();
   /// Cached answer, computed once per build
   int aggregationNeeded;

   /// Insert into the hash table
   void insert(Entry* e);
   /// Lookup an entry
   inline Entry* lookup(unsigned key);

   /// Codegen: which side is currently being produced
   enum CodegenPhase { Build, Probe };
   CodegenPhase phase;
   /// Codegen: this-pointer constant passed to the runtime helpers
   llvm::Value* selfPtr;
   /// Codegen: entry-block alloca holding the materialized tail of one tuple
   llvm::AllocaInst* scratch;
   /// Codegen: type of the scratch array
   llvm::Type* scratchTy;
   /// Codegen: build side appends into the hash table
   void consumeBuild(IRCompilationContext& ctx);
   /// Codegen: probe side walks the matching bucket chain
   void consumeProbe(IRCompilationContext& ctx);
   /// Codegen: build-side registers carrying a domain description, paired with
   /// where their value arrives in cgBuildAppend (-1 = the key, >=0 = tail slot)
   std::vector<std::pair<Register*,int> > cgDomainRegs;
   /// Codegen: domains observed while the compiled build pipeline runs
   std::vector<ObservedDomainDescription> cgObservedDomains;

   public:
   /// Constructor
   HashJoin(Operator* left,Register* leftValue,const std::vector<Register*>& leftTail,Operator* right,Register* rightValue,const std::vector<Register*>& rightTail,double hashPriority,double probePriority,double expectedOutputCardinality);
   /// Destructor
   ~HashJoin();

   /// Produce the first tuple
   unsigned first();
   /// Produce the next tuple
   unsigned next();

   void produce(IRCompilationContext& ctx);
   void consume(IRCompilationContext& ctx);

   /// Codegen runtime helpers (invoked from the extern "C" wrappers). They
   /// reuse the interpreted hash-table machinery, so Entry stays private.
   /// Reset the hash table before building
   void cgBuildClear();
   /// Insert one left tuple into the hash table
   void cgBuildAppend(unsigned count,unsigned key,const unsigned* tail);
   /// Publish the observed domains once the build pipeline has finished
   void cgBuildDone();
   /// Return the matching bucket chain head (or null) for a probe key
   const void* cgLookup(unsigned key);
   /// Bucket-chain accessors over an opaque Entry pointer
   static const void* cgEntryNext(const void* e);
   static unsigned cgEntryCount(const void* e);
   static const unsigned* cgEntryValues(const void* e);

   /// Print the operator tree. Debugging only.
   void print(PlanPrinter& out);
   /// Add a merge join hint
   void addMergeHint(Register* reg1,Register* reg2);
   /// Register parts of the tree that can be executed asynchronous
   void getAsyncInputCandidates(Scheduler& scheduler);
};
//---------------------------------------------------------------------------
#endif

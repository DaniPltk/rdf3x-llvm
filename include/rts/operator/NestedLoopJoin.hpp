#ifndef H_rts_operator_NestedLoopJoin
#define H_rts_operator_NestedLoopJoin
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
#include <set>
#include <vector>
//---------------------------------------------------------------------------
/// A nested loop join
class NestedLoopJoin : public Operator
{
   private:
   enum CodegenPhase { Build, Probe };
   CodegenPhase phase;

   /// The input
   Operator* left,*right;
   /// The count from the left side
   unsigned leftCount;

   /// Codegen: this-pointer constant, buffer base pointer and tuple count
   llvm::Value *selfPtr,*base,*size;
   /// Codegen: entry-block allocas (loop state that survives parent->consume)
   llvm::AllocaInst *scratch,*cursor;
   /// Codegen: type of the scratch array
   llvm::Type *scratchTy;
   /// Codegen: registers already live before the left pipeline (enclosing scopes)
   std::set<Register*> buildSnapshot;

   void consumeBuild(IRCompilationContext& ctx);
   void consumeProbe(IRCompilationContext& ctx);

   public:
   /// The materialized left tuples (count + values per tuple), filled by codegen
   std::vector<unsigned> buffer;
   /// The registers materialized from the left side (captured during codegen)
   std::vector<Register*> leftRegs;
   /// Number of value slots stored per tuple in the buffer
   unsigned valueCount() const { return leftRegs.size(); }

   /// Constructor
   NestedLoopJoin(Operator* left,Operator* right,double expectedOutputCardinality);
   /// Destructor
   ~NestedLoopJoin();

   /// Produce the first tuple
   unsigned first();
   /// Produce the next tuple
   unsigned next();

   void produce(IRCompilationContext& ctx);

   void consume(IRCompilationContext& ctx);

   /// Print the operator tree. Debugging only.
   void print(PlanPrinter& out);
   /// Add a merge join hint
   void addMergeHint(Register* reg1,Register* reg2);
   /// Register parts of the tree that can be executed asynchronous
   void getAsyncInputCandidates(Scheduler& scheduler);
};
//---------------------------------------------------------------------------
#endif

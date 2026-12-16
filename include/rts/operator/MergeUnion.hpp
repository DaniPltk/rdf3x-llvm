#ifndef H_rts_operator_MergeUnion
#define H_rts_operator_MergeUnion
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
#include <vector>
//---------------------------------------------------------------------------
/// A union that merges two sorted streams
class MergeUnion : public Operator
{
   private:
   /// Possible states
   enum State { done, stepLeft, stepRight, stepBoth, leftEmpty, rightEmpty };

   /// The input
   Operator* left,*right;
   /// The input registers
   Register* leftReg,*rightReg;
   /// The result register
   Register* result;
   /// The values
   unsigned leftValue,rightValue;
   /// The counts
   unsigned leftCount,rightCount;
   /// The state
   State state;

   /// Codegen: are we materializing the left build side or streaming the right
   enum CodegenPhase { BuildLeft, StreamRight };
   CodegenPhase phase;
   /// Codegen: this-pointer constant so runtime helpers can reach the buffer
   llvm::Value* selfPtr;
   /// Codegen: base pointer and size of the materialized left buffer
   llvm::Value* leftBase,*leftSizeV;
   /// Codegen: cursor into the left buffer. Survives parent->consume (which may
   /// split blocks) and advances monotonically across all right tuples.
   llvm::AllocaInst* cursor;

   /// Codegen: emit all buffered left tuples with value <= bound, then continue
   void drainLeft(IRCompilationContext& ctx,llvm::Value* bound);

   public:
   /// Codegen: materialized (count,value) tuples of the sorted left input
   std::vector<unsigned> buffer;

   /// Constructor
   MergeUnion(Register* result,Operator* left,Register* leftReg,Operator* right,Register* rightReg,double expectedOutputCardinality);
   /// Destructor
   ~MergeUnion();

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

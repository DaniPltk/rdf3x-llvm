#ifndef H_rts_operator_MergeJoin
#define H_rts_operator_MergeJoin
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
#include "cts/codegen/CompiledCursor.hpp"
#include <vector>
//---------------------------------------------------------------------------
class Register;
//---------------------------------------------------------------------------
/// A merge join. The input has to be sorted by the join attributes.
class MergeJoin : public Operator
{
   private:
   enum CodegenPhase { BuildLeft, ProbeRight };
   CodegenPhase phase;

   /// The input
   Operator* left,*right;
   /// The join attributes
   Register* leftValue,*rightValue;
    /// Codegen: this-pointer constant, so the helpers can reach our buffers
    llvm::Value *selfPtr;
    /// Codegen: entry-block allocas (loop state that survives parent->consume)
    llvm::AllocaInst *scratch,*matchIdx;
    /// Codegen: type of the scratch array
    llvm::Type *scratchTy;

    /// Codegen: the build side is always driven as a cursor -- over a sorted
    /// scan directly when one of the children is one, otherwise over the
    /// materialized buffer. That keeps a single probe implementation.
    std::unique_ptr<CursorEmitter> cursorEmitter;
    CompiledCursor cursor;
    /// Codegen: key of the buffered group. groupCount doubles as its validity
    /// flag -- a collected group always holds at least one tuple.
    llvm::AllocaInst *groupKey;
    /// Codegen: size and base of the buffered group, tracked by the generated
    /// code so the emit path needs no runtime helper per probe tuple
    llvm::AllocaInst *groupCount,*groupBase;
    /// Codegen: the probe side's merge-skip slot (see
    /// Operator::makeMergeSkipSlot), or null if the probe cannot skip.
    llvm::Value *probeSkipSlot;

    /// Codegen: a merge join is symmetric, so either child can be the cursor.
    /// These alias the cursor (build) side and the probe side.
    Register *cursorKey,*probeKey;
    const std::vector<Register*>* cursorTail;

    void consumeLeft(IRCompilationContext& ctx);
    void consumeProbe(IRCompilationContext& ctx);
    /// Codegen: raise the probe's skip slot to `value`, never lower it
    void emitSkipRaise(IRCompilationContext& ctx,llvm::Value* value);

   /// Possible states while scanning the input
   enum ScanState {
      empty,
      scanHasBothSwapped,scanStepLeft,scanStepBoth,scanStepRight,scanHasBoth,
      loopEmptyLeft,loopEmptyRight,loopEmptyRightHasData,
      loopEqualLeftHasData,loopEqualLeft,
      loopEqualRightHasData,loopEqualRight,
      loopSpooledRightEmpty,loopSpooledRightHasData
    };

   /// Tuple counts
   unsigned leftCount,rightCount;
   /// Shadow tuples
   std::vector<unsigned> leftShadow,rightShadow;
   /// The iterator over the buffer
   std::vector<unsigned>::const_iterator bufferIter;
   /// The current scan state
   ScanState scanState;
   /// Is a copy of the left hand side available? Only used for loopSpooled*
   bool leftInCopy;

   /// Copy the left tuple into its shadow
   void copyLeft();
   /// Swap the left tuple with its shadow
   void swapLeft();
   /// Copy the right tuple into its shadow
   void copyRight();
   /// Swap the right tuple with its shadow
   void swapRight();

   /// Handle the n:m case
   void handleNM();

   public:
    /// The materialized build side, when it has to be materialized
    std::vector<unsigned> buffer;
    /// The current equal-key group. Separate from `buffer` so the probe can
    /// collect a group while a cursor is reading the materialized side.
    std::vector<unsigned> groupBuffer;
    /// The non-join attributes
    std::vector<Register*> leftTail,rightTail;
   /// Constructor
   MergeJoin(Operator* left,Register* leftValue,const std::vector<Register*>& leftTail,Operator* right,Register* rightValue,const std::vector<Register*>& rightTail,double expectedOutputCardinality);
   /// Destructor
   ~MergeJoin();

   /// Produce the first tuple
   unsigned first();
   /// Produce the next tuple
   unsigned next();

    void produce(IRCompilationContext& ctx);

    void consume(IRCompilationContext& ctx);

   /// Codegen: our output is sorted on the join key, so an outer merge join
   /// can push its skip target through us to our own probe side
   llvm::Value* makeMergeSkipSlot(IRCompilationContext& ctx,Register* key);

   /// Print the operator tree. Debugging only.
   void print(PlanPrinter& out);
   /// Add a merge join hint
   void addMergeHint(Register* reg1,Register* reg2);
   /// Register parts of the tree that can be executed asynchronous
   void getAsyncInputCandidates(Scheduler& scheduler);
};
//---------------------------------------------------------------------------
#endif

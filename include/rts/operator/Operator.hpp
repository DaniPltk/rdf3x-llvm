#ifndef H_rts_operator_Operator
#define H_rts_operator_Operator
#include <memory>
#include <vector>

#include "cts/codegen/IRCompilationContext.hpp"
// CursorEmitter must be complete: makeCursor's inline default returns a
// unique_ptr, which instantiates the deleter.
#include "cts/codegen/CompiledCursor.hpp"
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
class Register;
class DictionarySegment;
class Scheduler;
class PlanPrinter;
struct ScanCursorEmitter;
struct CursorEmitter;
//---------------------------------------------------------------------------
/// Base class for all operators of the runtime system
class Operator
{
   protected:
   /// Tuple counter
   double expectedOutputCardinality;
   /// Tuple counter
   unsigned observedOutputCardinality;

   Operator* parent = nullptr;

   public:
   /// Constructor
   explicit Operator(double expectedOutputCardinality);
   /// Destructor
   virtual ~Operator();

   /// Produce the first tuple
   virtual unsigned first() = 0;
   /// Produce the next tuple
   virtual unsigned next() = 0;

   virtual void produce(IRCompilationContext& ctx) = 0;

   virtual void consume(IRCompilationContext& ctx) = 0;

   /// Codegen: build an emitter that drives this operator as an inlined cursor
   /// sorted on `key`, with `tail` as the remaining output registers
   /// (cursor-mode MergeJoin). Returns null if unsupported; the caller then
   /// tries its other child, and failing that materializes.
   /// Must not emit any instructions -- it may be called speculatively.
   virtual std::unique_ptr<CursorEmitter> makeCursor(IRCompilationContext& /*ctx*/,Register* /*key*/,const std::vector<Register*>& /*tail*/) { return nullptr; }

   /// Codegen: an `unsigned*` slot the generated code can raise to make this
   /// input skip forward to a key, or null if this operator cannot skip.
   /// A MergeJoin uses it on its probe side: in the push model the probe
   /// streams, so without this it reads every page while the interpreted
   /// merge hint would B-tree over them. Only valid when `key` is the
   /// operator's sort key; writes must be monotonically increasing.
   virtual llvm::Value* makeMergeSkipSlot(IRCompilationContext& /*ctx*/,Register* /*key*/) { return nullptr; }

   /// Tuple counter
   double getExpectedOutputCardinality() const { return expectedOutputCardinality; }
   /// Tuple counter
   double getObservedOutputCardinality() const { return observedOutputCardinality; }

   void setParent(Operator* parent) {
      this->parent = parent;
   }

   Operator* getParent() {
      return parent;
   }

   /// Print the operator tree. Debugging only.
   virtual void print(PlanPrinter& out) = 0;
   /// Add a merge join hint
   virtual void addMergeHint(Register* reg1,Register* reg2) = 0;
   /// Register parts of the tree that can be executed asynchronous
   virtual void getAsyncInputCandidates(Scheduler& scheduler) = 0;

   /// Disable scan skipping. Debugging only, this is a global property!
   static bool disableSkipping;
};
//---------------------------------------------------------------------------
#endif

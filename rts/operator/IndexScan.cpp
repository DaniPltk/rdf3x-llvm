#include "rts/operator/IndexScan.hpp"

#include <iostream>

#include "cts/codegen/CompiledCursor.hpp"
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
/// Emit the creation of a skipping-enabled FactsSegment::Scan. The operator
/// address is baked in as a constant so the scan can reach our CgHint; the
/// operator tree outlives the generated code, so the pointer stays valid.
static llvm::Value *emitScanCreate(IRCompilationContext &ctx, IndexScan *op)
{
    auto *i64Ty = llvm::Type::getInt64Ty(ctx.llvmCtx);
    auto *self = ctx.B.CreateIntToPtr(
        llvm::ConstantInt::get(i64Ty, reinterpret_cast<uintptr_t>(op)),
        ctx.ptr(), "scan_self");
    return ctx.B.CreateCall(ctx.fn_create_hinted, {self}, "scan");
}
//---------------------------------------------------------------------------
/// Implementation
/// TODO: ScanFilter operators still needs to be implemented, for now omitted since not clear what query triggers them
class IndexScan::Scan : public IndexScan {
public:
    /// Constructor
    Scan(Database &db, Database::DataOrder order, Register *value1, bool bound1,
         Register *value2, bool bound2, Register *value3, bool bound3,
         double expectedOutputCardinality)
        : IndexScan(db, order, value1, bound1, value2, bound2, value3, bound3,
                    expectedOutputCardinality) {
    }

    /// First tuple
    unsigned first();

    /// Next tuple
    unsigned next();

    void produce(IRCompilationContext &ctx);

    void consume(IRCompilationContext &ctx);
};

//---------------------------------------------------------------------------
/// Implementation
class IndexScan::ScanFilter2 : public IndexScan {
private:
    /// Filter
    unsigned filter2;

public:
    /// Constructor
    ScanFilter2(Database &db, Database::DataOrder order, Register *value1,
                bool bound1, Register *value2, bool bound2, Register *value3,
                bool bound3, double expectedOutputCardinality)
        : IndexScan(db, order, value1, bound1, value2, bound2, value3, bound3,
                    expectedOutputCardinality) {
    }

    /// First tuple
    unsigned first();

    /// Next tuple
    unsigned next();

    void produce(IRCompilationContext &ctx);

    void consume(IRCompilationContext &ctx);
};

//---------------------------------------------------------------------------
/// Implementation
class IndexScan::ScanFilter3 : public IndexScan {
private:
    /// Filter
    unsigned filter3;

public:
    /// Constructor
    ScanFilter3(Database &db, Database::DataOrder order, Register *value1,
                bool bound1, Register *value2, bool bound2, Register *value3,
                bool bound3, double expectedOutputCardinality)
        : IndexScan(db, order, value1, bound1, value2, bound2, value3, bound3,
                    expectedOutputCardinality) {
    }

    /// First tuple
    unsigned first();

    /// Next tuple
    unsigned next();

    void produce(IRCompilationContext &ctx);

    void consume(IRCompilationContext &ctx);
};

//---------------------------------------------------------------------------
/// Implementation
class IndexScan::ScanFilter23 : public IndexScan {
private:
    /// Filter
    unsigned filter2, filter3;

public:
    /// Constructor
    ScanFilter23(Database &db, Database::DataOrder order, Register *value1,
                 bool bound1, Register *value2, bool bound2, Register *value3,
                 bool bound3, double expectedOutputCardinality)
        : IndexScan(db, order, value1, bound1, value2, bound2, value3, bound3,
                    expectedOutputCardinality) {
    }

    /// First tuple
    unsigned first();

    /// Next tuple
    unsigned next();

    void produce(IRCompilationContext &ctx);

    void consume(IRCompilationContext &ctx);
};

//---------------------------------------------------------------------------
/// Implementation
class IndexScan::ScanPrefix1 : public IndexScan {
private:
    /// Stop condition
    unsigned stop1;

public:
    /// Constructor
    ScanPrefix1(Database &db, Database::DataOrder order, Register *value1,
                bool bound1, Register *value2, bool bound2, Register *value3,
                bool bound3, double expectedOutputCardinality)
        : IndexScan(db, order, value1, bound1, value2, bound2, value3, bound3,
                    expectedOutputCardinality) {
    }

    /// First tuple
    unsigned first();

    /// Next tuple
    unsigned next();

    void produce(IRCompilationContext &ctx);

    void consume(IRCompilationContext &ctx);
};

//---------------------------------------------------------------------------
/// Implementation
class IndexScan::ScanPrefix1Filter3 : public IndexScan {
private:
    /// Stop condition
    unsigned stop1;
    /// Filter
    unsigned filter3;

public:
    /// Constructor
    ScanPrefix1Filter3(Database &db, Database::DataOrder order, Register *value1,
                       bool bound1, Register *value2, bool bound2,
                       Register *value3, bool bound3,
                       double expectedOutputCardinality)
        : IndexScan(db, order, value1, bound1, value2, bound2, value3, bound3,
                    expectedOutputCardinality) {
    }

    /// First tuple
    unsigned first();

    /// Next tuple
    unsigned next();

    void produce(IRCompilationContext &ctx);

    void consume(IRCompilationContext &ctx);
};

//---------------------------------------------------------------------------
/// Implementation
class IndexScan::ScanPrefix12 : public IndexScan {
private:
    /// Stop condition
    unsigned stop1, stop2;

public:
    /// Constructor
    ScanPrefix12(Database &db, Database::DataOrder order, Register *value1,
                 bool bound1, Register *value2, bool bound2, Register *value3,
                 bool bound3, double expectedOutputCardinality)
        : IndexScan(db, order, value1, bound1, value2, bound2, value3, bound3,
                    expectedOutputCardinality) {
    }

    /// First tuple
    unsigned first();

    /// Next tuple
    unsigned next();

    void produce(IRCompilationContext &ctx);

    void consume(IRCompilationContext &ctx);
};

//---------------------------------------------------------------------------
/// Implementation
class IndexScan::ScanPrefix123 : public IndexScan {
private:
    /// Stop condition
    unsigned stop1, stop2, stop3;

public:
    /// Constructor
    ScanPrefix123(Database &db, Database::DataOrder order, Register *value1,
                  bool bound1, Register *value2, bool bound2, Register *value3,
                  bool bound3, double expectedOutputCardinality)
        : IndexScan(db, order, value1, bound1, value2, bound2, value3, bound3,
                    expectedOutputCardinality) {
    }

    /// First tuple
    unsigned first();

    /// Next tuple
    unsigned next();

    void produce(IRCompilationContext &ctx);

    void consume(IRCompilationContext &ctx);
};

//---------------------------------------------------------------------------
IndexScan::Hint::Hint(IndexScan &scan)
    : scan(scan)
// Constructor
{
}

//---------------------------------------------------------------------------
IndexScan::Hint::~Hint()
// Destructor
{
}

//---------------------------------------------------------------------------
void IndexScan::Hint::next(unsigned &value1, unsigned &value2, unsigned &value3)
// Scanning hint
{
    // First value
    if (scan.bound1) {
        unsigned v = scan.value1->value;
        if ((~v) && (v > value1)) {
            value1 = v;
            value2 = 0;
            value3 = 0;
        }
    }
    for (std::vector<Register *>::const_iterator iter = scan.merge1.begin(),
                 limit = scan.merge1.end();
         iter != limit; ++iter) {
        unsigned v = (*iter)->value;
        if ((~v) && (v > value1)) {
            value1 = v;
            value2 = 0;
            value3 = 0;
        }
    }
    if (scan.value1->domain) {
        unsigned v = scan.value1->domain->nextCandidate(value1);
        if (v > value1) {
            value1 = v;
            value2 = 0;
            value3 = 0;
        }
    }

    // Second value
    if (scan.bound2) {
        unsigned v = scan.value2->value;
        if ((~v) && (v > value2)) {
            value2 = v;
            value3 = 0;
        }
    }
    for (std::vector<Register *>::const_iterator iter = scan.merge2.begin(),
                 limit = scan.merge2.end();
         iter != limit; ++iter) {
        unsigned v = (*iter)->value;
        if ((~v) && (v > value2)) {
            value2 = v;
            value3 = 0;
        }
    }
    if (scan.value2->domain) {
        unsigned v = scan.value2->domain->nextCandidate(value2);
        if (v > value2) {
            value2 = v;
            value3 = 0;
        }
    }

    // Third value
    if (scan.bound3) {
        unsigned v = scan.value3->value;
        if ((~v) && (v > value3)) {
            value3 = v;
        }
    }
    for (std::vector<Register *>::const_iterator iter = scan.merge3.begin(),
                 limit = scan.merge3.end();
         iter != limit; ++iter) {
        unsigned v = (*iter)->value;
        if ((~v) && (v > value3)) {
            value3 = v;
        }
    }
    if (scan.value3->domain) {
        unsigned v = scan.value3->domain->nextCandidate(value3);
        if (v > value3) {
            value3 = v;
        }
    }
}

//---------------------------------------------------------------------------
IndexScan::CgHint::CgHint(IndexScan &scan)
    : scan(scan), mergeTarget(0)
// Constructor
{
}

//---------------------------------------------------------------------------
IndexScan::CgHint::~CgHint()
// Destructor
{
}

//---------------------------------------------------------------------------
void IndexScan::CgHint::next(unsigned &value1, unsigned &value2, unsigned &value3)
// Scanning hint for generated code: bound values, domains, and a merge join's
// probe-side skip target. Still no merge-hint *registers* (see the class
// comment); mergeTarget is written explicitly by the generated code instead,
// so it is always in sync with the pipeline.
{
    // The skip target applies to the sort key, i.e. the first unbound column
    unsigned skip1 = scan.bound1 ? 0 : mergeTarget;
    unsigned skip2 = (scan.bound1 && !scan.bound2) ? mergeTarget : 0;
    unsigned skip3 = (scan.bound1 && scan.bound2 && !scan.bound3) ? mergeTarget : 0;

    // First value
    if (scan.bound1) {
        unsigned v = scan.value1->value;
        if ((~v) && (v > value1)) {
            value1 = v;
            value2 = 0;
            value3 = 0;
        }
    }
    if (skip1 > value1) {
        value1 = skip1;
        value2 = 0;
        value3 = 0;
    }
    if (scan.value1->domain) {
        unsigned v = scan.value1->domain->nextCandidate(value1);
        if (v > value1) {
            value1 = v;
            value2 = 0;
            value3 = 0;
        }
    }

    // Second value
    if (scan.bound2) {
        unsigned v = scan.value2->value;
        if ((~v) && (v > value2)) {
            value2 = v;
            value3 = 0;
        }
    }
    if (skip2 > value2) {
        value2 = skip2;
        value3 = 0;
    }
    if (scan.value2->domain) {
        unsigned v = scan.value2->domain->nextCandidate(value2);
        if (v > value2) {
            value2 = v;
            value3 = 0;
        }
    }

    // Third value
    if (scan.bound3) {
        unsigned v = scan.value3->value;
        if ((~v) && (v > value3)) {
            value3 = v;
        }
    }
    if (skip3 > value3) {
        value3 = skip3;
    }
    if (scan.value3->domain) {
        unsigned v = scan.value3->domain->nextCandidate(value3);
        if (v > value3) {
            value3 = v;
        }
    }
}

//---------------------------------------------------------------------------
llvm::Value* IndexScan::makeMergeSkipSlot(IRCompilationContext& ctx, Register* key)
// Codegen: hand out the CgHint's skip slot when `key` is our sort key
{
    Register* sortKey = bound1 ? (bound2 ? (bound3 ? 0 : value3) : value2) : value1;
    if ((!sortKey) || (sortKey != key))
        return 0;
    return ctx.B.CreateIntToPtr(
        llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx.llvmCtx),
                               reinterpret_cast<uintptr_t>(&cgHint.mergeTarget)),
        ctx.ptr(), "is_skip_slot");
}

//---------------------------------------------------------------------------
IndexScan::IndexScan(Database &db, Database::DataOrder order, Register *value1,
                     bool bound1, Register *value2, bool bound2,
                     Register *value3, bool bound3,
                     double expectedOutputCardinality)
    : Operator(expectedOutputCardinality), value1(value1), value2(value2),
      value3(value3), bound1(bound1), bound2(bound2), bound3(bound3),
      facts(db.getFacts(order)), order(order),
      scan(disableSkipping ? 0 : &hint), hint(*this), cgHint(*this)
// Constructor
{
}

//---------------------------------------------------------------------------
IndexScan::~IndexScan()
// Destructor
{
}

//---------------------------------------------------------------------------
void IndexScan::print(PlanPrinter &out)
// Print the operator tree. Debugging only.
{
    const char *scanType = "";
    switch (order) {
        case Database::Order_Subject_Predicate_Object:
            scanType = "SubjectPredicateObject";
            break;
        case Database::Order_Subject_Object_Predicate:
            scanType = "SubjectObjectPredicate";
            break;
        case Database::Order_Object_Predicate_Subject:
            scanType = "ObjectPredicateSubject";
            break;
        case Database::Order_Object_Subject_Predicate:
            scanType = "ObjectSubjectPredicate";
            break;
        case Database::Order_Predicate_Subject_Object:
            scanType = "PredicateSubjectObject";
            break;
        case Database::Order_Predicate_Object_Subject:
            scanType = "PredicateObjectSubject";
            break;
    }
    out.beginOperator("IndexScan", expectedOutputCardinality,
                      observedOutputCardinality);
    out.addArgumentAnnotation(scanType);
    out.addScanAnnotation(value1, bound1);
    out.addScanAnnotation(value2, bound2);
    out.addScanAnnotation(value3, bound3);
    out.endOperator();
}

//---------------------------------------------------------------------------
static void handleHints(Register *reg1, Register *reg2, Register *result,
                        std::vector<Register *> &merges)
// Add hints
{
    bool has1 = false, has2 = false;
    for (std::vector<Register *>::const_iterator iter = merges.begin(),
                 limit = merges.end();
         iter != limit; ++iter) {
        if ((*iter) == reg1)
            has1 = true;
        if ((*iter) == reg2)
            has2 = true;
    }
    if (reg1 == result)
        has1 = true;
    if (reg2 == result)
        has2 = true;

    if (has1 && (!has2))
        merges.push_back(reg2);
    if (has2 && (!has1))
        merges.push_back(reg1);
}

//---------------------------------------------------------------------------
void IndexScan::addMergeHint(Register *reg1, Register *reg2)
// Add a merge join hint
{
    handleHints(reg1, reg2, value1, merge1);
    handleHints(reg1, reg2, value2, merge2);
    handleHints(reg1, reg2, value3, merge3);
}

//---------------------------------------------------------------------------
void IndexScan::getAsyncInputCandidates(Scheduler & /*scheduler*/)
// Register parts of the tree that can be executed asynchronous
{
}

//---------------------------------------------------------------------------
std::unique_ptr<CursorEmitter> IndexScan::makeCursor(IRCompilationContext &ctx,
                                  Register *key,
                                  const std::vector<Register *> &tail)
// Codegen: drive this scan as an inlined cursor (cursor-mode MergeJoin).
// Works for all variants with a bound prefix (Scan, ScanPrefix1/12); the
// filter variants have a hole in the bound pattern and report unsupported.
{
    auto emitter = std::make_unique<ScanCursorEmitter>();
    emitter->columns = 3;
    emitter->hasCount = false;
    Register *regs[3] = {value1, value2, value3};
    bool bounds[3] = {bound1, bound2, bound3};
    for (unsigned c = 0; c < 3; c++) {
        emitter->regs[c] = regs[c];
        emitter->bound[c] = bounds[c];
        emitter->boundVal[c] = bounds[c] ? regs[c]->value : 0;
    }
    if (!emitter->supports(key, tail))
        return nullptr;

    emitter->fnGetFacts = ctx.fn_getFacts;
    emitter->orderVal = IRCompilationContext::orderEnumValue(order);
    emitter->fnCreateHinted = ctx.declare("rdf3x_hinted_scan_create", ctx.ptr(), {ctx.ptr(), ctx.ptr(), ctx.ptr()});
    emitter->fnDestroyHinted = ctx.declare("rdf3x_hinted_scan_destroy", ctx.voidT(), {ctx.ptr()});
    emitter->fnHintedScan = ctx.declare("rdf3x_hinted_scan_scan", ctx.ptr(), {ctx.ptr()});
    emitter->fnHintedTargets = ctx.declare("rdf3x_hinted_scan_targets", ctx.ptr(), {ctx.ptr()});
    emitter->fnFirstWithBounds = ctx.fn_first_with_bounds;
    emitter->fnReadNextPage = ctx.fn_readNextPage;
    emitter->fnGetPos = ctx.fn_getPosFactSegment;
    emitter->fnGetPosLimit = ctx.fn_getPosLimitFactSegment;
    return emitter;
}

//---------------------------------------------------------------------------
IndexScan *IndexScan::create(Database &db, Database::DataOrder order,
                             Register *subject, bool subjectBound,
                             Register *predicate, bool predicateBound,
                             Register *object, bool objectBound,
                             double expectedOutputCardinality)
// Constructor
{
    // Setup the slot bindings
    Register *value1 = 0, *value2 = 0, *value3 = 0;
    bool bound1 = false, bound2 = false, bound3 = false;
    switch (order) {
        case Database::Order_Subject_Predicate_Object:
            value1 = subject;
            value2 = predicate;
            value3 = object;
            bound1 = subjectBound;
            bound2 = predicateBound;
            bound3 = objectBound;
            break;
        case Database::Order_Subject_Object_Predicate:
            value1 = subject;
            value2 = object;
            value3 = predicate;
            bound1 = subjectBound;
            bound2 = objectBound;
            bound3 = predicateBound;
            break;
        case Database::Order_Object_Predicate_Subject:
            value1 = object;
            value2 = predicate;
            value3 = subject;
            bound1 = objectBound;
            bound2 = predicateBound;
            bound3 = subjectBound;
            break;
        case Database::Order_Object_Subject_Predicate:
            value1 = object;
            value2 = subject;
            value3 = predicate;
            bound1 = objectBound;
            bound2 = subjectBound;
            bound3 = predicateBound;
            break;
        case Database::Order_Predicate_Subject_Object:
            value1 = predicate;
            value2 = subject;
            value3 = object;
            bound1 = predicateBound;
            bound2 = subjectBound;
            bound3 = objectBound;
            break;
        case Database::Order_Predicate_Object_Subject:
            value1 = predicate;
            value2 = object;
            value3 = subject;
            bound1 = predicateBound;
            bound2 = objectBound;
            bound3 = subjectBound;
            break;
    }
    // Construct the appropriate operator
    IndexScan *result;
    if (!bound1) {
        if (!bound2) {
            if (!bound3)
                result = new Scan(db, order, value1, bound1, value2, bound2, value3,
                                  bound3, expectedOutputCardinality);
            else
                result = new ScanFilter3(db, order, value1, bound1, value2, bound2,
                                         value3, bound3, expectedOutputCardinality);
        } else {
            if (!bound3)
                result = new ScanFilter2(db, order, value1, bound1, value2, bound2,
                                         value3, bound3, expectedOutputCardinality);
            else
                result = new ScanFilter23(db, order, value1, bound1, value2, bound2,
                                          value3, bound3, expectedOutputCardinality);
        }
    } else {
        if (!bound2) {
            if (!bound3)
                result = new ScanPrefix1(db, order, value1, bound1, value2, bound2,
                                         value3, bound3, expectedOutputCardinality);
            else
                result =
                        new ScanPrefix1Filter3(db, order, value1, bound1, value2, bound2,
                                               value3, bound3, expectedOutputCardinality);
        } else {
            if (!bound3)
                result = new ScanPrefix12(db, order, value1, bound1, value2, bound2,
                                          value3, bound3, expectedOutputCardinality);
            else
                result = new ScanPrefix123(db, order, value1, bound1, value2, bound2,
                                           value3, bound3, expectedOutputCardinality);
        }
    }
    return result;
}

//---------------------------------------------------------------------------
unsigned IndexScan::Scan::first()
// Produce the first tuple
{
    observedOutputCardinality = 0;
    if (!scan.first(facts))
        return false;
    value1->value = scan.getValue1();
    value2->value = scan.getValue2();
    value3->value = scan.getValue3();
    observedOutputCardinality++;
    return 1;
}

//---------------------------------------------------------------------------
unsigned IndexScan::Scan::next()
// Produce the next tuple
{
    if (!scan.next())
        return false;
    value1->value = scan.getValue1();
    value2->value = scan.getValue2();
    value3->value = scan.getValue3();
    observedOutputCardinality++;
    return 1;
}

void IndexScan::Scan::produce(IRCompilationContext &ctx) {
    auto &B = ctx.B;

    // getFacts
    auto *facts = B.CreateCall(ctx.fn_getFacts,
                               {ctx.dbReference, B.getInt32(ctx.orderEnumValue(order))}, "facts");

    // FactsSegment::Scan* scan = rdf3x_scan_create_hinted(this)
    auto *scan = emitScanCreate(ctx, this);

    // if (scan->first(facts))
    auto *didFirst = B.CreateCall(ctx.fn_first, {scan, facts}, "did_first");

    auto *ifCheckBB = llvm::BasicBlock::Create(ctx.llvmCtx, "if.check.scan", ctx.queryFn);
    auto *innerLoopBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.loop.scan", ctx.queryFn);
    auto *innerLatchBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.latch.scan", ctx.queryFn);
    auto *nextPageBB = llvm::BasicBlock::Create(ctx.llvmCtx, "next.page.scan", ctx.queryFn);

    B.CreateBr(ifCheckBB);

    // --- if (didFirst): get initial pos/posLimit BEFORE branching ---
    B.SetInsertPoint(ifCheckBB);
    auto *initPos = B.CreateCall(ctx.fn_getPosFactSegment, {scan}, "init_pos");
    auto *initPosLimit = B.CreateCall(ctx.fn_getPosLimitFactSegment, {scan}, "init_pos_limit");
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
    ctx.values[value3] = B.CreateLoad(ctx.i32(),
                                      B.CreateGEP(ctx.i32(), posPtr, B.getInt32(2), "ptr.v3"), "v3");
    ctx.tuple_count = B.getInt32(1);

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
    auto *hasMore = B.CreateCall(ctx.fn_readNextPage, {scan}, "has_more");
    auto *newPos = B.CreateCall(ctx.fn_getPosFactSegment, {scan}, "pos.new");
    auto *newPosLimit = B.CreateCall(ctx.fn_getPosLimitFactSegment, {scan}, "pos_limit.new");

    // incoming from nextPageBB (after page flip)
    posPtr->addIncoming(newPos, nextPageBB);
    posLimitPtr->addIncoming(newPosLimit, nextPageBB);

    B.CreateCondBr(hasMore, innerLoopBB, ctx.exitBB);

    // --- exit ---
    B.SetInsertPoint(ctx.exitBB);
    B.CreateCall(ctx.fn_destroy, {scan});
}

void IndexScan::Scan::consume(IRCompilationContext &ctx) {
}

//---------------------------------------------------------------------------
unsigned IndexScan::ScanFilter2::first()
// Produce the first tuple
{
    observedOutputCardinality = 0;
    filter2 = value2->value;
    if (!scan.first(facts))
        return false;
    if (scan.getValue2() != filter2)
        return next();
    value1->value = scan.getValue1();
    value3->value = scan.getValue3();
    observedOutputCardinality++;
    return 1;
}

//---------------------------------------------------------------------------
unsigned IndexScan::ScanFilter2::next()
// Produce the next tuple
{
    while (true) {
        if (!scan.next())
            return false;
        if (scan.getValue2() != filter2)
            continue;
        value1->value = scan.getValue1();
        value3->value = scan.getValue3();
        observedOutputCardinality++;
        return 1;
    }
}

void IndexScan::ScanFilter2::produce(IRCompilationContext &ctx) {
    auto &B = ctx.B;

    llvm::Value *filter2 = B.getInt32(value2->value);

    auto *facts = B.CreateCall(ctx.fn_getFacts,
                               {ctx.dbReference, B.getInt32(ctx.orderEnumValue(order))}, "facts");
    auto *scan = emitScanCreate(ctx, this);
    auto *didFirst = B.CreateCall(ctx.fn_first, {scan, facts}, "did_first");

    auto *ifCheckBB = llvm::BasicBlock::Create(ctx.llvmCtx, "if.check.scan", ctx.queryFn);
    auto *innerLoopBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.loop.scan", ctx.queryFn);
    auto *filterMatchBB = llvm::BasicBlock::Create(ctx.llvmCtx, "filter.match", ctx.queryFn);
    auto *innerLatchBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.latch.scan", ctx.queryFn);
    auto *nextPageBB = llvm::BasicBlock::Create(ctx.llvmCtx, "next.page.scan", ctx.queryFn);

    B.CreateBr(ifCheckBB);

    B.SetInsertPoint(ifCheckBB);
    auto *initPos = B.CreateCall(ctx.fn_getPosFactSegment, {scan}, "init_pos");
    auto *initPosLimit = B.CreateCall(ctx.fn_getPosLimitFactSegment, {scan}, "init_pos_limit");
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
    ctx.values[value3] = B.CreateLoad(ctx.i32(), B.CreateGEP(ctx.i32(), posPtr, B.getInt32(2), "ptr.v3"), "v3");
    ctx.tuple_count = B.getInt32(1);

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
    auto *hasMore = B.CreateCall(ctx.fn_readNextPage, {scan}, "has_more");
    auto *newPos = B.CreateCall(ctx.fn_getPosFactSegment, {scan}, "pos.new");
    auto *newPosLimit = B.CreateCall(ctx.fn_getPosLimitFactSegment, {scan}, "pos_limit.new");
    posPtr->addIncoming(newPos, nextPageBB);
    posLimitPtr->addIncoming(newPosLimit, nextPageBB);

    B.CreateCondBr(hasMore, innerLoopBB, ctx.exitBB);

    B.SetInsertPoint(ctx.exitBB);
    B.CreateCall(ctx.fn_destroy, {scan});
}

void IndexScan::ScanFilter2::consume(IRCompilationContext &ctx) {
}

//---------------------------------------------------------------------------
unsigned IndexScan::ScanFilter3::first()
// Produce the first tuple
{
    observedOutputCardinality = 0;
    filter3 = value3->value;
    if (!scan.first(facts))
        return false;
    if (scan.getValue3() != filter3)
        return next();
    value1->value = scan.getValue1();
    value2->value = scan.getValue2();
    observedOutputCardinality++;
    return 1;
}

//---------------------------------------------------------------------------
unsigned IndexScan::ScanFilter3::next()
// Produce the next tuple
{
    while (true) {
        if (!scan.next())
            return false;
        if (scan.getValue3() != filter3)
            continue;
        value1->value = scan.getValue1();
        value2->value = scan.getValue2();
        observedOutputCardinality++;
        return 1;
    }
}

void IndexScan::ScanFilter3::produce(IRCompilationContext &ctx) {
    auto &B = ctx.B;

    llvm::Value *filter3 = B.getInt32(value3->value);

    auto *facts = B.CreateCall(ctx.fn_getFacts,
                               {ctx.dbReference, B.getInt32(ctx.orderEnumValue(order))}, "facts");
    auto *scan = emitScanCreate(ctx, this);
    auto *didFirst = B.CreateCall(ctx.fn_first, {scan, facts}, "did_first");

    auto *ifCheckBB = llvm::BasicBlock::Create(ctx.llvmCtx, "if.check.scan", ctx.queryFn);
    auto *innerLoopBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.loop.scan", ctx.queryFn);
    auto *filterMatchBB = llvm::BasicBlock::Create(ctx.llvmCtx, "filter.match", ctx.queryFn);
    auto *innerLatchBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.latch.scan", ctx.queryFn);
    auto *nextPageBB = llvm::BasicBlock::Create(ctx.llvmCtx, "next.page.scan", ctx.queryFn);

    B.CreateBr(ifCheckBB);

    B.SetInsertPoint(ifCheckBB);
    auto *initPos = B.CreateCall(ctx.fn_getPosFactSegment, {scan}, "init_pos");
    auto *initPosLimit = B.CreateCall(ctx.fn_getPosLimitFactSegment, {scan}, "init_pos_limit");
    B.CreateCondBr(didFirst, innerLoopBB, ctx.exitBB);

    B.SetInsertPoint(innerLoopBB);
    auto *posPtr = B.CreatePHI(ctx.ptr(), 3, "pos");
    auto *posLimitPtr = B.CreatePHI(ctx.ptr(), 3, "pos_limit");
    posPtr->addIncoming(initPos, ifCheckBB);
    posLimitPtr->addIncoming(initPosLimit, ifCheckBB);

    auto *v3 = B.CreateLoad(ctx.i32(), B.CreateGEP(ctx.i32(), posPtr, B.getInt32(2), "ptr.v3"), "v3");
    B.CreateCondBr(B.CreateICmpEQ(v3, filter3, "filter3_ok"), filterMatchBB, innerLatchBB);

    B.SetInsertPoint(filterMatchBB);
    ctx.values[value1] = B.CreateLoad(ctx.i32(), B.CreateGEP(ctx.i32(), posPtr, B.getInt32(0), "ptr.v1"), "v1");
    ctx.values[value2] = B.CreateLoad(ctx.i32(), B.CreateGEP(ctx.i32(), posPtr, B.getInt32(1), "ptr.v2"), "v2");
    ctx.tuple_count = B.getInt32(1);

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
    auto *hasMore = B.CreateCall(ctx.fn_readNextPage, {scan}, "has_more");
    auto *newPos = B.CreateCall(ctx.fn_getPosFactSegment, {scan}, "pos.new");
    auto *newPosLimit = B.CreateCall(ctx.fn_getPosLimitFactSegment, {scan}, "pos_limit.new");
    posPtr->addIncoming(newPos, nextPageBB);
    posLimitPtr->addIncoming(newPosLimit, nextPageBB);

    B.CreateCondBr(hasMore, innerLoopBB, ctx.exitBB);

    B.SetInsertPoint(ctx.exitBB);
    B.CreateCall(ctx.fn_destroy, {scan});
}

void IndexScan::ScanFilter3::consume(IRCompilationContext &ctx) {
}

//---------------------------------------------------------------------------
unsigned IndexScan::ScanFilter23::first()
// Produce the first tuple
{
    observedOutputCardinality = 0;
    filter2 = value2->value;
    filter3 = value3->value;
    if (!scan.first(facts))
        return false;
    if ((scan.getValue2() != filter2) || (scan.getValue3() != filter3))
        return next();
    value1->value = scan.getValue1();
    observedOutputCardinality++;
    return 1;
}

//---------------------------------------------------------------------------
unsigned IndexScan::ScanFilter23::next()
// Produce the next tuple
{
    while (true) {
        if (!scan.next())
            return false;
        if ((scan.getValue2() != filter2) || (scan.getValue3() != filter3))
            continue;
        value1->value = scan.getValue1();
        observedOutputCardinality++;
        return 1;
    }
}

void IndexScan::ScanFilter23::produce(IRCompilationContext &ctx) {
    auto &B = ctx.B;

    llvm::Value *filter2 = B.getInt32(value2->value);
    llvm::Value *filter3 = B.getInt32(value3->value);

    auto *facts = B.CreateCall(ctx.fn_getFacts,
                               {ctx.dbReference, B.getInt32(ctx.orderEnumValue(order))}, "facts");
    auto *scan = emitScanCreate(ctx, this);
    auto *didFirst = B.CreateCall(ctx.fn_first, {scan, facts}, "did_first");

    auto *ifCheckBB = llvm::BasicBlock::Create(ctx.llvmCtx, "if.check.scan", ctx.queryFn);
    auto *innerLoopBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.loop.scan", ctx.queryFn);
    auto *filterMatchBB = llvm::BasicBlock::Create(ctx.llvmCtx, "filter.match", ctx.queryFn);
    auto *innerLatchBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.latch.scan", ctx.queryFn);
    auto *nextPageBB = llvm::BasicBlock::Create(ctx.llvmCtx, "next.page.scan", ctx.queryFn);

    B.CreateBr(ifCheckBB);

    B.SetInsertPoint(ifCheckBB);
    auto *initPos = B.CreateCall(ctx.fn_getPosFactSegment, {scan}, "init_pos");
    auto *initPosLimit = B.CreateCall(ctx.fn_getPosLimitFactSegment, {scan}, "init_pos_limit");
    B.CreateCondBr(didFirst, innerLoopBB, ctx.exitBB);

    B.SetInsertPoint(innerLoopBB);
    auto *posPtr = B.CreatePHI(ctx.ptr(), 3, "pos");
    auto *posLimitPtr = B.CreatePHI(ctx.ptr(), 3, "pos_limit");
    posPtr->addIncoming(initPos, ifCheckBB);
    posLimitPtr->addIncoming(initPosLimit, ifCheckBB);

    auto *v2 = B.CreateLoad(ctx.i32(), B.CreateGEP(ctx.i32(), posPtr, B.getInt32(1), "ptr.v2"), "v2");
    auto *v3 = B.CreateLoad(ctx.i32(), B.CreateGEP(ctx.i32(), posPtr, B.getInt32(2), "ptr.v3"), "v3");
    auto *filter2Match = B.CreateICmpEQ(v2, filter2, "filter2_ok");
    auto *filter3Match = B.CreateICmpEQ(v3, filter3, "filter3_ok");
    B.CreateCondBr(B.CreateAnd(filter2Match, filter3Match, "filters_ok"), filterMatchBB, innerLatchBB);

    B.SetInsertPoint(filterMatchBB);
    ctx.values[value1] = B.CreateLoad(ctx.i32(), B.CreateGEP(ctx.i32(), posPtr, B.getInt32(0), "ptr.v1"), "v1");
    ctx.tuple_count = B.getInt32(1);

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
    auto *hasMore = B.CreateCall(ctx.fn_readNextPage, {scan}, "has_more");
    auto *newPos = B.CreateCall(ctx.fn_getPosFactSegment, {scan}, "pos.new");
    auto *newPosLimit = B.CreateCall(ctx.fn_getPosLimitFactSegment, {scan}, "pos_limit.new");
    posPtr->addIncoming(newPos, nextPageBB);
    posLimitPtr->addIncoming(newPosLimit, nextPageBB);

    B.CreateCondBr(hasMore, innerLoopBB, ctx.exitBB);

    B.SetInsertPoint(ctx.exitBB);
    B.CreateCall(ctx.fn_destroy, {scan});
}

void IndexScan::ScanFilter23::consume(IRCompilationContext &ctx) {
}

//---------------------------------------------------------------------------
unsigned IndexScan::ScanPrefix1::first()
// Produce the first tuple
{
    observedOutputCardinality = 0;
    stop1 = value1->value;
    if (!scan.first(facts, stop1, 0, 0))
        return false;
    if (scan.getValue1() > stop1)
        return false;
    value2->value = scan.getValue2();
    value3->value = scan.getValue3();
    observedOutputCardinality++;
    return 1;
}

//---------------------------------------------------------------------------
unsigned IndexScan::ScanPrefix1::next()
// Produce the next tuple
{
    if (!scan.next())
        return false;
    if (scan.getValue1() > stop1)
        return false;
    value2->value = scan.getValue2();
    value3->value = scan.getValue3();
    observedOutputCardinality++;
    return 1;
}

void IndexScan::ScanPrefix1::produce(IRCompilationContext &ctx) {
    auto &B = ctx.B;

    llvm::Value *stop1 = B.getInt32(value1->value);

    // getFacts
    auto *facts = B.CreateCall(ctx.fn_getFacts,
                               {ctx.dbReference, B.getInt32(ctx.orderEnumValue(order))}, "facts");

    // FactsSegment::Scan* scan = rdf3x_scan_create_hinted(this)
    auto *scan = emitScanCreate(ctx, this);

    // if (scan->first(facts))
    auto *didFirst = B.CreateCall(ctx.fn_first_with_bounds, {scan, facts, stop1, B.getInt32(0), B.getInt32(0)},
                                  "did_first");

    auto *ifCheckBB = llvm::BasicBlock::Create(ctx.llvmCtx, "if.check.scan", ctx.queryFn);
    auto *innerLoopBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.loop.scan", ctx.queryFn);
    auto *innerLatchBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.latch.scan", ctx.queryFn);
    auto *nextPageBB = llvm::BasicBlock::Create(ctx.llvmCtx, "next.page.scan", ctx.queryFn);
    auto *ifFalseBB = llvm::BasicBlock::Create(ctx.llvmCtx, "if.false", ctx.queryFn);

    B.CreateBr(ifCheckBB);

    // --- if (didFirst): get initial pos/posLimit BEFORE branching ---
    B.SetInsertPoint(ifCheckBB);
    auto *initPos = B.CreateCall(ctx.fn_getPosFactSegment, {scan}, "init_pos");
    auto *initPosLimit = B.CreateCall(ctx.fn_getPosLimitFactSegment, {scan}, "init_pos_limit");
    B.CreateCondBr(didFirst, innerLoopBB, ctx.exitBB);

    // --- inner loop header ---
    B.SetInsertPoint(innerLoopBB);
    auto *posPtr = B.CreatePHI(ctx.ptr(), 3, "pos");
    auto *posLimitPtr = B.CreatePHI(ctx.ptr(), 3, "pos_limit");

    // incoming from ifCheckBB (first iteration)
    posPtr->addIncoming(initPos, ifCheckBB);
    posLimitPtr->addIncoming(initPosLimit, ifCheckBB);

    llvm::Value *value1Cmp = B.CreateLoad(ctx.i32(), posPtr, "v1");
    B.CreateCondBr(B.CreateICmpUGT(value1Cmp, stop1, "test"), ctx.exitBB, ifFalseBB);

    B.SetInsertPoint(ifFalseBB);
    // --- load values directly from pos ---
    ctx.values[value2] = B.CreateLoad(ctx.i32(),
                                      B.CreateGEP(ctx.i32(), posPtr, B.getInt32(1), "ptr.v2"), "v2");
    ctx.values[value3] = B.CreateLoad(ctx.i32(),
                                      B.CreateGEP(ctx.i32(), posPtr, B.getInt32(2), "ptr.v3"), "v3");
    ctx.tuple_count = B.getInt32(1);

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
    auto *hasMore = B.CreateCall(ctx.fn_readNextPage, {scan}, "has_more");
    auto *newPos = B.CreateCall(ctx.fn_getPosFactSegment, {scan}, "pos.new");
    auto *newPosLimit = B.CreateCall(ctx.fn_getPosLimitFactSegment, {scan}, "pos_limit.new");

    // incoming from nextPageBB (after page flip)
    posPtr->addIncoming(newPos, nextPageBB);
    posLimitPtr->addIncoming(newPosLimit, nextPageBB);

    B.CreateCondBr(hasMore, innerLoopBB, ctx.exitBB);

    // --- exit ---
    B.SetInsertPoint(ctx.exitBB);
    B.CreateCall(ctx.fn_destroy, {scan});
}

void IndexScan::ScanPrefix1::consume(IRCompilationContext &ctx) {
}

//---------------------------------------------------------------------------
unsigned IndexScan::ScanPrefix1Filter3::first()
// Produce the first tuple
{
    observedOutputCardinality = 0;
    stop1 = value1->value;
    filter3 = value3->value;
    if (!scan.first(facts, stop1, 0, 0))
        return false;
    if (scan.getValue1() > stop1)
        return false;
    if (scan.getValue3() != filter3)
        return next();
    value2->value = scan.getValue2();
    observedOutputCardinality++;
    return 1;
}

//---------------------------------------------------------------------------
unsigned IndexScan::ScanPrefix1Filter3::next()
// Produce the next tuple
{
    while (true) {
        if (!scan.next())
            return false;
        if (scan.getValue1() > stop1)
            return false;
        if (scan.getValue3() != filter3)
            continue;
        value2->value = scan.getValue2();
        observedOutputCardinality++;
        return 1;
    }
}

void IndexScan::ScanPrefix1Filter3::produce(IRCompilationContext &ctx) {
    auto &B = ctx.B;

    llvm::Value *stop1 = B.getInt32(value1->value);
    llvm::Value *filter3 = B.getInt32(value3->value);

    auto *facts = B.CreateCall(ctx.fn_getFacts,
                               {ctx.dbReference, B.getInt32(ctx.orderEnumValue(order))}, "facts");
    auto *scan = emitScanCreate(ctx, this);
    auto *didFirst = B.CreateCall(ctx.fn_first_with_bounds, {scan, facts, stop1, B.getInt32(0), B.getInt32(0)},
                                  "did_first");

    auto *ifCheckBB = llvm::BasicBlock::Create(ctx.llvmCtx, "if.check.scan", ctx.queryFn);
    auto *innerLoopBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.loop.scan", ctx.queryFn);
    auto *stopFalseBB = llvm::BasicBlock::Create(ctx.llvmCtx, "if.false", ctx.queryFn);
    auto *filterMatchBB = llvm::BasicBlock::Create(ctx.llvmCtx, "filter.match", ctx.queryFn);
    auto *innerLatchBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.latch.scan", ctx.queryFn);
    auto *nextPageBB = llvm::BasicBlock::Create(ctx.llvmCtx, "next.page.scan", ctx.queryFn);

    B.CreateBr(ifCheckBB);

    B.SetInsertPoint(ifCheckBB);
    auto *initPos = B.CreateCall(ctx.fn_getPosFactSegment, {scan}, "init_pos");
    auto *initPosLimit = B.CreateCall(ctx.fn_getPosLimitFactSegment, {scan}, "init_pos_limit");
    B.CreateCondBr(didFirst, innerLoopBB, ctx.exitBB);

    B.SetInsertPoint(innerLoopBB);
    auto *posPtr = B.CreatePHI(ctx.ptr(), 3, "pos");
    auto *posLimitPtr = B.CreatePHI(ctx.ptr(), 3, "pos_limit");
    posPtr->addIncoming(initPos, ifCheckBB);
    posLimitPtr->addIncoming(initPosLimit, ifCheckBB);

    auto *v1 = B.CreateLoad(ctx.i32(), posPtr, "v1");
    B.CreateCondBr(B.CreateICmpUGT(v1, stop1, "v1_gt_stop1"), ctx.exitBB, stopFalseBB);

    B.SetInsertPoint(stopFalseBB);
    auto *v3 = B.CreateLoad(ctx.i32(), B.CreateGEP(ctx.i32(), posPtr, B.getInt32(2), "ptr.v3"), "v3");
    B.CreateCondBr(B.CreateICmpEQ(v3, filter3, "filter3_ok"), filterMatchBB, innerLatchBB);

    B.SetInsertPoint(filterMatchBB);
    ctx.values[value2] = B.CreateLoad(ctx.i32(), B.CreateGEP(ctx.i32(), posPtr, B.getInt32(1), "ptr.v2"), "v2");
    ctx.tuple_count = B.getInt32(1);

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
    auto *hasMore = B.CreateCall(ctx.fn_readNextPage, {scan}, "has_more");
    auto *newPos = B.CreateCall(ctx.fn_getPosFactSegment, {scan}, "pos.new");
    auto *newPosLimit = B.CreateCall(ctx.fn_getPosLimitFactSegment, {scan}, "pos_limit.new");
    posPtr->addIncoming(newPos, nextPageBB);
    posLimitPtr->addIncoming(newPosLimit, nextPageBB);

    B.CreateCondBr(hasMore, innerLoopBB, ctx.exitBB);

    B.SetInsertPoint(ctx.exitBB);
    B.CreateCall(ctx.fn_destroy, {scan});
}

void IndexScan::ScanPrefix1Filter3::consume(IRCompilationContext &ctx) {
}

//---------------------------------------------------------------------------
unsigned IndexScan::ScanPrefix12::first()
// Produce the first tuple
{
    observedOutputCardinality = 0;
    stop1 = value1->value;
    stop2 = value2->value;
    if (!scan.first(facts, stop1, stop2, 0))
        return false;
    if ((scan.getValue1() > stop1) ||
        ((scan.getValue1() == stop1) && (scan.getValue2() > stop2)))
        return false;
    value3->value = scan.getValue3();
    observedOutputCardinality++;
    return 1;
}

//---------------------------------------------------------------------------
unsigned IndexScan::ScanPrefix12::next()
// Produce the next tuple
{
    if (!scan.next())
        return false;
    if ((scan.getValue1() > stop1) ||
        ((scan.getValue1() == stop1) && (scan.getValue2() > stop2)))
        return false;
    value3->value = scan.getValue3();
    observedOutputCardinality++;
    return 1;
}

void IndexScan::ScanPrefix12::produce(IRCompilationContext &ctx) {
    auto &B = ctx.B;

    llvm::Value *stop1 = B.getInt32(value1->value);
    llvm::Value *stop2 = B.getInt32(value2->value);

    // getFacts
    auto *facts = B.CreateCall(ctx.fn_getFacts,
                               {ctx.dbReference, B.getInt32(ctx.orderEnumValue(order))}, "facts");

    // FactsSegment::Scan* scan = rdf3x_scan_create_hinted(this)
    auto *scan = emitScanCreate(ctx, this);

    // if (scan->first(facts))
    auto *didFirst = B.CreateCall(ctx.fn_first_with_bounds, {
                                      scan, facts, stop1, stop2,
                                      B.getInt32(0)
                                  }, "did_first");

    auto *ifCheckBB = llvm::BasicBlock::Create(ctx.llvmCtx, "if.check.scan", ctx.queryFn);
    auto *innerLoopBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.loop.scan", ctx.queryFn);
    auto *ifFalseBB = llvm::BasicBlock::Create(ctx.llvmCtx, "if.false", ctx.queryFn);
    auto *innerLatchBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.latch.scan", ctx.queryFn);
    auto *nextPageBB = llvm::BasicBlock::Create(ctx.llvmCtx, "next.page.scan", ctx.queryFn);

    B.CreateBr(ifCheckBB);

    // --- if (didFirst): get initial pos/posLimit BEFORE branching ---
    B.SetInsertPoint(ifCheckBB);
    auto *initPos = B.CreateCall(ctx.fn_getPosFactSegment, {scan}, "init_pos");
    auto *initPosLimit = B.CreateCall(ctx.fn_getPosLimitFactSegment, {scan}, "init_pos_limit");
    B.CreateCondBr(didFirst, innerLoopBB, ctx.exitBB);

    // --- inner loop header ---
    B.SetInsertPoint(innerLoopBB);
    auto *posPtr = B.CreatePHI(ctx.ptr(), 3, "pos");
    auto *posLimitPtr = B.CreatePHI(ctx.ptr(), 3, "pos_limit");

    // incoming from ifCheckBB (first iteration)
    posPtr->addIncoming(initPos, ifCheckBB);
    posLimitPtr->addIncoming(initPosLimit, ifCheckBB);

    llvm::Value *value1Cmp = B.CreateLoad(ctx.i32(), posPtr, "v1");
    llvm::Value *value2Cmp = B.CreateLoad(ctx.i32(), B.CreateGEP(ctx.i32(), posPtr, B.getInt32(1), "ptr.v3"), "v3");
    llvm::Value *value1GTstop1 = B.CreateICmpUGT(value1Cmp, stop1, "test");
    llvm::Value *value1EQstop1 = B.CreateICmpEQ(value1Cmp, stop1, "test");
    llvm::Value *value2GTstop2 = B.CreateICmpUGT(value2Cmp, stop2, "test");
    llvm::Value *value1GTstop1OrEQstop1AndValue2GTstop2 = B.CreateOr(value1GTstop1,
                                                                     B.CreateAnd(value1EQstop1, value2GTstop2), "test");
    B.CreateCondBr(value1GTstop1OrEQstop1AndValue2GTstop2, ctx.exitBB, ifFalseBB);

    B.SetInsertPoint(ifFalseBB);
    // --- load values directly from pos ---
    ctx.values[value3] = B.CreateLoad(ctx.i32(),
                                      B.CreateGEP(ctx.i32(), posPtr, B.getInt32(2), "ptr.v3"), "v3");
    ctx.tuple_count = B.getInt32(1);

    parent->consume(ctx);

    if (!B.GetInsertBlock()->getTerminator())
        B.CreateBr(innerLatchBB);

    B.SetInsertPoint(innerLatchBB);
    auto *nextPos = B.CreateGEP(ctx.i32(), posPtr, B.getInt32(3), "pos.next");
    auto *pageExhausted = B.CreateICmpUGE(nextPos, posLimitPtr, "page_exhausted");
    B.CreateCondBr(pageExhausted, nextPageBB, innerLoopBB);

    // incoming from innerLatchBB (normal increment, posLimit unchanged)
    posPtr->addIncoming(nextPos, innerLatchBB);
    posLimitPtr->addIncoming(posLimitPtr, innerLatchBB);

    // --- next page: reload pos/posLimit after page flip ---
    B.SetInsertPoint(nextPageBB);
    auto *hasMore = B.CreateCall(ctx.fn_readNextPage, {scan}, "has_more");
    auto *newPos = B.CreateCall(ctx.fn_getPosFactSegment, {scan}, "pos.new");
    auto *newPosLimit = B.CreateCall(ctx.fn_getPosLimitFactSegment, {scan}, "pos_limit.new");

    // incoming from nextPageBB (after page flip)
    posPtr->addIncoming(newPos, nextPageBB);
    posLimitPtr->addIncoming(newPosLimit, nextPageBB);

    B.CreateCondBr(hasMore, innerLoopBB, ctx.exitBB);

    // --- exit ---
    B.SetInsertPoint(ctx.exitBB);
    B.CreateCall(ctx.fn_destroy, {scan});
}

void IndexScan::ScanPrefix12::consume(IRCompilationContext &ctx) {
}

//---------------------------------------------------------------------------
unsigned IndexScan::ScanPrefix123::first()
// Produce the first tuple
{
    observedOutputCardinality = 0;
    stop1 = value1->value;
    stop2 = value2->value;
    stop3 = value3->value;
    if (!scan.first(facts, stop1, stop2, stop3))
        return false;
    if ((scan.getValue1() > stop1) ||
        ((scan.getValue1() == stop1) &&
         ((scan.getValue2() > stop2) ||
          ((scan.getValue2() == stop2) && (scan.getValue3() > stop3)))))
        return false;
    observedOutputCardinality++;
    return 1;
}

//---------------------------------------------------------------------------
unsigned IndexScan::ScanPrefix123::next()
// Produce the next tuple
{
    if (!scan.next())
        return false;
    if ((scan.getValue1() > stop1) ||
        ((scan.getValue1() == stop1) &&
         ((scan.getValue2() > stop2) ||
          ((scan.getValue2() == stop2) && (scan.getValue3() > stop3)))))
        return false;
    observedOutputCardinality++;
    return 1;
}

//---------------------------------------------------------------------------
void IndexScan::ScanPrefix123::produce(IRCompilationContext &ctx) {
    auto &B = ctx.B;

    llvm::Value *stop1 = B.getInt32(value1->value);
    llvm::Value *stop2 = B.getInt32(value2->value);
    llvm::Value *stop3 = B.getInt32(value3->value);

    auto *facts = B.CreateCall(ctx.fn_getFacts,
                               {ctx.dbReference, B.getInt32(ctx.orderEnumValue(order))}, "facts");
    auto *scan = emitScanCreate(ctx, this);
    auto *didFirst = B.CreateCall(ctx.fn_first_with_bounds, {scan, facts, stop1, stop2, stop3},
                                  "did_first");

    auto *ifCheckBB = llvm::BasicBlock::Create(ctx.llvmCtx, "if.check.scan", ctx.queryFn);
    auto *innerLoopBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.loop.scan", ctx.queryFn);
    auto *ifFalseBB = llvm::BasicBlock::Create(ctx.llvmCtx, "if.false", ctx.queryFn);
    auto *innerLatchBB = llvm::BasicBlock::Create(ctx.llvmCtx, "inner.latch.scan", ctx.queryFn);
    auto *nextPageBB = llvm::BasicBlock::Create(ctx.llvmCtx, "next.page.scan", ctx.queryFn);

    B.CreateBr(ifCheckBB);

    B.SetInsertPoint(ifCheckBB);
    auto *initPos = B.CreateCall(ctx.fn_getPosFactSegment, {scan}, "init_pos");
    auto *initPosLimit = B.CreateCall(ctx.fn_getPosLimitFactSegment, {scan}, "init_pos_limit");
    B.CreateCondBr(didFirst, innerLoopBB, ctx.exitBB);

    B.SetInsertPoint(innerLoopBB);
    auto *posPtr = B.CreatePHI(ctx.ptr(), 3, "pos");
    auto *posLimitPtr = B.CreatePHI(ctx.ptr(), 3, "pos_limit");
    posPtr->addIncoming(initPos, ifCheckBB);
    posLimitPtr->addIncoming(initPosLimit, ifCheckBB);

    // v1>stop1 || (v1==stop1 && (v2>stop2 || (v2==stop2 && v3>stop3)))
    auto *v1 = B.CreateLoad(ctx.i32(), posPtr, "v1");
    auto *v2 = B.CreateLoad(ctx.i32(), B.CreateGEP(ctx.i32(), posPtr, B.getInt32(1), "ptr.v2"), "v2");
    auto *v3 = B.CreateLoad(ctx.i32(), B.CreateGEP(ctx.i32(), posPtr, B.getInt32(2), "ptr.v3"), "v3");
    llvm::Value *v1GTstop1 = B.CreateICmpUGT(v1, stop1, "v1_gt_stop1");
    llvm::Value *v1EQstop1 = B.CreateICmpEQ(v1, stop1, "v1_eq_stop1");
    llvm::Value *v2GTstop2 = B.CreateICmpUGT(v2, stop2, "v2_gt_stop2");
    llvm::Value *v2EQstop2 = B.CreateICmpEQ(v2, stop2, "v2_eq_stop2");
    llvm::Value *v3GTstop3 = B.CreateICmpUGT(v3, stop3, "v3_gt_stop3");
    llvm::Value *v2Overshoot = B.CreateOr(v2GTstop2, B.CreateAnd(v2EQstop2, v3GTstop3), "v2_overshoot");
    llvm::Value *outOfBounds = B.CreateOr(v1GTstop1, B.CreateAnd(v1EQstop1, v2Overshoot), "out_of_bounds");
    B.CreateCondBr(outOfBounds, ctx.exitBB, ifFalseBB);

    B.SetInsertPoint(ifFalseBB);
    ctx.tuple_count = B.getInt32(1);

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
    auto *hasMore = B.CreateCall(ctx.fn_readNextPage, {scan}, "has_more");
    auto *newPos = B.CreateCall(ctx.fn_getPosFactSegment, {scan}, "pos.new");
    auto *newPosLimit = B.CreateCall(ctx.fn_getPosLimitFactSegment, {scan}, "pos_limit.new");
    posPtr->addIncoming(newPos, nextPageBB);
    posLimitPtr->addIncoming(newPosLimit, nextPageBB);

    B.CreateCondBr(hasMore, innerLoopBB, ctx.exitBB);

    B.SetInsertPoint(ctx.exitBB);
    B.CreateCall(ctx.fn_destroy, {scan});
}

void IndexScan::ScanPrefix123::consume(IRCompilationContext &ctx) {
}

//---------------------------------------------------------------------------

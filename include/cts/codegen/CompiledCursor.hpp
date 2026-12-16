#pragma once
#include "IRCompilationContext.hpp"
#include <vector>
#include <utility>
#include <memory>

class Register;

//---------------------------------------------------------------------------
// Cursor-mode codegen state. A MergeJoin whose inputs are sorted index scans
// drives them through inlined cursors instead of materializing one side.
// All tuple state lives in entry-block allocas (mem2reg promotes them), so
// the merge loop can read it across basic blocks.
//---------------------------------------------------------------------------
struct CompiledCursor {
    /// i1: the cursor currently holds a tuple
    llvm::AllocaInst *valid = nullptr;
    /// i32: the sort-key column (first unbound column in index order)
    llvm::AllocaInst *key = nullptr;
    /// i32 tuple multiplicity; null means 1 (non-aggregated scans)
    llvm::AllocaInst *count = nullptr;
    /// Remaining unbound output columns, in index order
    std::vector<std::pair<Register *, llvm::AllocaInst *> > tail;
    /// unsigned* slot read by the segment scan's hint: storing a key here
    /// makes the next page miss re-descend the B-tree to that key (skip)
    llvm::Value *seekTarget = nullptr;
    /// The hinted scan wrapper (owner object, passed to destroy)
    llvm::Value *handle = nullptr;
    /// The segment Scan* inside the wrapper
    llvm::Value *scan = nullptr;
    /// Page iteration state: current triple and page end
    llvm::AllocaInst *pos = nullptr, *posLimit = nullptr;
};

//---------------------------------------------------------------------------
// Anything that can be driven as an inlined cursor: it knows how to emit code
// that positions itself on the first tuple (open), advances by one tuple
// (step), and releases its resources (destroy), maintaining the CompiledCursor
// state as it goes.
//
// Two implementations exist: ScanCursorEmitter below, over a sorted segment
// scan, and a file-local one in MergeJoin.cpp over a materialized buffer.
// Having both lets the merge join keep a single probe implementation whether
// or not its build side had to be materialized.
//---------------------------------------------------------------------------
struct CursorEmitter {
    virtual ~CursorEmitter() {}

    /// Position on the first tuple and load it into `cur`
    virtual void open(IRCompilationContext &ctx, CompiledCursor &cur) = 0;
    /// Advance one tuple; clears cur.valid when exhausted
    virtual void step(IRCompilationContext &ctx, CompiledCursor &cur) = 0;
    /// Release whatever open() allocated
    virtual void destroy(IRCompilationContext &ctx, CompiledCursor &cur) = 0;
};

//---------------------------------------------------------------------------
// Emits open/step/close for a cursor over one sorted segment scan. The three
// scan operators configure this with their column count, bound pattern and
// runtime helpers; the emitted code is the same page-walk the push-mode
// produce() variants generate, just driven from the caller's loop.
//---------------------------------------------------------------------------
struct ScanCursorEmitter : CursorEmitter {
    /// Number of value columns in the segment triple (1..3)
    unsigned columns = 0;
    /// Does the triple carry a trailing count column?
    bool hasCount = false;

    llvm::Function *fnCreateHinted = nullptr, *fnDestroyHinted = nullptr,
                   *fnHintedScan = nullptr, *fnHintedTargets = nullptr;
    llvm::Function *fnFirstWithBounds = nullptr, *fnReadNextPage = nullptr,
                   *fnGetPos = nullptr, *fnGetPosLimit = nullptr;
    /// Segment lookup: getFacts-style helper plus the DataOrder enum value
    llvm::Function *fnGetFacts = nullptr;
    unsigned orderVal = 0;

    /// Per column: output register, boundness, and codegen-time bound value
    Register *regs[3] = {nullptr, nullptr, nullptr};
    bool bound[3] = {false, false, false};
    unsigned boundVal[3] = {0, 0, 0};

    unsigned keyColumn() const {
        unsigned c = 0;
        while (c < columns && bound[c]) c++;
        return c;
    }

    /// Bounds must form a prefix, a key column must exist, and the requested
    /// key/tail registers must map onto the unbound columns.
    bool supports(Register *key, const std::vector<Register *> &tail) const {
        unsigned k = keyColumn();
        if (k == columns || regs[k] != key)
            return false;
        for (unsigned c = k + 1; c < columns; c++)
            if (bound[c])
                return false;
        for (Register *r: tail) {
            bool found = false;
            for (unsigned c = k + 1; c < columns; c++)
                if (regs[c] == r)
                    found = true;
            if (!found)
                return false;
        }
        return true;
    }

    /// Free the hinted scan wrapper
    void destroy(IRCompilationContext &ctx, CompiledCursor &cur) override {
        ctx.B.CreateCall(fnDestroyHinted, {cur.handle});
    }

    /// Create the hinted scan, position it on the first tuple of the bound
    /// region, and load that tuple into the cursor allocas.
    void open(IRCompilationContext &ctx, CompiledCursor &cur) override {
        auto &B = ctx.B;
        unsigned k = keyColumn();

        auto *facts = B.CreateCall(
            fnGetFacts, {ctx.dbReference, B.getInt32(orderVal)}, "cur_facts");

        // Hand the scan's registers to the hint so it can skip on their
        // selection domains too, not just on the merge partner's key.
        std::vector<llvm::Value *> createArgs;
        for (unsigned c = 0; c < columns; c++)
            createArgs.push_back(B.CreateIntToPtr(
                llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx.llvmCtx),
                                       reinterpret_cast<uintptr_t>(regs[c])),
                ctx.ptr()));
        cur.handle = B.CreateCall(fnCreateHinted, createArgs, "cur_handle");
        cur.scan = B.CreateCall(fnHintedScan, {cur.handle}, "cur_scan");
        auto *targets = B.CreateCall(fnHintedTargets, {cur.handle}, "cur_targets");

        // Fix the bound prefix in the hint so B-tree skips stay inside the region
        for (unsigned c = 0; c < columns; c++)
            if (bound[c])
                B.CreateStore(B.getInt32(boundVal[c]),
                              B.CreateGEP(ctx.i32(), targets, B.getInt32(c)));
        cur.seekTarget = B.CreateGEP(ctx.i32(), targets, B.getInt32(k), "cur_seek_slot");

        cur.valid = ctx.allocaInEntry(ctx.i1(), "cur_valid");
        cur.key = ctx.allocaInEntry(ctx.i32(), "cur_key");
        if (hasCount)
            cur.count = ctx.allocaInEntry(ctx.i32(), "cur_count");
        cur.pos = ctx.allocaInEntry(ctx.ptr(), "cur_pos");
        cur.posLimit = ctx.allocaInEntry(ctx.ptr(), "cur_pos_limit");
        cur.tail.clear();
        for (unsigned c = k + 1; c < columns; c++)
            if (!bound[c])
                cur.tail.push_back({regs[c], ctx.allocaInEntry(ctx.i32(), "cur_col")});

        std::vector<llvm::Value *> args = {cur.scan, facts};
        for (unsigned c = 0; c < columns; c++)
            args.push_back(B.getInt32(bound[c] ? boundVal[c] : 0));
        auto *did = B.CreateCall(fnFirstWithBounds, args, "cur_did_first");

        auto L = ctx.fresh({"cur_open_load", "cur_open_done"});
        auto *loadBB = llvm::BasicBlock::Create(ctx.llvmCtx, L[0], ctx.queryFn);
        auto *doneBB = llvm::BasicBlock::Create(ctx.llvmCtx, L[1], ctx.queryFn);
        B.CreateStore(B.getInt1(false), cur.valid);
        // Keep the key defined even when the scan positions on nothing: the
        // merge probe reads it branchlessly alongside the valid flag.
        B.CreateStore(B.getInt32(0), cur.key);
        if (hasCount)
            B.CreateStore(B.getInt32(0), cur.count);
        B.CreateCondBr(did, loadBB, doneBB);

        B.SetInsertPoint(loadBB);
        B.CreateStore(B.CreateCall(fnGetPos, {cur.scan}), cur.pos);
        B.CreateStore(B.CreateCall(fnGetPosLimit, {cur.scan}), cur.posLimit);
        emitLoad(ctx, cur);
        B.CreateBr(doneBB);

        B.SetInsertPoint(doneBB);
    }

    /// Advance one tuple: step within the page, or flip pages (where the
    /// hint gets consulted and long skips happen).
    void step(IRCompilationContext &ctx, CompiledCursor &cur) override {
        auto &B = ctx.B;
        unsigned stride = columns + (hasCount ? 1 : 0);

        auto L = ctx.fresh({"cur_step_page", "cur_step_reload", "cur_step_load",
                            "cur_step_end", "cur_step_done"});
        auto *fn = ctx.queryFn;
        auto *pageBB = llvm::BasicBlock::Create(ctx.llvmCtx, L[0], fn);
        auto *reloadBB = llvm::BasicBlock::Create(ctx.llvmCtx, L[1], fn);
        auto *loadBB = llvm::BasicBlock::Create(ctx.llvmCtx, L[2], fn);
        auto *endBB = llvm::BasicBlock::Create(ctx.llvmCtx, L[3], fn);
        auto *doneBB = llvm::BasicBlock::Create(ctx.llvmCtx, L[4], fn);

        auto *pos = B.CreateLoad(ctx.ptr(), cur.pos);
        auto *next = B.CreateGEP(ctx.i32(), pos, B.getInt32(stride), "cur_next");
        B.CreateStore(next, cur.pos);
        auto *limit = B.CreateLoad(ctx.ptr(), cur.posLimit);
        B.CreateCondBr(B.CreateICmpULT(next, limit), loadBB, pageBB);

        B.SetInsertPoint(pageBB);
        auto *hasMore = B.CreateCall(fnReadNextPage, {cur.scan}, "cur_has_more");
        B.CreateCondBr(hasMore, reloadBB, endBB);

        B.SetInsertPoint(reloadBB);
        B.CreateStore(B.CreateCall(fnGetPos, {cur.scan}), cur.pos);
        B.CreateStore(B.CreateCall(fnGetPosLimit, {cur.scan}), cur.posLimit);
        B.CreateBr(loadBB);

        B.SetInsertPoint(loadBB);
        emitLoad(ctx, cur);
        B.CreateBr(doneBB);

        B.SetInsertPoint(endBB);
        B.CreateStore(B.getInt1(false), cur.valid);
        B.CreateBr(doneBB);

        B.SetInsertPoint(doneBB);
    }

private:
    /// Load the triple under pos into the cursor allocas. The tuple is only
    /// valid while the bound prefix still matches: the first mismatch marks
    /// the end of the region (inputs are sorted).
    void emitLoad(IRCompilationContext &ctx, CompiledCursor &cur) {
        auto &B = ctx.B;
        auto *pos = B.CreateLoad(ctx.ptr(), cur.pos, "cur_pos_v");

        llvm::Value *v[3] = {nullptr, nullptr, nullptr};
        for (unsigned c = 0; c < columns; c++)
            v[c] = B.CreateLoad(ctx.i32(),
                                B.CreateGEP(ctx.i32(), pos, B.getInt32(c)));

        llvm::Value *ok = B.getInt1(true);
        for (unsigned c = 0; c < columns; c++)
            if (bound[c])
                ok = B.CreateAnd(ok, B.CreateICmpEQ(v[c], B.getInt32(boundVal[c])));

        unsigned k = keyColumn();
        B.CreateStore(v[k], cur.key);
        unsigned t = 0;
        for (unsigned c = k + 1; c < columns; c++)
            if (!bound[c])
                B.CreateStore(v[c], cur.tail[t++].second);
        if (hasCount)
            B.CreateStore(B.CreateLoad(ctx.i32(),
                                       B.CreateGEP(ctx.i32(), pos, B.getInt32(columns))),
                          cur.count);
        B.CreateStore(ok, cur.valid);
    }
};

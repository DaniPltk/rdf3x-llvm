#pragma once
#include "IRCompilationContext.hpp"

struct PipelineScope {
    IRCompilationContext &ctx;
    llvm::BasicBlock *saved;
    llvm::BasicBlock *doneBB;

    PipelineScope(IRCompilationContext &ctx, const std::string &name)
        : ctx(ctx), saved(ctx.exitBB) {
        doneBB = llvm::BasicBlock::Create(ctx.llvmCtx, name, ctx.queryFn);
        ctx.exitBB = doneBB;
    }
    ~PipelineScope() { ctx.exitBB = saved; }
};
#pragma once

#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/BasicBlock.h>
#include <llvm/IR/Value.h>
#include <llvm/IR/Verifier.h>

#include <map>
#include <string>

#include "rts/database/Database.hpp"

struct Register;

// Operators call ctx.B.Create*() directly for all codegen.
struct IRCompilationContext {
    // Important LLVM objects that needs to be passed
    llvm::LLVMContext &llvmCtx;
    // Only one Module is required since we only translate one unit
    llvm::Module &mod;
    // IRBuilder for emitting the llvm-ir instructions
    llvm::IRBuilder<> &B;

    // Entry function (we only have one function)
    llvm::Function *queryFn = nullptr; // set by ResultsPrinter::produce
    llvm::Value *runtimeOpaque = nullptr; // the void* parameter to the runtime object to access important values
    llvm::BasicBlock *exitBB = nullptr; // shared exit / ret void
    llvm::CallInst *dbReference = nullptr;

    // Pointer to external function declarations
    llvm::Function *fn_getDb;
    llvm::Function *fn_compareIds;
    llvm::Function *fn_compareIdStr;
    llvm::Function *fn_idToDouble;
    llvm::Function *fn_lookupId;
    llvm::Function *fn_regexMatch;

    // Functions for implementing MergeJoin
    llvm::Function *fnClear,*fnAppend,*fnSize,*fnBase;
    // the same, over the MergeJoin group buffer
    llvm::Function *fnGClear,*fnGAppend,*fnGBase;

    // Functions for implementing Sort
    llvm::Function *fnSortClear,*fnSortAppend,*fnSortRun,*fnSortSize,*fnSortBase;

    // Functions for IndexScan over FactsSegment
    llvm::Function *fn_getFacts;
    llvm::Function *fn_create;
    llvm::Function *fn_create_hinted;
    llvm::Function *fn_destroy;
    llvm::Function *fn_close;
    llvm::Function *fn_first;
    llvm::Function *fn_first_with_bounds;
    llvm::Function *fn_readNextPage;
    llvm::Function *fn_getPosFactSegment;
    llvm::Function *fn_getPosLimitFactSegment;

    // Functions for IndexScan over AggregatedFactSegment
    llvm::Function *fn_getAggregatedFacts;
    llvm::Function *fn_createAggregated;
    llvm::Function *fn_createAggregated_hinted;
    llvm::Function *fn_destroyAggregated;
    llvm::Function *fn_aggregatedClose;
    llvm::Function *fn_aggregatedFirst;
    llvm::Function *fn_aggregatedFirstWithBounds;
    llvm::Function *fn_readNextPageAggregated;
    llvm::Function *fn_getPosAggregatedFactSegment;
    llvm::Function *fn_getPosLimitAggregatedFactSegment;

    // Functions for IndexScan over FullyAggregatedFactSegment
    llvm::Function *fn_getFullyAggregatedFacts;
    llvm::Function *fn_createFullyAggregated;
    llvm::Function *fn_createFullyAggregated_hinted;
    llvm::Function *fn_destroyFullyAggregated;
    llvm::Function *fn_fullyAggregatedClose;
    llvm::Function *fn_fullyAggregatedFirst;
    llvm::Function *fn_fullyAggregatedFirstWithBounds;
    llvm::Function *fn_readNextPageFullyAggregated;
    llvm::Function *fn_getPosFullyAggregatedFactSegment;
    llvm::Function *fn_getPosLimitFullyAggregatedFactSegment;

    // Operators write here (bind) and read from here (consume).
    std::map<Register *, llvm::Value *> values;

    llvm::Value *tuple_count;

    std::vector<std::string> fresh(std::initializer_list<std::string> prefix) {
        static int uid = 0;

        std::vector<std::string> labels;
        for (std::string value: prefix) {
            labels.push_back(value + "_" + std::to_string(uid));
        }

        ++uid;
        return labels;
    }

    // Alloca in the entry block — required for mem2reg to promote it.
    llvm::AllocaInst *allocaInEntry(llvm::Type *ty, const llvm::Twine &name = "") {
        llvm::IRBuilder<> eb(&queryFn->getEntryBlock(),
                             queryFn->getEntryBlock().begin());
        return eb.CreateAlloca(ty, nullptr, name);
    }

    // Declare an external function, or return the existing declaration.
    llvm::Function *declare(llvm::StringRef name,
                            llvm::Type *retTy,
                            llvm::ArrayRef<llvm::Type *> argTys,
                            bool isVarArg = false) {
        // add this
        if (auto *f = mod.getFunction(name)) return f;
        auto *ft = llvm::FunctionType::get(retTy, argTys, isVarArg);
        return llvm::Function::Create(ft,
                                      llvm::Function::ExternalLinkage, name, mod);
    }

    static unsigned orderEnumValue(Database::DataOrder o) {
        switch (o) {
            case Database::Order_Subject_Predicate_Object:
                return 0;
            case Database::Order_Subject_Object_Predicate:
                return 1;
            case Database::Order_Object_Predicate_Subject:
                return 2;
            case Database::Order_Object_Subject_Predicate:
                return 3;
            case Database::Order_Predicate_Subject_Object:
                return 4;
            case Database::Order_Predicate_Object_Subject:
                return 5;
        }
        return 0;
    }

    // Type shorthands so produce/consume aren't cluttered with getInt32Ty(…).
    llvm::Type *i1() { return llvm::Type::getInt1Ty(llvmCtx); }
    llvm::Type *i8() { return llvm::Type::getInt8Ty(llvmCtx); }
    llvm::Type *i32() { return llvm::Type::getInt32Ty(llvmCtx); }
    llvm::Type *dbl() { return llvm::Type::getDoubleTy(llvmCtx); }
    llvm::Type *voidT() { return llvm::Type::getVoidTy(llvmCtx); }

    llvm::Type *ptr() {
        return llvm::PointerType::getUnqual(i32());
    }
};

#include <memory>
#include <llvm/Config/llvm-config.h>   // LLVM_VERSION_MAJOR, for the API differences below
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>

#include "cts/codegen/CodeGen.hpp"
#include "cts/infra/QueryGraph.hpp"
#include "cts/parser/SPARQLLexer.hpp"
#include "cts/parser/SPARQLParser.hpp"
#include "cts/plangen/PlanGen.hpp"
#include "cts/semana/SemanticAnalysis.hpp"
#include "infra/osdep/Timestamp.hpp"
#include "rts/database/Database.hpp"
#include "rts/operator/Operator.hpp"
#include "rts/operator/PlanPrinter.hpp"
#include "rts/runtime/Runtime.hpp"
#include "cts/codegen/IRCompilationContext.hpp"

#ifdef CONFIG_LINEEDITOR
#include "lineeditor/LineInput.hpp"
#endif
#include <fstream>
#include <iostream>
#include <llvm/ExecutionEngine/Orc/LLJIT.h>
#include <llvm/IRReader/IRReader.h>
#include <llvm/Linker/Linker.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Transforms/IPO/GlobalDCE.h>
#include <llvm/Transforms/IPO/ModuleInliner.h>
#include <llvm/Support/SourceMgr.h>
#include <llvm/Target/TargetMachine.h>
#include <unistd.h>
#include "llvm/ExecutionEngine/Orc/ThreadSafeModule.h"
#include "llvm/IR/Verifier.h"
#include "llvm/Support/TargetSelect.h"
using namespace std;
//---------------------------------------------------------------------------
bool smallAddressSpace()
// Is the address space too small?
{
  return sizeof(void *) < 8;
}
//---------------------------------------------------------------------------
static string readInput(istream &in)
// Read a stream into a string
{
  string result;
  while (true) {
    string s;
    getline(in, s);
    result += s;
    if (!in.good())
      break;
    result += '\n';
  }
  return result;
}

static string findRuntimeBitcode()
// Locate the runtime-helper bitcode. $RDF3X_RUNTIME_BC overrides; otherwise
// look next to the executable (the Makefile drops RuntimeHelper.bc into bin/).
{
  if (const char *env = getenv("RDF3X_RUNTIME_BC"))
    return env;
  char exe[4096];
  ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
  if (n <= 0)
    return {};
  exe[n] = 0;
  string path(exe);
  size_t slash = path.rfind('/');
  if (slash == string::npos)
    return {};
  path = path.substr(0, slash + 1) + "RuntimeHelper.bc";
  return access(path.c_str(), R_OK) == 0 ? path : string();
}
//---------------------------------------------------------------------------
static void linkRuntimeBitcode(llvm::Module &mod, llvm::LLVMContext &llvmCtx)
// Link the runtime helpers (RuntimeHelper.cpp compiled to bitcode) into the
// query module before the optimization pipeline runs. Without this every
// rdf3x_* call is an opaque barrier: nothing can be inlined and the optimizer
// must assume each call clobbers all memory.
{
  string path = findRuntimeBitcode();
  if (path.empty()) {
    llvm::errs() << "warning: RuntimeHelper.bc not found, "
                    "runtime calls stay opaque\n";
    return;
  }
  llvm::SMDiagnostic diag;
  std::unique_ptr<llvm::Module> rt = llvm::parseIRFile(path, diag, llvmCtx);
  if (!rt) {
    diag.print("rdf3xcompiler", llvm::errs());
    return;
  }
  rt->setDataLayout(mod.getDataLayout());
  rt->setTargetTriple(mod.getTargetTriple());
  // LinkOnlyNeeded: pull in just the helpers the query references (plus their
  // transitive callees), not the whole runtime.
  if (llvm::Linker::linkModules(mod, std::move(rt),
                                llvm::Linker::Flags::LinkOnlyNeeded)) {
    llvm::errs() << "warning: failed to link " << path << "\n";
    return;
  }

  // The host process already ran static initialization; the initializers that
  // came in with the bitcode (e.g. <iostream>) must not run or be compiled.
  if (auto *ctors = mod.getNamedGlobal("llvm.global_ctors"))
    ctors->eraseFromParent();
  if (auto *dtors = mod.getNamedGlobal("llvm.global_dtors"))
    dtors->eraseFromParent();

  // Internalize the linked definitions so the inliner can absorb them and
  // GlobalDCE drops the leftovers instead of JIT-compiling every helper.
  for (llvm::Function &f : mod)
    if (!f.isDeclaration() && !f.hasAvailableExternallyLinkage() &&
        f.getName() != "query_fn") {
      f.setLinkage(llvm::GlobalValue::InternalLinkage);
      f.setComdat(nullptr);
    }
  for (llvm::GlobalVariable &g : mod.globals())
    if (!g.isDeclaration() && !g.hasLocalLinkage() &&
        !g.hasAvailableExternallyLinkage()) {
      g.setLinkage(llvm::GlobalValue::InternalLinkage);
      g.setComdat(nullptr);
    }
  for (llvm::GlobalAlias &a : mod.aliases())
    a.setLinkage(llvm::GlobalValue::InternalLinkage);
}
//---------------------------------------------------------------------------
static llvm::OptimizationLevel midLevelOptLevel()
// The mid-level (IR) pipeline's optimization level, from $RDF3X_OPT_LEVEL.
//
// Defaults to O2. Compilation costs 60-70ms on every query and is 80% of
// total runtime for the short ones, and most of that is the O2 pipeline
// re-optimizing the linked runtime bitcode. O1 keeps mem2reg/SROA and the
// inliner -- without those the generated code is not merely slower but
// pathological, since every operator's loop state stays in memory -- while
// dropping the expensive loop and vectorization work that a query function
// full of opaque page-walk calls rarely benefits from anyway.
{
  const char *env = getenv("RDF3X_OPT_LEVEL");
  if (!env) return llvm::OptimizationLevel::O2;
  switch (*env) {
    case '0': return llvm::OptimizationLevel::O0;
    case '1': return llvm::OptimizationLevel::O1;
    case '3': return llvm::OptimizationLevel::O3;
    case 's': return llvm::OptimizationLevel::Os;
    case 'z': return llvm::OptimizationLevel::Oz;
    default:  return llvm::OptimizationLevel::O2;
  }
}
//---------------------------------------------------------------------------
static bool interpretInstead(Operator *operatorTree, Plan *plan)
// Run the query through the interpreter instead of compiling it, when
// $RDF3X_INTERPRET_BELOW says the plan is too cheap to be worth compiling.
//
// Compilation is a fixed ~60-70ms; a plan whose execution is a few
// milliseconds can never repay that. The estimated cost is already in the
// plan, so the decision is free. Opt-in: with the variable unset the tool
// always compiles, so benchmarking behaviour is unchanged by default.
{
  const char *env = getenv("RDF3X_INTERPRET_BELOW");
  if ((!env) || (plan->costs >= atof(env)))
    return false;

  auto start = std::chrono::high_resolution_clock::now();
  if (operatorTree->first())
    while (operatorTree->next()) ;
  auto end = std::chrono::high_resolution_clock::now();

  std::cout << "Interpreted (plan costs " << plan->costs << " < "
            << atof(env) << "), compilation skipped\n";
  std::cout << "Execution:       "
            << std::chrono::duration_cast<std::chrono::microseconds>(end - start).count() / 1000
            << " ms  ("
            << std::chrono::duration_cast<std::chrono::microseconds>(end - start).count()
            << " µs)\n";
  return true;
}
//---------------------------------------------------------------------------
static void compileQuery(Database &db, const string &query)
// Evaluate a query
{
  QueryGraph queryGraph;
  {
    // Parse the query
    SPARQLLexer lexer(query);
    SPARQLParser parser(lexer);
    try {
      parser.parse();
    } catch (const SPARQLParser::ParserException &e) {
      cerr << "parse error: " << e.message << endl;
      return;
    }

    // And perform the semantic anaylsis
    try {
      SemanticAnalysis semana(db);
      semana.transform(parser,queryGraph);
    } catch (const SemanticAnalysis::SemanticException& e) {
      cerr << "semantic error: " << e.message << endl;
      return;
    }
    if (queryGraph.knownEmpty()) {
        cout << "<empty result>" << endl;
      return;
    }
  }

  // Run the optimizer
  PlanGen plangen;
  Plan *plan = plangen.translate(db, queryGraph);
  if (!plan) {
    cerr << "internal error plan generation failed" << endl;
    return;
  }

  // Build a physical plan
  Runtime runtime(db);
  Operator *operatorTree =
      CodeGen().translate(runtime, queryGraph, plan, false);

  // For debugging
  DebugPlanPrinter printer(runtime, false);
  operatorTree->print(printer);

  // Cheap plans do not repay a 60-70ms compilation (opt-in, see the function)
  if (interpretInstead(operatorTree, plan)) {
    // Unlike the compiled path -- where the generated code calls
    // rdf3x_scan_destroy on every exit -- interpreted scans hold their
    // BufferReference until the operator is destroyed, and ~BufferManager
    // asserts that every frame was released.
    delete operatorTree;
    return;
  }

  llvm::InitializeNativeTarget();
  llvm::InitializeNativeTargetAsmPrinter();
  // The linked runtime bitcode may contain inline asm (e.g. from atomics in
  // the segment headers); emitting it requires the asm parser.
  llvm::InitializeNativeTargetAsmParser();
  std::unique_ptr<llvm::LLVMContext> llvmCtx = std::make_unique<llvm::LLVMContext>();
  std::unique_ptr<llvm::Module> mod = std::make_unique<llvm::Module>("query", *llvmCtx);
  llvm::IRBuilder<> B(*llvmCtx);

  // IR dumps (before/after optimization) are gated behind RDF3X_DUMP_IR so
  // they do not pollute the timing measurements.
  const bool dumpIR = getenv("RDF3X_DUMP_IR") != nullptr;

  // Create the JIT first: the module needs its data layout / target triple
  // before the optimization passes run, otherwise SROA/GVN/vectorizer are
  // handicapped or skipped entirely.
  auto jtmb = llvm::orc::JITTargetMachineBuilder::detectHost();
  if (!jtmb) {
    llvm::errs() << "Failed to detect host: " << llvm::toString(jtmb.takeError()) << "\n";
    return;
  }
  jtmb->setCodeGenOptLevel(llvm::CodeGenOptLevel::Aggressive);

  // Keep a TargetMachine for the mid-level pipeline: a PassBuilder without
  // one falls back to a generic cost model, so unrolling/vectorization run
  // blind. (The JIT backend builds its own TM from the same JTMB.)
  std::unique_ptr<llvm::TargetMachine> tm;
  if (auto tmOrErr = jtmb->createTargetMachine()) {
    tm = std::move(*tmOrErr);
  } else {
    llvm::errs() << "Failed to create target machine: "
                 << llvm::toString(tmOrErr.takeError()) << "\n";
    return;
  }

  auto jit = llvm::orc::LLJITBuilder()
                 .setJITTargetMachineBuilder(std::move(*jtmb))
                 .create();
  if (!jit) {
    llvm::errs() << "Failed to create JIT: " << llvm::toString(jit.takeError()) << "\n";
    return;
  }
  mod->setDataLayout((*jit)->getDataLayout());
  // LLVM 21 removed Module::setTargetTriple(StringRef); it takes a Triple now,
  // which is what LLJIT::getTargetTriple() already returns. Up to LLVM 20 the
  // string form is the only one there is.
#if LLVM_VERSION_MAJOR >= 21
  mod->setTargetTriple((*jit)->getTargetTriple());
#else
  mod->setTargetTriple((*jit)->getTargetTriple().str());
#endif

  // --- Phase 1: generate the IR (produce/consume over the operator tree) ---
  IRCompilationContext ctx{*llvmCtx, *mod, B};
  auto startBuild = std::chrono::high_resolution_clock::now();
  try {
    operatorTree->produce(ctx);
  } catch (const std::runtime_error &e) {
    // Not every predicate has codegen (most of the Builtin* family does not).
    // Such a query used to escape as an uncaught exception and abort the whole
    // process, which in a benchmark run looks exactly like a hang or a crash.
    // Answer it with the interpreter instead and say so.
    cerr << "codegen unsupported (" << e.what() << "), interpreting instead" << endl;
    auto start = std::chrono::high_resolution_clock::now();
    if (operatorTree->first())
      while (operatorTree->next()) ;
    auto end = std::chrono::high_resolution_clock::now();
    cout << "Interpreted (codegen unsupported)\n";
    cout << "Execution:       "
         << std::chrono::duration_cast<std::chrono::microseconds>(end - start).count() / 1000
         << " ms  ("
         << std::chrono::duration_cast<std::chrono::microseconds>(end - start).count()
         << " µs)\n";
    delete operatorTree;
    return;
  }
  auto endBuild = std::chrono::high_resolution_clock::now();

  if (dumpIR) {
    llvm::errs() << ";=== unoptimized IR ===\n";
    mod->print(llvm::errs(), nullptr);
  }

  // Catch malformed IR before it reaches the backend.
  if (llvm::verifyModule(*mod, &llvm::errs())) {
    llvm::errs() << "module verification failed\n";
    return;
  }

  // Give query_fn the host CPU/features. Codegen would pick them up from the
  // TargetMachine anyway, but the inliner refuses to inline the clang-built
  // runtime helpers (which carry baseline x86-64 features) into a caller
  // whose feature set does not cover theirs.
  if (llvm::Function *qf = mod->getFunction("query_fn")) {
    qf->addFnAttr("target-cpu", tm->getTargetCPU());
    qf->addFnAttr("target-features", tm->getTargetFeatureString());
  }

  // --- Phase 2a: link the runtime helpers as bitcode so the rdf3x_* calls
  // become inlinable instead of opaque. ---
  auto startLink = std::chrono::high_resolution_clock::now();
  linkRuntimeBitcode(*mod, *llvmCtx);
  auto endLink = std::chrono::high_resolution_clock::now();

  // --- Phase 2b: run the mid-level optimization pipeline (mem2reg/SROA,
  // inlining, GVN, LICM, instcombine, loop opts, vectorization). LLJIT alone
  // runs no IR-level passes, so without this every alloca stays in memory. ---
  auto startOpt = std::chrono::high_resolution_clock::now();
  {
    llvm::PassBuilder PB(tm.get());
    llvm::LoopAnalysisManager LAM;
    llvm::FunctionAnalysisManager FAM;
    llvm::CGSCCAnalysisManager CGAM;
    llvm::ModuleAnalysisManager MAM;
    PB.registerModuleAnalyses(MAM);
    PB.registerCGSCCAnalyses(CGAM);
    PB.registerFunctionAnalyses(FAM);
    PB.registerLoopAnalyses(LAM);
    PB.crossRegisterProxies(LAM, FAM, CGAM, MAM);
    llvm::OptimizationLevel level = midLevelOptLevel();

    // Pass pipeline, selected by $RDF3X_PIPELINE.
    //
    // The stock per-module pipeline ("full") optimizes *every* function in the
    // module, and after linking that is query_fn plus every helper body pulled
    // in from RuntimeHelper.bc. Those were already compiled at -O3 when the
    // bitcode was built; the CGSCC inliner simplifies each one again bottom-up,
    // inlines it, and GlobalDCE then deletes the standalone copy. Measured:
    // 40-51ms per query, 2-5x the cost of optimizing query_fn itself, spent on
    // code that is thrown away.
    //
    // The default here ("lean") instead inlines first, drops the dead bodies,
    // and only then runs the function simplification pipeline -- by which point
    // query_fn is all that is left. Measured over the nine yago queries:
    // IR optimization -47% to -58%, JIT time unchanged (so the inliner is not
    // producing a larger function), execution +0.4% summed, total -19.5%.
    //
    // "lean+" additionally runs the late module passes (unrolling,
    // vectorization) that the stock pipeline ends with. Measured worse than
    // "lean": +10 to +13ms of IR optimization to recover ~1ms of execution.
    const char *pipeEnv = getenv("RDF3X_PIPELINE");
    const std::string pipe = pipeEnv ? pipeEnv : "lean";

    llvm::ModulePassManager MPM;
    if ((level == llvm::OptimizationLevel::O0) || (pipe == "full")) {
      MPM = (level == llvm::OptimizationLevel::O0)
                ? PB.buildO0DefaultPipeline(level)
                : PB.buildPerModuleDefaultPipeline(level);
    } else {
      MPM.addPass(llvm::ModuleInlinerPass());
      MPM.addPass(llvm::GlobalDCEPass());
      MPM.addPass(llvm::createModuleToFunctionPassAdaptor(
          PB.buildFunctionSimplificationPipeline(
              level, llvm::ThinOrFullLTOPhase::None)));
      MPM.addPass(llvm::GlobalDCEPass());
      if (pipe == "lean+")
        MPM.addPass(PB.buildModuleOptimizationPipeline(
            level, llvm::ThinOrFullLTOPhase::None));
    }
    MPM.run(*mod, MAM);
  }
  auto endOpt = std::chrono::high_resolution_clock::now();

  if (dumpIR) {
    llvm::errs() << ";=== optimized IR ===\n";
    mod->print(llvm::errs(), nullptr);
  }

  // Wrap in ThreadSafeModule
  llvm::orc::ThreadSafeModule tsm(
      std::move(mod),
      std::move(llvmCtx));

  // Add module to JIT
  if (auto err = (*jit)->addIRModule(std::move(tsm))) {
    llvm::errs() << "Failed to add module: " << llvm::toString(std::move(err)) << "\n";
    return;
  }

  // --- Phase 3: backend compilation (triggered by the symbol lookup) ---
  auto startJit = std::chrono::high_resolution_clock::now();
  auto sym = (*jit)->lookup("query_fn");
  if (!sym) {
    llvm::errs() << "Failed to look up query_fn: " << llvm::toString(sym.takeError()) << "\n";
    return;
  }
  auto endJit = std::chrono::high_resolution_clock::now();

  // --- Phase 4: execution ---
  using QueryEntryFunc = void (*)(void *runtime);
  QueryEntryFunc query_entry = reinterpret_cast<QueryEntryFunc>(sym->getValue());
  auto start = std::chrono::high_resolution_clock::now();
  query_entry(&runtime);
  auto end = std::chrono::high_resolution_clock::now();

  auto us = [](auto a, auto b) {
    return std::chrono::duration_cast<std::chrono::microseconds>(b - a).count();
  };
  auto usBuild = us(startBuild, endBuild);
  auto usLink = us(startLink, endLink);
  auto usOpt = us(startOpt, endOpt);
  auto usJit = us(startJit, endJit);
  auto usExec = us(start, end);
  auto usTotal = usBuild + usLink + usOpt + usJit + usExec;

  operatorTree->print(printer);

  std::cout << "IR generation:   " << usBuild / 1000 << " ms  (" << usBuild << " µs)\n";
  std::cout << "Runtime linking: " << usLink / 1000 << " ms  (" << usLink << " µs)\n";
  std::cout << "IR optimization: " << usOpt / 1000 << " ms  (" << usOpt << " µs)\n";
  std::cout << "JIT compilation: " << usJit / 1000 << " ms  (" << usJit << " µs)\n";
  std::cout << "Execution:       " << usExec / 1000 << " ms  (" << usExec << " µs)\n";
  std::cout << "Total:           " << usTotal / 1000 << " ms  (" << usTotal << " µs)\n";

  std::cout << "\nDone.\n";
}
//---------------------------------------------------------------------------
int main(int argc, char *argv[]) {
  // Warn first
  if (smallAddressSpace())
    cerr << "Warning: Running RDF-3X on a 32 bit system is not supported and "
            "will fail for large data sets. Please use a 64 bit system instead!"
         << endl;

  // Greeting
  cerr << "RDF-3X query compiler" << endl
       << "(c) 2026 Daniel Platkevicius." << endl;

  // Check the arguments
  if ((argc != 2) && (argc != 3)) {
    cerr << "usage: " << argv[0] << " <database> [queryfile]" << endl;
    return 1;
  }

  // Open the database
  Database db;
  if (!db.open(argv[1], true)) {
    cerr << "unable to open database " << argv[1] << endl;
    return 1;
  }

  if (argc == 3) {
    ifstream in(argv[2]);
    if (!in.is_open()) {
      cerr << "unable to open " << argv[2] << endl;
      return 1;
    }
    string query = readInput(in);

    compileQuery(db, query);
  }

}
//---------------------------------------------------------------------------

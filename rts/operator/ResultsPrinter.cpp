#include "rts/operator/ResultsPrinter.hpp"
#include "rts/operator/PlanPrinter.hpp"
#include "rts/database/Database.hpp"
#include "rts/runtime/DifferentialIndex.hpp"
#include "rts/runtime/Runtime.hpp"
#include "rts/runtime/TemporaryDictionary.hpp"
#include "rts/segment/DictionarySegment.hpp"
#include <cstring>
#include <iostream>
#include <map>
#include <set>
#include <llvm/Support/TargetSelect.h>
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
using namespace std;
//---------------------------------------------------------------------------
extern "C" void rdf3x_print_tuple(void* runtime_opaque, const unsigned* ids, unsigned arity, unsigned count, unsigned mode);
extern "C" void rdf3x_print_flush(void* runtime_opaque);
//---------------------------------------------------------------------------
ResultsPrinter::ResultsPrinter(Runtime& runtime,Operator* input,const vector<Register*>& output,DuplicateHandling duplicateHandling,unsigned limit,bool silent)
   : Operator(1),output(output),input(input),runtime(runtime),dictionary(runtime.getDatabase().getDictionary()),duplicateHandling(duplicateHandling),outputMode(DefaultOutput),limit(limit),silent(silent)
   // Constructor
{
}
//---------------------------------------------------------------------------
ResultsPrinter::~ResultsPrinter()
   // Destructor
{
   delete input;
}
//---------------------------------------------------------------------------
namespace {
//---------------------------------------------------------------------------
/// A wrapper to avoid duplicating the strings in memory
struct CacheEntry {
   /// The string boundaries
   const char* start,*stop;
   /// The type
   Type::ID type;
   /// The sub-type
   unsigned subType;

   /// Constructor
   CacheEntry() : start(0),stop(0) {}
   /// Print the raw value
   void printValue(bool escape) const;
   /// Print it
   void print(const map<unsigned,CacheEntry>& stringCache,bool escape) const;
};
//---------------------------------------------------------------------------
void CacheEntry::printValue(bool escape) const
   // Print the raw value
{
   if (escape) {
      for (const char* iter=start,*limit=stop;iter!=limit;++iter) {
         char c=*iter;
         if ((c==' ')||(c=='\n')||(c=='\\'))
            cout << '\\';
         cout << c;
      }
   } else {
      for (const char* iter=start,*limit=stop;iter!=limit;++iter)
         cout << *iter;
   }
}
//---------------------------------------------------------------------------
void CacheEntry::print(const map<unsigned,CacheEntry>& stringCache,bool escape) const
   // Print it
{
   switch (type) {
      case Type::URI: cout << '<'; printValue(escape); cout << '>'; break;
      case Type::Literal: cout << '"'; printValue(escape); cout << '"'; break;
      case Type::CustomLanguage: cout << '"'; printValue(escape); cout << "\"@"; (*stringCache.find(subType)).second.printValue(escape); break;
      case Type::CustomType: cout << '"'; printValue(escape); cout << "\"^^<"; (*stringCache.find(subType)).second.printValue(escape); cout << ">"; break;
      case Type::String: cout << '"'; printValue(escape); cout << "\"^^<http://www.w3.org/2001/XMLSchema#string>"; break;
      case Type::Integer: cout << '"'; printValue(escape); cout << "\"^^<http://www.w3.org/2001/XMLSchema#integer>"; break;
      case Type::Decimal: cout << '"'; printValue(escape); cout << "\"^^<http://www.w3.org/2001/XMLSchema#decimal>"; break;
      case Type::Double: cout << '"'; printValue(escape); cout << "\"^^<http://www.w3.org/2001/XMLSchema#double>"; break;
      case Type::Boolean: cout << '"'; printValue(escape); cout << "\"^^<http://www.w3.org/2001/XMLSchema#boolean>"; break;
   }
}
//---------------------------------------------------------------------------
static void printResult(map<unsigned,CacheEntry>& stringCache,vector<unsigned>::const_iterator start,vector<unsigned>::const_iterator stop,bool escape)
   // Print a result row
{
   if (start==stop) return;
   if (!~(*start))
      cout << "NULL"; else
      stringCache[*start].print(stringCache,escape);
   for (++start;start!=stop;++start) {
      cout << ' ';
      if (!~(*start))
         cout << "NULL"; else
         stringCache[*start].print(stringCache,escape);
   }
}
//---------------------------------------------------------------------------
};
//---------------------------------------------------------------------------
unsigned ResultsPrinter::first()
   // Produce the first tuple
{
   observedOutputCardinality=1;

   // Empty input?
   unsigned count;
   if ((count=input->first())==0) {
      if ((!silent)&&(outputMode!=Embedded))
         cout << "<empty result>" << endl;
      return 1;
   }

   // Print through the batched printer the compiled code uses, so both
   // engines share one output path. Embedded mode needs escaping, which only
   // the original printer below does.
   if (outputMode!=Embedded) {
      unsigned minCount=(duplicateHandling==ShowDuplicates)?2:1;
      unsigned mode=(duplicateHandling==ExpandDuplicates)?2:((duplicateHandling==ReduceDuplicates)?0:1);
      vector<unsigned> ids(output.size());
      unsigned entryCount=0;
      do {
         if (count<minCount) continue;
         if (!silent) {
            for (unsigned index=0,limit=output.size();index<limit;index++)
               ids[index]=output[index]->value;
            ::rdf3x_print_tuple(&runtime,ids.data(),output.size(),count,mode);
         }
         if ((++entryCount)>=this->limit) break;
      } while ((count=input->next())!=0);
      if (!silent)
         ::rdf3x_print_flush(&runtime);
      return 1;
   }

   // Collect the values
   vector<unsigned> results;
   map<unsigned,CacheEntry> stringCache;
   unsigned minCount=(duplicateHandling==ShowDuplicates)?2:1;
   unsigned entryCount=0;
   do {
      if (count<minCount) continue;
      results.push_back(count);
      for (vector<Register*>::const_iterator iter=output.begin(),limit=output.end();iter!=limit;++iter) {
         unsigned id=(*iter)->value;
         results.push_back(id);
         if (~id) stringCache[id];
      }
      if ((++entryCount)>=this->limit) break;
   } while ((count=input->next())!=0);

   // Lookup the strings
   set<unsigned> subTypes;
   TemporaryDictionary* tempDict=runtime.hasTemporaryDictionary()?(&runtime.getTemporaryDictionary()):0;
   DifferentialIndex* diffIndex=runtime.hasDifferentialIndex()?(&runtime.getDifferentialIndex()):0;
   for (map<unsigned,CacheEntry>::iterator iter=stringCache.begin(),limit=stringCache.end();iter!=limit;++iter) {
      CacheEntry& c=(*iter).second;
      if (tempDict)
         tempDict->lookupById((*iter).first,c.start,c.stop,c.type,c.subType); else
      if (diffIndex)
         diffIndex->lookupById((*iter).first,c.start,c.stop,c.type,c.subType); else
         dictionary.lookupById((*iter).first,c.start,c.stop,c.type,c.subType);
      if (Type::hasSubType(c.type))
         subTypes.insert(c.subType);
   }
   for (set<unsigned>::const_iterator iter=subTypes.begin(),limit=subTypes.end();iter!=limit;++iter) {
      CacheEntry& c=stringCache[*iter];
      if (tempDict)
         tempDict->lookupById(*iter,c.start,c.stop,c.type,c.subType); else
      if (diffIndex)
         diffIndex->lookupById(*iter,c.start,c.stop,c.type,c.subType); else
         dictionary.lookupById(*iter,c.start,c.stop,c.type,c.subType);
   }

   // Skip printing the results?
   if (silent)
      return 1;

   // Expand duplicates?
   unsigned columns=output.size();
   if (duplicateHandling==ExpandDuplicates) {
      for (vector<unsigned>::const_iterator iter=results.begin(),limit=results.end();iter!=limit;) {
         unsigned count=*iter; ++iter;
         for (unsigned index=0;index<count;index++) {
            printResult(stringCache,iter,iter+columns,(outputMode==Embedded));
            cout << endl;
         }
         iter+=columns;
      }
   } else {
      // No, reduced, count, or duplicates
      for (vector<unsigned>::const_iterator iter=results.begin(),limit=results.end();iter!=limit;) {
         unsigned count=*iter; ++iter;
         printResult(stringCache,iter,iter+columns,(outputMode==Embedded));
         if (duplicateHandling!=ReduceDuplicates)
            cout << " " << count;
         cout << endl;
         iter+=columns;
      }
   }

   return 1;
}
//---------------------------------------------------------------------------
unsigned ResultsPrinter::next()
   // Produce the next tuple
{
   return false;
}
//---------------------------------------------------------------------------
void ResultsPrinter::print(PlanPrinter& out)
   // Print the operator tree. Debugging only.
{
   out.beginOperator("ResultsPrinter",expectedOutputCardinality,observedOutputCardinality);
   out.addMaterializationAnnotation(output);
   input->print(out);
   out.endOperator();
}
//---------------------------------------------------------------------------
void ResultsPrinter::addMergeHint(Register* /*reg1*/,Register* /*reg2*/)
   // Add a merge join hint
{
   // Do not propagate as we break the pipeline
}
//---------------------------------------------------------------------------
void ResultsPrinter::getAsyncInputCandidates(Scheduler& scheduler)
   // Register parts of the tree that can be executed asynchronous
{
   input->getAsyncInputCandidates(scheduler);
}
//---------------------------------------------------------------------------
void ResultsPrinter::produce(IRCompilationContext &ctx) {
   // declare external functions
   ctx.fn_getDb = ctx.declare("rdf3x_get_database",
                              ctx.ptr(), {ctx.ptr()});
   ctx.fn_compareIds = ctx.declare("rdf3x_compare_ids",
                              ctx.i32(), {ctx.ptr(), ctx.i32(), ctx.i32()});
   ctx.fn_compareIdStr = ctx.declare("rdf3x_compare_id_str",
                              ctx.i32(), {ctx.ptr(), ctx.i32(), ctx.ptr(), ctx.i32()});
   ctx.fn_idToDouble = ctx.declare("rdf3x_id_to_double",
                              ctx.dbl(), {ctx.ptr(), ctx.i32()});
   ctx.fn_lookupId = ctx.declare("rdf3x_lookup_id",
                              ctx.i32(), {ctx.ptr(), ctx.ptr(), ctx.i32(), ctx.i32()});
   ctx.fn_regexMatch = ctx.declare("rdf3x_regex_match",
                              ctx.i32(), {ctx.ptr(), ctx.i32(), ctx.ptr(), ctx.i32()});
   ctx.fn_getFacts = ctx.declare("rdf3x_get_facts",
                                 ctx.ptr(), {ctx.ptr(), ctx.i32()});
   ctx.fn_create = ctx.declare("rdf3x_scan_create",
                               ctx.ptr(), {});
   ctx.fn_create_hinted = ctx.declare("rdf3x_scan_create_hinted",
                               ctx.ptr(), {ctx.ptr()});
   ctx.fn_destroy = ctx.declare("rdf3x_scan_destroy",
                                ctx.voidT(), {ctx.ptr()});
   ctx.fn_close = ctx.declare("rdf3x_scan_close", ctx.voidT(), {ctx.ptr()});
   ctx.fn_first = ctx.declare("rdf3x_scan_first",
                              ctx.i1(), {ctx.ptr(), ctx.ptr()});
   ctx.fn_first_with_bounds = ctx.declare("rdf3x_scan_first_with_bounds",
                              ctx.i1(), {ctx.ptr(), ctx.ptr(), ctx.i32(), ctx.i32(), ctx.i32()});

   ctx.fn_readNextPage = ctx.declare("rdf3x_read_next_page_fact_segment", ctx.B.getInt1Ty(), {ctx.ptr()});
   ctx.fn_getPosFactSegment = ctx.declare("rdf3x_get_pos_fact_segment",
                            ctx.ptr(), {ctx.ptr()});
   ctx.fn_getPosLimitFactSegment = ctx.declare("rdf3x_get_pos_limit_fact_segment",
                            ctx.ptr(), {ctx.ptr()});

   ctx.fn_createAggregated_hinted = ctx.declare("rdf3x_aggregated_scan_create_hinted",
                               ctx.ptr(), {ctx.ptr()});
   ctx.fn_createAggregated = ctx.declare("rdf3x_aggregated_scan_create",
                               ctx.ptr(), {});
   ctx.fn_destroyAggregated = ctx.declare("rdf3x_aggregated_scan_destroy",
                                ctx.voidT(), {ctx.ptr()});
   ctx.fn_getAggregatedFacts = ctx.declare("rdf3x_get_aggregated_facts",
                            ctx.ptr(), {ctx.ptr(), ctx.i32()});
   ctx.fn_aggregatedFirst = ctx.declare("rdf3x_aggregated_scan_first",
                            ctx.i1(), {ctx.ptr(), ctx.ptr()});
   ctx.fn_aggregatedFirstWithBounds = ctx.declare("rdf3x_aggregated_scan_first_with_bounds",

      ctx.i1(), {ctx.ptr(), ctx.ptr(), ctx.i32(), ctx.i32()});
   ctx.fn_aggregatedClose = ctx.declare("rdf3x_aggregated_scan_close",
                            ctx.voidT(), {ctx.ptr()});
   ctx.fn_readNextPageAggregated = ctx.declare("rdf3x_read_next_page_aggregate_fact_segment", ctx.B.getInt1Ty(), {ctx.ptr()});
   ctx.fn_getPosAggregatedFactSegment = ctx.declare("rdf3x_get_pos_aggregated_fact_segment",
                            ctx.ptr(), {ctx.ptr()});
   ctx.fn_getPosLimitAggregatedFactSegment = ctx.declare("rdf3x_get_pos_limit_aggregated_fact_segment",
                            ctx.ptr(), {ctx.ptr()});

   ctx.fn_createFullyAggregated = ctx.declare("rdf3x_fully_aggregated_scan_create",
                               ctx.ptr(), {});
   ctx.fn_createFullyAggregated_hinted = ctx.declare("rdf3x_fully_aggregated_scan_create_hinted",
                               ctx.ptr(), {ctx.ptr()});
   ctx.fn_destroyFullyAggregated = ctx.declare("rdf3x_fully_aggregated_scan_destroy",
                                ctx.voidT(), {ctx.ptr()});
   ctx.fn_getFullyAggregatedFacts = ctx.declare("rdf3x_get_fully_aggregated_facts",
                            ctx.ptr(), {ctx.ptr(), ctx.i32()});
   ctx.fn_fullyAggregatedFirst = ctx.declare("rdf3x_fully_aggregated_scan_first",
                            ctx.i1(), {ctx.ptr(), ctx.ptr()});
   ctx.fn_fullyAggregatedFirstWithBounds = ctx.declare("rdf3x_fully_aggregated_scan_first_with_bounds",

      ctx.i1(), {ctx.ptr(), ctx.ptr(), ctx.i32()});
   ctx.fn_fullyAggregatedClose = ctx.declare("rdf3x_fully_aggregated_scan_close",
                            ctx.voidT(), {ctx.ptr()});
   ctx.fn_readNextPageFullyAggregated = ctx.declare("rdf3x_read_next_page_fully_aggregate_fact_segment", ctx.B.getInt1Ty(), {ctx.ptr()});
   ctx.fn_getPosFullyAggregatedFactSegment = ctx.declare("rdf3x_get_pos_fully_aggregated_fact_segment",
                            ctx.ptr(), {ctx.ptr()});
   ctx.fn_getPosLimitFullyAggregatedFactSegment = ctx.declare("rdf3x_get_pos_limit_fully_aggregated_fact_segment",
                            ctx.ptr(), {ctx.ptr()});
   ctx.fnClear = ctx.declare("rdf3x_mj_clear",  ctx.voidT(), {ctx.ptr()});
   ctx.fnAppend = ctx.declare("rdf3x_mj_append", ctx.voidT(),
                          {ctx.ptr(), ctx.i32(), ctx.i32(), ctx.ptr(), ctx.i32()});
   ctx.fnSize = ctx.declare("rdf3x_mj_size",   ctx.i32(),  {ctx.ptr(), ctx.i32()});
   ctx.fnBase = ctx.declare("rdf3x_mj_base",   ctx.ptr(),  {ctx.ptr()});
   ctx.fnGClear = ctx.declare("rdf3x_mjg_clear", ctx.voidT(), {ctx.ptr()});
   ctx.fnGAppend = ctx.declare("rdf3x_mjg_append", ctx.voidT(),
                          {ctx.ptr(), ctx.i32(), ctx.i32(), ctx.ptr(), ctx.i32()});
   ctx.fnGBase = ctx.declare("rdf3x_mjg_base",  ctx.ptr(),  {ctx.ptr()});

   ctx.fnSortClear  = ctx.declare("rdf3x_sort_clear",  ctx.voidT(), {ctx.ptr()});
   ctx.fnSortAppend = ctx.declare("rdf3x_sort_append", ctx.voidT(),
                          {ctx.ptr(), ctx.i32(), ctx.ptr()});
   ctx.fnSortRun    = ctx.declare("rdf3x_sort_run",    ctx.voidT(), {ctx.ptr()});
   ctx.fnSortSize   = ctx.declare("rdf3x_sort_size",   ctx.i32(),  {ctx.ptr()});
   ctx.fnSortBase   = ctx.declare("rdf3x_sort_base",   ctx.ptr(),  {ctx.ptr()});

   // Create function signature: void query_fn(void* runtime_opaque)
   llvm::Type* voidPtrTy = ctx.ptr();
   llvm::FunctionType* fnType = llvm::FunctionType::get(ctx.voidT(), {voidPtrTy}, false);
   ctx.queryFn = llvm::Function::Create(fnType, llvm::Function::ExternalLinkage, "query_fn", ctx.mod);

   // Create entry block
   llvm::BasicBlock* entryBB = llvm::BasicBlock::Create(ctx.llvmCtx, "entry_resultsprinter", ctx.queryFn);
   ctx.B.SetInsertPoint(entryBB);

   // Create exit block
   ctx.exitBB = llvm::BasicBlock::Create(ctx.llvmCtx, "exit_resultsprinter", ctx.queryFn);

   // Store runtime parameter for later use
   ctx.runtimeOpaque = ctx.queryFn->arg_begin();
   ctx.dbReference = ctx.B.CreateCall(ctx.fn_getDb, {ctx.runtimeOpaque}, "db");

   // Generate code for child operators
   input->produce(ctx);

   // Exit block: print the buffered tuples, return void
   ctx.B.SetInsertPoint(ctx.exitBB);
   ctx.B.CreateCall(ctx.declare("rdf3x_print_flush", ctx.voidT(), {ctx.ptr()}), {ctx.runtimeOpaque});
   ctx.B.CreateRetVoid();
}

void ResultsPrinter::consume(IRCompilationContext &ctx) {
    auto &B = ctx.B;

    llvm::Function *printFn = ctx.declare(
        "rdf3x_print_tuple",
        ctx.voidT(),
        {ctx.ptr(), ctx.ptr(), ctx.i32(), ctx.i32(), ctx.i32()}
    );

    llvm::Type *i32Ty = ctx.i32();
    llvm::ArrayType *arrayTy = llvm::ArrayType::get(i32Ty, output.size());
    llvm::AllocaInst *tupleArray = ctx.allocaInEntry(arrayTy, "output_resultsprinter");

    // fill output array with current register values
    for (unsigned i = 0; i < output.size(); i++) {
        llvm::Value *regVal = ctx.values[output[i]];
        if (!regVal)
            regVal = llvm::ConstantInt::get(i32Ty, ~0u);
        llvm::Value *elemPtr = B.CreateGEP(arrayTy, tupleArray, {
            llvm::ConstantInt::get(i32Ty, 0),
            llvm::ConstantInt::get(i32Ty, i)
        });
        B.CreateStore(regVal, elemPtr);
    }

    llvm::Value *arrayPtr = B.CreateBitCast(tupleArray, ctx.ptr());

    // Multiplicity of the current tuple — default to 1 if not set (plain scan).
    llvm::Value *count = ctx.tuple_count ? ctx.tuple_count : B.getInt32(1);
    auto *arity = llvm::ConstantInt::get(i32Ty, output.size());

    // Emit a single print call. mode: 0 = print once, 1 = print once with the
    // multiplicity appended (count/duplicates modes), 2 = print it count times.
    auto emitPrint = [&](llvm::Value *cnt, unsigned mode) {
        B.CreateCall(printFn, {ctx.runtimeOpaque, arrayPtr, arity, cnt,
                               B.getInt32(mode)});
    };

    switch (duplicateHandling) {
        case ExpandDuplicates:
            // Plain SELECT: the tuple is printed `count` times, no trailing count.
            emitPrint(count, 2);
            break;
        case ReduceDuplicates:
            // DISTINCT / REDUCED: one row per group, no trailing count.
            emitPrint(count, 0);
            break;
        case CountDuplicates:
            // One row per group, followed by its multiplicity.
            emitPrint(count, 1);
            break;
        case ShowDuplicates: {
            // Like CountDuplicates, but only for groups seen at least twice.
            auto *printBB = llvm::BasicBlock::Create(ctx.llvmCtx, "print.show", ctx.queryFn);
            auto *contBB  = llvm::BasicBlock::Create(ctx.llvmCtx, "print.cont", ctx.queryFn);
            B.CreateCondBr(B.CreateICmpUGE(count, B.getInt32(2), "print.dup"), printBB, contBB);

            B.SetInsertPoint(printBB);
            emitPrint(count, 1);
            B.CreateBr(contBB);

            // Leave the insert point after the guard for the caller to continue.
            B.SetInsertPoint(contBB);
            break;
        }
    }
}

#if defined(__linux__) || defined(__APPLE__) || defined(__FreeBSD__)
    #define FAST_FWRITE fwrite_unlocked
#elif defined(_WIN32)
    #define FAST_FWRITE _fwrite_nolock
#else
    #define FAST_FWRITE fwrite
#endif

//---------------------------------------------------------------------------
// The compiled printer. query_fn hands over one tuple per rdf3x_print_tuple
// call; resolving its ids right there would visit the dictionary in row
// order, and on results whose values are scattered over the dictionary every
// value then misses the DictionarySegment page ring and pays a full buffer
// manager unfix + fix (global mutex, frame-directory std::map erase/insert,
// latches). On WatDiv q4-q6 that was 60-75% of the whole process.
//
// So tuples are buffered instead. A batch resolves each distinct id once, in
// id order, which walks the dictionary pages sequentially and lets the ring
// absorb nearly every fix, and then prints the rows in their original order.
// The resolved strings point into the mapped database file and stay valid
// after their pages are unfixed; the interpreted printer relies on the same.
// Batches are bounded so memory stays bounded on huge results.
//---------------------------------------------------------------------------
namespace {
//---------------------------------------------------------------------------
/// A resolved dictionary entry
struct PrintEntry {
   /// The string
   const char* start,*stop;
   /// The language tag / datatype URI, for CustomLanguage and CustomType
   const char* tagStart,*tagStop;
   /// The type
   Type::ID type;
};
//---------------------------------------------------------------------------
/// The tuples of the current batch
struct PrintBatch {
   /// The number of ids after which a batch is printed
   static const size_t maxCells=1u<<22;

   /// The ids, row after row
   vector<unsigned> cells;
   /// The multiplicity of every row
   vector<unsigned> counts;
   /// The number of rows
   size_t rows=0;
   /// The columns per row
   unsigned arity=0;
   /// 0 = print once, 1 = print once followed by the count, 2 = print count times
   unsigned mode=0;

   /// Scratch space for resolving
   vector<unsigned long long> keys,keysTmp;
   vector<unsigned> cellEntry;
   vector<PrintEntry> entries;
};
//---------------------------------------------------------------------------
static PrintBatch printBatch;
//---------------------------------------------------------------------------
/// Buffered stdout writer
class OutputBuffer {
   char buf[1<<16];
   char* pos=buf;

   public:
   ~OutputBuffer() { flush(); }
   void flush() { if (pos>buf) { FAST_FWRITE(buf,1,pos-buf,stdout); pos=buf; } }
   void put(char c) { if (__builtin_expect(pos==buf+sizeof(buf),0)) flush(); *pos++=c; }
   void put(const char* s,const char* e) {
      size_t len=e-s;
      if (__builtin_expect(static_cast<size_t>(buf+sizeof(buf)-pos)<len,0)) {
         flush();
         if (len>=sizeof(buf)) { FAST_FWRITE(s,1,len,stdout); return; }
      }
      memcpy(pos,s,len); pos+=len;
   }
   void putUnsigned(unsigned v) {
      char digits[10]; unsigned n=0;
      do { digits[n++]=char('0'+v%10); v/=10; } while (v);
      while (n) put(digits[--n]);
   }
};
//---------------------------------------------------------------------------
static void printEntry(OutputBuffer& out,const PrintEntry& e)
   // Print one value. Must reproduce CacheEntry::print() exactly
{
   switch (e.type) {
      case Type::URI: out.put('<'); out.put(e.start,e.stop); out.put('>'); break;
      case Type::Literal: out.put('"'); out.put(e.start,e.stop); out.put('"'); break;
      case Type::CustomLanguage: out.put('"'); out.put(e.start,e.stop); out.put('"'); out.put('@'); out.put(e.tagStart,e.tagStop); break;
      case Type::CustomType: out.put('"'); out.put(e.start,e.stop); out.put('"'); out.put('^'); out.put('^'); out.put('<'); out.put(e.tagStart,e.tagStop); out.put('>'); break;
      default: {
         // String / Integer / Decimal / Double / Boolean carry a fixed XSD datatype URI
         #define RDF3X_XSD(name) \
            { "\"^^<http://www.w3.org/2001/XMLSchema#" name ">", \
              sizeof("\"^^<http://www.w3.org/2001/XMLSchema#" name ">") - 1 }
         static const struct { const char* text; size_t len; } xsd[] = {
            RDF3X_XSD("string"),  RDF3X_XSD("integer"),
            RDF3X_XSD("decimal"), RDF3X_XSD("double"),
            RDF3X_XSD("boolean")
         };
         #undef RDF3X_XSD
         const auto& s=xsd[static_cast<unsigned>(e.type)-static_cast<unsigned>(Type::String)];
         out.put('"'); out.put(e.start,e.stop); out.put(s.text,s.text+s.len);
         break;
      }
   }
}
//---------------------------------------------------------------------------
template <class Dict> static void resolveBatch(PrintBatch& b,Dict* dict)
   // Resolve every distinct id of the batch once, in id order
{
   // Sort (id,cell) pairs by id. Radix sort on the id half; LSD is stable
   size_t cellCount=b.cells.size();
   b.keys.clear();
   b.cellEntry.assign(cellCount,~0u);
   for (size_t index=0;index<cellCount;index++)
      if (~b.cells[index])
         b.keys.push_back((static_cast<unsigned long long>(b.cells[index])<<32)|index);
   b.keysTmp.resize(b.keys.size());
   for (unsigned shift=32;shift<64;shift+=11) {
      size_t histogram[2048]={0};
      for (auto k:b.keys) histogram[(k>>shift)&2047]++;
      size_t sum=0;
      for (auto& h:histogram) { size_t c=h; h=sum; sum+=c; }
      for (auto k:b.keys) b.keysTmp[histogram[(k>>shift)&2047]++]=k;
      b.keys.swap(b.keysTmp);
   }

   // Look up each distinct id once
   b.entries.clear();
   unsigned last=~0u;
   for (auto k:b.keys) {
      unsigned id=k>>32;
      if (id!=last||b.entries.empty()) {
         PrintEntry e;
         unsigned subType=0;
         e.type=Type::URI;
         e.start=e.stop=e.tagStart=e.tagStop=nullptr;
         dict->lookupById(id,e.start,e.stop,e.type,subType);
         if (Type::hasSubType(e.type)) {
            // The tag/datatype is itself a dictionary entry
            Type::ID tagType=Type::URI; unsigned tagSub=0;
            dict->lookupById(subType,e.tagStart,e.tagStop,tagType,tagSub);
         }
         b.entries.push_back(e);
         last=id;
      }
      b.cellEntry[static_cast<unsigned>(k)]=b.entries.size()-1;
   }
}
//---------------------------------------------------------------------------
static void printBatchRows(Runtime& runtime)
   // Resolve and print the current batch
{
   PrintBatch& b=printBatch;
   if (!b.rows) return;

   if (runtime.hasTemporaryDictionary())
      resolveBatch(b,&runtime.getTemporaryDictionary()); else
   if (runtime.hasDifferentialIndex())
      resolveBatch(b,&runtime.getDifferentialIndex()); else
      resolveBatch(b,&runtime.getDatabase().getDictionary());

   OutputBuffer out;
   for (size_t row=0;row<b.rows;row++) {
      const unsigned* entry=b.cellEntry.data()+row*b.arity;
      unsigned count=b.counts[row];
      unsigned repeat=(b.mode==2)?count:1;
      for (unsigned r=0;r<repeat;r++) {
         for (unsigned col=0;col<b.arity;col++) {
            if (col) out.put(' ');
            if (~entry[col])
               printEntry(out,b.entries[entry[col]]); else
               out.put("NULL","NULL"+4);
         }
         if (b.mode==1) { out.put(' '); out.putUnsigned(count); }
         out.put('\n');
      }
   }

   b.cells.clear();
   b.counts.clear();
   b.rows=0;
}
//---------------------------------------------------------------------------
}
//---------------------------------------------------------------------------
extern "C" void rdf3x_print_tuple(void* runtime_opaque, const unsigned* ids, unsigned arity, unsigned count, unsigned mode)
   // Buffer a result tuple. mode: 0 = print once, 1 = print once with the
   // count appended, 2 = print count times
{
   if (__builtin_expect(arity == 0, 0)) {
      OutputBuffer out;
      for (unsigned r=0,repeat=(mode==2)?count:1;r<repeat;r++) {
         if (mode==1) { out.put(' '); out.putUnsigned(count); }
         out.put('\n');
      }
      return;
   }

   PrintBatch& b=printBatch;
   b.arity=arity;
   b.mode=mode;
   b.cells.insert(b.cells.end(),ids,ids+arity);
   b.counts.push_back(count);
   b.rows++;
   if (b.cells.size()>=PrintBatch::maxCells)
      printBatchRows(*static_cast<Runtime*>(runtime_opaque));
}
//---------------------------------------------------------------------------
extern "C" void rdf3x_print_flush(void* runtime_opaque)
   // Print the buffered tuples. Called once when query_fn finishes
{
   printBatchRows(*static_cast<Runtime*>(runtime_opaque));
}
//---------------------------------------------------------------------------

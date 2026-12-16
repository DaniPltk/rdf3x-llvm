#include "rts/operator/Selection.hpp"
#include "rts/operator/PlanPrinter.hpp"
#include "rts/database/Database.hpp"
#include "rts/runtime/Runtime.hpp"
#include "rts/segment/DictionarySegment.hpp"
#include "cts/codegen/IRCompilationContext.hpp"
#include <llvm/IR/IRBuilder.h>
#include <sstream>
#include <cassert>
#include <cstdlib>
#include <iostream>
// REGEX used to be behind CONFIG_TR1 and <tr1/regex>, which was switched off,
// so every regex filter silently evaluated to false. std::regex is standard
// since C++11, so it is simply always available now.
#include <regex>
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
Selection::Result::~Result()
   // Destructor
{
}
//---------------------------------------------------------------------------
void Selection::Result::ensureString(Selection* selection)
   // Ensure that a string is available
{
   if (!(flags&stringAvailable)) {
      if (flags&idAvailable) {
         const char* start,*stop;
         if ((~id)&&(selection->runtime.getDatabase().getDictionary().lookupById(id,start,stop,type,subType))) {
            value=string(start,stop);
            flags|=typeAvailable;
         } else {
            value="NULL";
         }
      } else if (flags&booleanAvailable) {
         if (boolean)
            value="true"; else
            value="false";
      } else {
         value="";
      }
      flags|=stringAvailable;
   }
}
//---------------------------------------------------------------------------
void Selection::Result::ensureType(Selection* selection)
   // Ensure that the type is available
{
   if (!(flags&typeAvailable)) {
      if (flags&idAvailable) {
         const char* start,*stop;
         if ((~id)&&(selection->runtime.getDatabase().getDictionary().lookupById(id,start,stop,type,subType))) {
            value=string(start,stop);
            flags|=stringAvailable;
         } else {
            type=Type::Literal; // XXX NULL type?
         }
      } else if (flags&booleanAvailable) {
         type=Type::Boolean;
      } else {
         type=Type::Literal;
      }
      flags|=typeAvailable;
   }
}
//---------------------------------------------------------------------------
void Selection::Result::ensureSubType(Selection* selection)
   // Ensure that the type is available
{
   ensureType(selection);
   if (!(flags&subTypeAvailable)) {
      if ((type==Type::CustomLanguage)||(type==Type::CustomType)) {
         const char* start,*stop;
         Type::ID t; unsigned st;
         if (selection->runtime.getDatabase().getDictionary().lookupById(subType,start,stop,t,st)) {
            subTypeValue=string(start,stop);
         } else {
            subTypeValue.clear();
         }
      } else {
         subTypeValue.clear();
      }
      flags|=subTypeAvailable;
   }
}
//---------------------------------------------------------------------------
void Selection::Result::ensureBoolean(Selection* runtime)
   // Ensure that a boolean interpretation is available
{
   if (!(flags&booleanAvailable)) {
      ensureString(runtime);
      boolean=(value=="true");
      flags|=booleanAvailable;
   }
}
//---------------------------------------------------------------------------
void Selection::Result::setBoolean(bool v)
   // Set to a boolean value
{
   flags=booleanAvailable|typeAvailable;
   type=Type::Boolean;
   boolean=v;
}
//---------------------------------------------------------------------------
void Selection::Result::setId(unsigned v)
   // Set to an id value
{
   flags=idAvailable;
   id=v;
}
//---------------------------------------------------------------------------
void Selection::Result::setLiteral(const std::string& v)
   // Set to a string value
{
   flags=stringAvailable|typeAvailable;
   type=Type::Literal;
   value=v;
}
//---------------------------------------------------------------------------
void Selection::Result::setIRI(const std::string& v)
   // Set to a string value
{
   flags=stringAvailable|typeAvailable;
   type=Type::URI;
   value=v;
}
//---------------------------------------------------------------------------
Selection::Predicate::Predicate()
   : selection(0)
   // Constructor
{
}
//---------------------------------------------------------------------------
Selection::Predicate::~Predicate()
   // Destructor
{
}
//---------------------------------------------------------------------------
void Selection::Predicate::setSelection(Selection* s)
   // Set the selection
{
   selection=s;
}
//---------------------------------------------------------------------------
bool Selection::Predicate::check()
   // Check the predicate
{
   Result r;
   eval(r);
   r.ensureBoolean(selection);
   return r.boolean;
}
//---------------------------------------------------------------------------
Selection::BinaryPredicate::~BinaryPredicate()
   // Destructor
{
   delete left;
   delete right;
}
//---------------------------------------------------------------------------
void Selection::BinaryPredicate::setSelection(Selection* s)
   // Set the selection
{
   Predicate::setSelection(s);
   left->setSelection(s);
   right->setSelection(s);
}
//---------------------------------------------------------------------------
Selection::UnaryPredicate::~UnaryPredicate()
   // Destructor
{
   delete input;
}
//---------------------------------------------------------------------------
void Selection::UnaryPredicate::setSelection(Selection* s)
   // Set the selection
{
   Predicate::setSelection(s);
   input->setSelection(s);
}
//---------------------------------------------------------------------------
void Selection::Or::eval(Result& result)
   // Evaluate the predicate
{
   result.setBoolean(left->check()||right->check());
}
//---------------------------------------------------------------------------
string Selection::Or::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return "("+left->print(out)+")||("+right->print(out)+")";
}
//---------------------------------------------------------------------------
void Selection::And::eval(Result& result)
   // Evaluate the predicate
{
   result.setBoolean(left->check()&&right->check());
}
//---------------------------------------------------------------------------
string Selection::And::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return "("+left->print(out)+")&&("+right->print(out)+")";
}
//---------------------------------------------------------------------------
void Selection::Equal::eval(Result& result)
   // Evaluate the predicate
{
   Result l,r;
   left->eval(l);
   right->eval(r);

   // Cheap case first
   if (l.hasId()&&r.hasId()) {
      result.setBoolean(l.id==r.id);
      return;
   }

   // Now compare for real
   l.ensureString(selection);
   r.ensureString(selection);
   result.setBoolean(l.value==r.value);
}
//---------------------------------------------------------------------------
string Selection::Equal::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return "("+left->print(out)+")==("+right->print(out)+")";
}
//---------------------------------------------------------------------------
void Selection::NotEqual::eval(Result& result)
   // Evaluate the predicate
{
   Result l,r;
   left->eval(l);
   right->eval(r);

   // Cheap case first
   if (l.hasId()&&r.hasId()) {
      result.setBoolean(l.id!=r.id);
      return;
   }

   // Now compare for real
   l.ensureString(selection);
   r.ensureString(selection);
   result.setBoolean(l.value!=r.value);
}
//---------------------------------------------------------------------------
string Selection::NotEqual::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return "("+left->print(out)+")!=("+right->print(out)+")";
}
//---------------------------------------------------------------------------
void Selection::Less::eval(Result& result)
   // Evaluate the predicate
{
   Result l,r;
   left->eval(l);
   right->eval(r);

   // XXX implement type based comparisons!
   l.ensureString(selection);
   r.ensureString(selection);
   result.setBoolean(l.value<r.value);
}
//---------------------------------------------------------------------------
string Selection::Less::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return "("+left->print(out)+")<("+right->print(out)+")";
}
//---------------------------------------------------------------------------
void Selection::LessOrEqual::eval(Result& result)
   // Evaluate the predicate
{
   Result l,r;
   left->eval(l);
   right->eval(r);

   // XXX implement type based comparisons!
   l.ensureString(selection);
   r.ensureString(selection);
   result.setBoolean(l.value<=r.value);
}
//---------------------------------------------------------------------------
string Selection::LessOrEqual::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return "("+left->print(out)+")<=("+right->print(out)+")";
}
//---------------------------------------------------------------------------
void Selection::Plus::eval(Result& result)
   // Evaluate the predicate
{
   Result l,r;
   left->eval(l);
   right->eval(r);

   l.ensureString(selection);
   r.ensureString(selection);
   stringstream s;
   s << (atof(l.value.c_str())+atof(r.value.c_str()));
   result.setLiteral(s.str());
}
//---------------------------------------------------------------------------
string Selection::Plus::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return "("+left->print(out)+")+("+right->print(out)+")";
}
//---------------------------------------------------------------------------
void Selection::Minus::eval(Result& result)
   // Evaluate the predicate
{
   Result l,r;
   left->eval(l);
   right->eval(r);

   l.ensureString(selection);
   r.ensureString(selection);
   stringstream s;
   s << (atof(l.value.c_str())-atof(r.value.c_str()));
   result.setLiteral(s.str());
}
//---------------------------------------------------------------------------
string Selection::Minus::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return "("+left->print(out)+")-("+right->print(out)+")";
}
//---------------------------------------------------------------------------
void Selection::Mul::eval(Result& result)
   // Evaluate the predicate
{
   Result l,r;
   left->eval(l);
   right->eval(r);

   l.ensureString(selection);
   r.ensureString(selection);
   stringstream s;
   s << (atof(l.value.c_str())*atof(r.value.c_str()));
   result.setLiteral(s.str());
}
//---------------------------------------------------------------------------
string Selection::Mul::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return "("+left->print(out)+")*("+right->print(out)+")";
}
//---------------------------------------------------------------------------
void Selection::Div::eval(Result& result)
   // Evaluate the predicate
{
   Result l,r;
   left->eval(l);
   right->eval(r);

   l.ensureString(selection);
   r.ensureString(selection);
   stringstream s;
   s << (atof(l.value.c_str())/atof(r.value.c_str()));
   result.setLiteral(s.str());
}
//---------------------------------------------------------------------------
string Selection::Div::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return "("+left->print(out)+")/("+right->print(out)+")";
}
//---------------------------------------------------------------------------
void Selection::Not::eval(Result& result)
   // Evaluate the predicate
{
   result.setBoolean(!input->check());
}
//---------------------------------------------------------------------------
string Selection::Not::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return "!"+input->print(out);
}
//---------------------------------------------------------------------------
void Selection::Neg::eval(Result& result)
   // Evaluate the predicate
{
   Result i;
   input->eval(i);

   i.ensureString(selection);
   stringstream s;
   s << (-atof(i.value.c_str()));
   result.setLiteral(s.str());
}
//---------------------------------------------------------------------------
string Selection::Neg::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return "-"+input->print(out);
}
//---------------------------------------------------------------------------
void Selection::Null::eval(Result& result)
   // Evaluate the predicate
{
   result.setId(~0u);
}
//---------------------------------------------------------------------------
string Selection::Null::print(PlanPrinter& /*out*/)
   // Print the predicate (debugging only)
{
   return "NULL";
}
//---------------------------------------------------------------------------
void Selection::False::eval(Result& result)
   // Evaluate the predicate
{
   result.setBoolean(false);
}
//---------------------------------------------------------------------------
string Selection::False::print(PlanPrinter& /*out*/)
   // Print the predicate (debugging only)
{
   return "false";
}
//---------------------------------------------------------------------------
void Selection::Variable::eval(Result& result)
   // Evaluate the predicate
{
   result.setId(reg->value);
}
//---------------------------------------------------------------------------
string Selection::Variable::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return out.formatRegister(reg);
}
//---------------------------------------------------------------------------
void Selection::ConstantLiteral::eval(Result& result)
   // Evaluate the predicate
{
   result.setId(id);
}
//---------------------------------------------------------------------------
string Selection::ConstantLiteral::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return out.formatValue(id);
}
//---------------------------------------------------------------------------
void Selection::TemporaryConstantLiteral::eval(Result& result)
   // Evaluate the predicate
{
   result.setLiteral(value);
}
//---------------------------------------------------------------------------
string Selection::TemporaryConstantLiteral::print(PlanPrinter& /*out*/)
   // Print the predicate (debugging only)
{
   return value;
}
//---------------------------------------------------------------------------
void Selection::ConstantIRI::eval(Result& result)
   // Evaluate the predicate
{
   result.setId(id);
}
//---------------------------------------------------------------------------
string Selection::ConstantIRI::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return out.formatValue(id);
}
//---------------------------------------------------------------------------
void Selection::TemporaryConstantIRI::eval(Result& result)
   // Evaluate the predicate
{
   result.setIRI(value);
}
//---------------------------------------------------------------------------
string Selection::TemporaryConstantIRI::print(PlanPrinter& /*out*/)
   // Print the predicate (debugging only)
{
   return value;
}
//---------------------------------------------------------------------------
void Selection::FunctionCall::setSelection(Selection* s)
   // Set the selection
{
   Predicate::setSelection(s);
   for (vector<Predicate*>::iterator iter=args.begin(),limit=args.end();iter!=limit;++iter)
      (*iter)->setSelection(s);
}
//---------------------------------------------------------------------------
void Selection::FunctionCall::eval(Result& result)
   // Evaluate the predicate
{
   result.setId(~0u); // XXX perform the call
}
//---------------------------------------------------------------------------
string Selection::FunctionCall::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   string result="<"+func+">(";
   for (vector<Predicate*>::iterator iter=args.begin(),limit=args.end();iter!=limit;++iter) {
      if (iter!=args.begin())
         result+=",";
      result+=(*iter)->print(out);
   }
   result+=")";
   return result;
}
//---------------------------------------------------------------------------
void Selection::BuiltinStr::eval(Result& result)
   // Evaluate the predicate
{
   input->eval(result);
   result.ensureString(selection);
   result.flags|=Result::typeAvailable;
   result.type=Type::Literal;
}
//---------------------------------------------------------------------------
string Selection::BuiltinStr::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return "str("+input->print(out)+")";
}
//---------------------------------------------------------------------------
void Selection::BuiltinLang::eval(Result& result)
   // Evaluate the predicate
{
   Result i;
   input->eval(result);
   i.ensureType(selection);

   if (i.type!=Type::CustomLanguage) {
      result.setLiteral("");
   } else {
      result.ensureSubType(selection);
      result.setLiteral(i.subTypeValue);
   }
}
//---------------------------------------------------------------------------
string Selection::BuiltinLang::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return "lang("+input->print(out)+")";
}
//---------------------------------------------------------------------------
void Selection::BuiltinLangMatches::eval(Result& result)
   // Evaluate the predicate
{
   Result l,r;
   left->eval(l);
   l.ensureType(selection);

   if (l.type!=Type::CustomLanguage) {
      result.setBoolean(false);
      return;
   }
   l.ensureSubType(selection);

   right->eval(r);
   r.ensureString(selection);

   result.setBoolean(l.subTypeValue==r.value); // XXX implement language range checks
}
//---------------------------------------------------------------------------
string Selection::BuiltinLangMatches::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return  "langMatches("+left->print(out)+","+right->print(out)+")";
}
//---------------------------------------------------------------------------
void Selection::BuiltinDatatype::eval(Result& result)
   // Evaluate the predicate
{
   Result i;
   input->eval(result);
   i.ensureType(selection);

   switch (i.type) {
      case Type::URI: result.setLiteral("http://www.w3.org/2001/XMLSchema#URI"); break;
      case Type::Literal:
      case Type::CustomLanguage:
      case Type::String: result.setLiteral("http://www.w3.org/2001/XMLSchema#string"); break;
      case Type::Integer: result.setLiteral("http://www.w3.org/2001/XMLSchema#integer"); break;
      case Type::Decimal: result.setLiteral("http://www.w3.org/2001/XMLSchema#decimal"); break;
      case Type::Double: result.setLiteral("http://www.w3.org/2001/XMLSchema#double"); break;
      case Type::Boolean: result.setLiteral("http://www.w3.org/2001/XMLSchema#boolean"); break;
      case Type::CustomType: i.ensureSubType(selection); result.setLiteral(i.subTypeValue); break;
   }
}
//---------------------------------------------------------------------------
string Selection::BuiltinDatatype::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return "datatype("+input->print(out)+")";
}
//---------------------------------------------------------------------------
void Selection::BuiltinBound::eval(Result& result)
   // Evaluate the predicate
{
   result.setBoolean(~reg->value);
}
//---------------------------------------------------------------------------
string Selection::BuiltinBound::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return "bound("+out.formatRegister(reg)+")";
}
//---------------------------------------------------------------------------
void Selection::BuiltinSameTerm::eval(Result& result)
   // Evaluate the predicate
{
   Result l,r;
   left->eval(l);
   right->eval(r);

   // Cheap case
   if (l.hasId()&&r.hasId()) {
      result.setBoolean(l.id==r.id);
      return;
   }

   // Expensive tests
   l.ensureType(selection);
   r.ensureType(selection);
   if ((l.type!=r.type)||(Type::hasSubType(l.type)&&(l.subType!=r.subType))) {
      result.setBoolean(false);
      return;
   }
   l.ensureString(selection);
   r.ensureString(selection);
   result.setBoolean(l.value==r.value);
}
//---------------------------------------------------------------------------
string Selection::BuiltinSameTerm::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return "sameTerm("+left->print(out)+","+right->print(out)+")";
}
//---------------------------------------------------------------------------
void Selection::BuiltinIsIRI::eval(Result& result)
   // Evaluate the predicate
{
   Result i;
   input->eval(i);
   i.ensureType(selection);
   result.setBoolean(i.type==Type::URI);
}
//---------------------------------------------------------------------------
string Selection::BuiltinIsIRI::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return "isIRI("+input->print(out)+")";
}
//---------------------------------------------------------------------------
void Selection::BuiltinIsBlank::eval(Result& result)
   // Evaluate the predicate
{
   Result i;
   input->eval(i);
   i.ensureType(selection);
   if (i.type!=Type::URI) {
      result.setBoolean(false);
   } else {
      i.ensureString(selection);
      result.setBoolean(i.value.substr(0,2)=="_:");
   }
}
//---------------------------------------------------------------------------
string Selection::BuiltinIsBlank::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return "isBlanl("+input->print(out)+")";
}
//---------------------------------------------------------------------------
void Selection::BuiltinIsLiteral::eval(Result& result)
   // Evaluate the predicate
{
   Result i;
   input->eval(i);
   i.ensureType(selection);
   result.setBoolean(i.type!=Type::URI);
}
//---------------------------------------------------------------------------
string Selection::BuiltinIsLiteral::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   return "isLiteral("+input->print(out)+")";
}
//---------------------------------------------------------------------------
Selection::BuiltinRegEx::~BuiltinRegEx()
   // Destructor
{
   delete arg1;
   delete arg2;
   delete arg3;
}
//---------------------------------------------------------------------------
void Selection::BuiltinRegEx::setSelection(Selection* s)
   // Set the selection
{
   Predicate::setSelection(s);
   arg1->setSelection(s);
   arg2->setSelection(s);
   if (arg3) arg3->setSelection(s);
}
//---------------------------------------------------------------------------
bool rdf3xRegExMatch(const string& text,const string& pattern)
   // Evaluate a SPARQL REGEX
{
   // std::regex construction is expensive and a filter re-evaluates the same
   // pattern for every tuple, so keep the compiled automaton. A filter has one
   // pattern in practice, which is why a single-entry cache is enough.
   static string cachedPattern;
   static std::regex cached;
   static bool valid=false;
   if ((!valid)||(cachedPattern!=pattern)) {
      cached.assign(pattern,std::regex::ECMAScript);
      cachedPattern=pattern;
      valid=true;
   }
   // regex_search, not regex_match: SPARQL REGEX tests whether the pattern
   // occurs in the string, so an unanchored pattern matches a substring and
   // "^Journal" matches "Journal 1 (1940)". The old tr1 code used regex_match
   // (whole-string), which made every anchored prefix pattern return false.
   return std::regex_search(text,cached);
}
//---------------------------------------------------------------------------
void Selection::BuiltinRegEx::eval(Result& result)
   // Evaluate the predicate
{
   Result text,pattern;
   arg1->eval(text);
   arg2->eval(pattern);

   try {
      pattern.ensureString(selection);
      text.ensureString(selection);
      result.setBoolean(rdf3xRegExMatch(text.value,pattern.value));
   } catch (const std::regex_error&) {
      // An unparsable pattern is a type error in SPARQL; RDF-3X has no error
      // value, so the filter rejects the tuple.
      result.setBoolean(false);
   }
}
//---------------------------------------------------------------------------
string Selection::BuiltinRegEx::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   string result="regex("+arg1->print(out)+","+arg2->print(out);
   if (arg3) {
      result+=",";
      result+=arg3->print(out);
   }
   result+=")";
   return result;
}
//---------------------------------------------------------------------------
void Selection::BuiltinIn::setSelection(Selection* s)
   // Set the selection
{
   Predicate::setSelection(s);
   probe->setSelection(s);
   for (vector<Predicate*>::iterator iter=args.begin(),limit=args.end();iter!=limit;++iter)
      (*iter)->setSelection(s);
}
//---------------------------------------------------------------------------
void Selection::BuiltinIn::eval(Result& result)
   // Evaluate the predicate
{
   Result p,c;
   probe->eval(p);

   for (vector<Predicate*>::iterator iter=args.begin(),limit=args.end();iter!=limit;++iter) {
      (*iter)->eval(c);
      if (p.hasId()&&c.hasId()) {
         if (p.id==c.id) {
            result.setBoolean(true);
            return;
         }
      } else {
         p.ensureString(selection);
         c.ensureString(selection);
         if (p.value==c.value) {
            result.setBoolean(true);
            return;
         }
      }
   }
   result.setBoolean(false);
}
//---------------------------------------------------------------------------
string Selection::BuiltinIn::print(PlanPrinter& out)
   // Print the predicate (debugging only)
{
   string result="in("+probe->print(out);
   for (vector<Predicate*>::iterator iter=args.begin(),limit=args.end();iter!=limit;++iter) {
      result+=",";
      result+=(*iter)->print(out);
   }
   result+=")";
   return result;
}
//---------------------------------------------------------------------------
Selection::Selection(Operator* input,Runtime& runtime,Predicate* predicate,double expectedOutputCardinality)
   : Operator(expectedOutputCardinality),input(input),runtime(runtime),predicate(predicate)
   // Constructor
{
}
//---------------------------------------------------------------------------
Selection::~Selection()
   // Destructor
{
   delete predicate;
   delete input;
}
//---------------------------------------------------------------------------
unsigned Selection::first()
   // Produce the first tuple
{
   observedOutputCardinality=0;
   predicate->setSelection(this);

   // Get the first tuple
   unsigned count=input->first();
   if (!count) return 0;

   // Match?
   if (predicate->check()) {
      observedOutputCardinality+=count;
      return count;
   }

   // Get the next one
   return next();
}
//---------------------------------------------------------------------------
unsigned Selection::next()
   // Produce the next tuple
{
   while (true) {
      // Retrieve the next tuple
      unsigned count=input->next();
      if (!count) return 0;

      // Match?
      if (predicate->check()) {
         observedOutputCardinality+=count;
         return count;
      }
   }
}
//---------------------------------------------------------------------------
void Selection::print(PlanPrinter& out)
   // Print the operator tree. Debugging only.
{
   out.beginOperator("Selection",expectedOutputCardinality,observedOutputCardinality);
   out.addGenericAnnotation(predicate->print(out));
   input->print(out);
   out.endOperator();
}
//---------------------------------------------------------------------------
void Selection::addMergeHint(Register* reg1,Register* reg2)
   // Add a merge join hint
{
   input->addMergeHint(reg1,reg2);
}
//---------------------------------------------------------------------------
llvm::Value* Selection::makeMergeSkipSlot(IRCompilationContext& ctx,Register* key)
   // Codegen: pass the skip target through to the input
   // A selection only removes tuples, it does not reorder them, so the input
   // is still sorted on `key`. If the merge join has established that no
   // partner below some value exists, no tuple the predicate lets through can
   // match below that value either -- skipping the input is safe.
{
   return input->makeMergeSkipSlot(ctx,key);
}
//---------------------------------------------------------------------------
void Selection::getAsyncInputCandidates(Scheduler& scheduler)
   // Register parts of the tree that can be executed asynchronous
{
   input->getAsyncInputCandidates(scheduler);
}
//---------------------------------------------------------------------------
void Selection::produce(IRCompilationContext &ctx) {
   input->produce(ctx);
}

void Selection::consume(IRCompilationContext &ctx) {
   auto &B = ctx.B;

   llvm::Value *passed = predicate->emitIR(ctx);

   auto *passBB = llvm::BasicBlock::Create(ctx.llvmCtx, "sel.pass", ctx.queryFn);
   auto *contBB = llvm::BasicBlock::Create(ctx.llvmCtx, "sel.cont", ctx.queryFn);

   B.CreateCondBr(passed, passBB, contBB);

   B.SetInsertPoint(passBB);
   parent->consume(ctx);
   if (!B.GetInsertBlock()->getTerminator())
      B.CreateBr(contBB);

   B.SetInsertPoint(contBB);
}
//---------------------------------------------------------------------------
// emitIR implementations for simple predicates
//---------------------------------------------------------------------------

// Codegen convention: an id-valued expression is emitted as an i32 (a
// dictionary id), a numeric-valued expression (the result of arithmetic) as a
// double. The LLVM type of an emitted value therefore tells us which world it
// lives in, and lets us pick a sound operation below.
namespace {
   bool isNumeric(llvm::Value* v) {
      return v->getType()->isFloatingPointTy();
   }
   // Decode an operand to its numeric (double) value. Numeric operands are
   // passed through; dictionary ids are decoded through the runtime helper.
   llvm::Value* toNumeric(IRCompilationContext& ctx, llvm::Value* v) {
      if (isNumeric(v))
         return v;
      return ctx.B.CreateCall(ctx.fn_idToDouble, {ctx.runtimeOpaque, v}, "id2d");
   }
   // Parse a constant whose whole text is a number. Lets us tell numeric
   // literals (usable in arithmetic) apart from string literals / IRIs.
   bool parseNumber(const std::string& s, double& out) {
      try {
         size_t pos = 0;
         out = std::stod(s, &pos);
         return pos == s.size();
      } catch (...) {
         return false;
      }
   }
}

llvm::Value* Selection::Predicate::emitIR(IRCompilationContext& ctx) {
   throw std::runtime_error("emitIR not implemented for this predicate type");
}

llvm::Value* Selection::Variable::emitIR(IRCompilationContext& ctx) {
   auto it = ctx.values.find(reg);
   if (it != ctx.values.end()) {
      llvm::Value *val = it->second;
      if (val->getType()->isPointerTy()) {
         val = ctx.B.CreateLoad(ctx.i32(), val, "var.load");
      }

      return val;
   }
   return ctx.B.getInt32(0);
}

llvm::Value* Selection::ConstantLiteral::emitIR(IRCompilationContext& ctx) {
   return ctx.B.getInt32(id);
}

llvm::Value* Selection::ConstantIRI::emitIR(IRCompilationContext& ctx) {
   return ctx.B.getInt32(id);
}

llvm::Value* Selection::Null::emitIR(IRCompilationContext& ctx) {
   return ctx.B.getInt32(~0u);
}

llvm::Value* Selection::False::emitIR(IRCompilationContext& ctx) {
   return ctx.B.getInt1(false);
}

// Comparisons keep using the order-preserving dictionary comparison
// (rdf3x_compare_ids) when both sides are plain ids. As soon as one side is a
// computed number (e.g. the right side of ?age > 31 + 5), we cannot compare
// against an id any more, so we decode the id side to its numeric value and
// compare the two doubles directly.
namespace {
   // The text of a constant that has to be compared as a string: one the
   // dictionary does not hold (so it has no id) and that is not a number
   // either (numbers are compared as doubles, see TemporaryConstantLiteral).
   const std::string* stringConstantText(Selection::Predicate* p) {
      const std::string* text = p->temporaryConstantText();
      double num;
      if (text && parseNumber(*text, num))
         return 0;
      return text;
   }

   // Emit the three-way comparison behind < and <=, strcmp-style.
   //
   // Normally both sides are dictionary ids and ordering goes through the
   // order-preserving dictionary comparison. A constant the dictionary does not
   // hold is the exception -- FILTER (?birth > "1950-01-01"^^xsd:date) over
   // xsd:dateTime values, say. It has no id, so comparing its ~0u placeholder
   // answers nonsense; the id side is compared against the constant's text
   // instead, exactly as the interpreter's Less::eval does. Only the other side
   // is emitted, so the absent constant costs no per-tuple dictionary lookup.
   llvm::Value* emitThreeWayCompare(IRCompilationContext& ctx,
                                    Selection::Predicate* left,
                                    Selection::Predicate* right) {
      if (const std::string* text = stringConstantText(right)) {
         llvm::Value* str = ctx.B.CreateGlobalStringPtr(*text, "cmp.str");
         return ctx.B.CreateCall(ctx.fn_compareIdStr,
                                 {ctx.runtimeOpaque, left->emitIR(ctx), str, ctx.B.getInt32(text->size())},
                                 "cmp");
      }
      if (const std::string* text = stringConstantText(left)) {
         llvm::Value* str = ctx.B.CreateGlobalStringPtr(*text, "cmp.str");
         // id-vs-constant, so the sense of the result is inverted
         llvm::Value* c = ctx.B.CreateCall(ctx.fn_compareIdStr,
                                           {ctx.runtimeOpaque, right->emitIR(ctx), str, ctx.B.getInt32(text->size())},
                                           "cmp.swapped");
         return ctx.B.CreateNeg(c, "cmp");
      }
      return 0;
   }
}

llvm::Value* Selection::Less::emitIR(IRCompilationContext& ctx) {
   if (llvm::Value* cmp = emitThreeWayCompare(ctx, left, right))
      return ctx.B.CreateICmpSLT(cmp, ctx.B.getInt32(0), "cmp.lt");
   llvm::Value *lval = left->emitIR(ctx);
   llvm::Value *rval = right->emitIR(ctx);
   if (isNumeric(lval) || isNumeric(rval))
      return ctx.B.CreateFCmpOLT(toNumeric(ctx, lval), toNumeric(ctx, rval), "cmp.lt");
   llvm::Value *result = ctx.B.CreateCall(ctx.fn_compareIds, {ctx.runtimeOpaque, lval, rval}, "cmp");
   return ctx.B.CreateICmpSLT(result, ctx.B.getInt32(0), "cmp.lt");
}

llvm::Value* Selection::LessOrEqual::emitIR(IRCompilationContext& ctx) {
   if (llvm::Value* cmp = emitThreeWayCompare(ctx, left, right))
      return ctx.B.CreateICmpSLE(cmp, ctx.B.getInt32(0), "cmp.le");
   llvm::Value *lval = left->emitIR(ctx);
   llvm::Value *rval = right->emitIR(ctx);
   if (isNumeric(lval) || isNumeric(rval))
      return ctx.B.CreateFCmpOLE(toNumeric(ctx, lval), toNumeric(ctx, rval), "cmp.le");
   llvm::Value *result = ctx.B.CreateCall(ctx.fn_compareIds, {ctx.runtimeOpaque, lval, rval}, "cmp");
   return ctx.B.CreateICmpSLE(result, ctx.B.getInt32(0), "cmp.le");
}

llvm::Value* Selection::Equal::emitIR(IRCompilationContext& ctx) {
   llvm::Value *lval = left->emitIR(ctx);
   llvm::Value *rval = right->emitIR(ctx);
   if (isNumeric(lval) || isNumeric(rval))
      return ctx.B.CreateFCmpOEQ(toNumeric(ctx, lval), toNumeric(ctx, rval), "cmp.eq");
   // Both sides are plain dictionary ids: the dictionary is canonical, so term
   // equality is just id equality. This mirrors the interpreter's cheap case in
   // Equal::eval (l.hasId()&&r.hasId() => l.id==r.id) and avoids the two
   // per-tuple dictionary lookups inside rdf3x_compare_ids — the dominant cost
   // on equality filters over large intermediate results.
   return ctx.B.CreateICmpEQ(lval, rval, "cmp.eq");
}

llvm::Value* Selection::NotEqual::emitIR(IRCompilationContext& ctx) {
   llvm::Value *lval = left->emitIR(ctx);
   llvm::Value *rval = right->emitIR(ctx);
   if (isNumeric(lval) || isNumeric(rval))
      return ctx.B.CreateFCmpONE(toNumeric(ctx, lval), toNumeric(ctx, rval), "cmp.ne");
   // Both sides are plain dictionary ids: term inequality is id inequality (see
   // Equal::emitIR). Mirrors the interpreter's cheap id case and skips the two
   // per-tuple dictionary lookups in rdf3x_compare_ids.
   return ctx.B.CreateICmpNE(lval, rval, "cmp.ne");
}

// Arithmetic operates on the actual numeric values, never on dictionary ids.
// Operands are decoded to doubles and the result is a double (a numeric-valued
// expression), so any enclosing comparison takes the numeric path above.
llvm::Value* Selection::Plus::emitIR(IRCompilationContext& ctx) {
   llvm::Value *lval = toNumeric(ctx, left->emitIR(ctx));
   llvm::Value *rval = toNumeric(ctx, right->emitIR(ctx));
   return ctx.B.CreateFAdd(lval, rval, "add");
}

llvm::Value* Selection::Minus::emitIR(IRCompilationContext& ctx) {
   llvm::Value *lval = toNumeric(ctx, left->emitIR(ctx));
   llvm::Value *rval = toNumeric(ctx, right->emitIR(ctx));
   return ctx.B.CreateFSub(lval, rval, "sub");
}

llvm::Value* Selection::Mul::emitIR(IRCompilationContext& ctx) {
   llvm::Value *lval = toNumeric(ctx, left->emitIR(ctx));
   llvm::Value *rval = toNumeric(ctx, right->emitIR(ctx));
   return ctx.B.CreateFMul(lval, rval, "mul");
}

llvm::Value* Selection::Div::emitIR(IRCompilationContext& ctx) {
   llvm::Value *lval = toNumeric(ctx, left->emitIR(ctx));
   llvm::Value *rval = toNumeric(ctx, right->emitIR(ctx));
   return ctx.B.CreateFDiv(lval, rval, "div");
}

llvm::Value* Selection::And::emitIR(IRCompilationContext& ctx) {
   llvm::Value *lval = left->emitIR(ctx);
   llvm::Value *rval = right->emitIR(ctx);
   return ctx.B.CreateAnd(lval, rval, "and");
}

llvm::Value* Selection::Or::emitIR(IRCompilationContext& ctx) {
   llvm::Value *lval = left->emitIR(ctx);
   llvm::Value *rval = right->emitIR(ctx);
   return ctx.B.CreateOr(lval, rval, "or");
}

llvm::Value* Selection::Not::emitIR(IRCompilationContext& ctx) {
   llvm::Value *ival = input->emitIR(ctx);
   return ctx.B.CreateNot(ival, "not");
}

llvm::Value* Selection::Neg::emitIR(IRCompilationContext& ctx) {
   llvm::Value *ival = toNumeric(ctx, input->emitIR(ctx));
   return ctx.B.CreateFNeg(ival, "neg");
}

llvm::Value* Selection::TemporaryConstantLiteral::emitIR(IRCompilationContext& ctx) {
   // A numeric literal carries its value directly (and may feed arithmetic);
   // a string literal is resolved to a dictionary id at runtime so comparisons
   // go through the string-aware rdf3x_compare_ids.
   double num;
   if (parseNumber(value, num))
      return llvm::ConstantFP::get(ctx.dbl(), num);
   llvm::Value* str = ctx.B.CreateGlobalStringPtr(value, "lit.str");
   return ctx.B.CreateCall(ctx.fn_lookupId,
                           {ctx.runtimeOpaque, str, ctx.B.getInt32(value.size()), ctx.B.getInt32(0)},
                           "lit.id");
}

llvm::Value* Selection::BuiltinRegEx::emitIR(IRCompilationContext& ctx) {
   // The pattern has to be known at compile time: the automaton is built from
   // it, not from a dictionary id. A pattern that happens to be a stored term,
   // or the optional flags argument, is left to the interpreter -- rare enough
   // that a fallback is better than a second code path.
   const std::string* pattern = arg2->temporaryConstantText();
   if ((!pattern) || arg3)
      throw std::runtime_error("regex: only a constant pattern without flags is compiled");

   llvm::Value* text = arg1->emitIR(ctx);
   if (isNumeric(text))
      throw std::runtime_error("regex: numeric argument");

   llvm::Value* str = ctx.B.CreateGlobalStringPtr(*pattern, "re.pat");
   llvm::Value* m = ctx.B.CreateCall(ctx.fn_regexMatch,
                                     {ctx.runtimeOpaque, text, str, ctx.B.getInt32(pattern->size())},
                                     "re.match");
   return ctx.B.CreateICmpNE(m, ctx.B.getInt32(0), "re.bool");
}

llvm::Value* Selection::TemporaryConstantIRI::emitIR(IRCompilationContext& ctx) {
   // An IRI is always a string value; resolve it to a dictionary id so that
   // comparisons use the string-aware rdf3x_compare_ids.
   llvm::Value* str = ctx.B.CreateGlobalStringPtr(value, "iri.str");
   return ctx.B.CreateCall(ctx.fn_lookupId,
                           {ctx.runtimeOpaque, str, ctx.B.getInt32(value.size()), ctx.B.getInt32(1)},
                           "iri.id");
}
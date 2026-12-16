//
// Created by daniel on 5/15/26.
//
#include <iostream>
#include <ostream>
#include <regex>
#include <string>

#include "../../include/rts/segment/AggregatedFactsSegment.hpp"
#include "../../include/rts/segment/FullyAggregatedFactsSegment.hpp"
#include "rts/segment/FactsSegment.hpp"
#include "rts/segment/AggregatedFactsSegment.hpp"
#include "rts/database/Database.hpp"
#include "rts/runtime/Runtime.hpp"
#include "rts/operator/AggregatedIndexScan.hpp"
#include "rts/operator/FullyAggregatedIndexScan.hpp"
#include "rts/operator/IndexScan.hpp"
#include "rts/operator/Selection.hpp"
#include "rts/operator/MergeJoin.hpp"
#include "rts/operator/MergeUnion.hpp"
#include "rts/operator/HashJoin.hpp"
#include "rts/operator/HashGroupify.hpp"
#include "rts/operator/NestedLoopJoin.hpp"
#include "rts/operator/Sort.hpp"
#include "infra/util/Type.hpp"
#include "rts/segment/DictionarySegment.hpp"

extern "C" {
// Runtime Helpers for MergeJoin Operator
void rdf3x_mj_clear(void* p) {
    static_cast<MergeJoin*>(p)->buffer.clear();
}
// The tail width is passed in rather than read from op->leftTail: cursor mode
// may buffer either child (a merge join is symmetric, so codegen picks
// whichever side can be a cursor), and the generated code knows the width as a
// compile-time constant anyway -- which also lets the inliner unroll the loop.
void rdf3x_mj_append(void* p, unsigned count, unsigned key, const unsigned* tail, unsigned tailWidth) {
    MergeJoin* op = static_cast<MergeJoin*>(p);
    op->buffer.push_back(count);
    op->buffer.push_back(key);
    for (unsigned i = 0; i < tailWidth; i++)
        op->buffer.push_back(tail[i]);
}
unsigned rdf3x_mj_size(void* p, unsigned stride) {
    MergeJoin* op = static_cast<MergeJoin*>(p);
    return op->buffer.size() / stride;
}
const unsigned* rdf3x_mj_base(void* p) {
    MergeJoin* op = static_cast<MergeJoin*>(p);
    return op->buffer.empty() ? nullptr : op->buffer.data();
}
// The same three over the group buffer. A probe collects the current
// equal-key group into it while a cursor may be reading `buffer`.
void rdf3x_mjg_clear(void* p) {
    static_cast<MergeJoin*>(p)->groupBuffer.clear();
}
void rdf3x_mjg_append(void* p, unsigned count, unsigned key, const unsigned* tail, unsigned tailWidth) {
    MergeJoin* op = static_cast<MergeJoin*>(p);
    op->groupBuffer.push_back(count);
    op->groupBuffer.push_back(key);
    for (unsigned i = 0; i < tailWidth; i++)
        op->groupBuffer.push_back(tail[i]);
}
const unsigned* rdf3x_mjg_base(void* p) {
    MergeJoin* op = static_cast<MergeJoin*>(p);
    return op->groupBuffer.empty() ? nullptr : op->groupBuffer.data();
}

// Runtime Helpers for MergeUnion Operator
// Only the left (build) side is materialized, as (count,value) pairs (stride 2).
// The right side streams and probes into this buffer, so no second buffer is
// needed. Both inputs arrive already sorted by value.
void rdf3x_munion_clear(void* p) {
    static_cast<MergeUnion*>(p)->buffer.clear();
}
void rdf3x_munion_append(void* p, unsigned count, unsigned value) {
    MergeUnion* op = static_cast<MergeUnion*>(p);
    op->buffer.push_back(count);
    op->buffer.push_back(value);
}
unsigned rdf3x_munion_size(void* p) {
    return static_cast<MergeUnion*>(p)->buffer.size() / 2;
}
const unsigned* rdf3x_munion_base(void* p) {
    MergeUnion* op = static_cast<MergeUnion*>(p);
    return op->buffer.empty() ? nullptr : op->buffer.data();
}

// Runtime Helpers for HashJoin Operator
void rdf3x_hj_clear(void* p) {
    static_cast<HashJoin*>(p)->cgBuildClear();
}
void rdf3x_hj_append(void* p, unsigned count, unsigned key, const unsigned* tail) {
    static_cast<HashJoin*>(p)->cgBuildAppend(count, key, tail);
}
void rdf3x_hj_build_done(void* p) {
    static_cast<HashJoin*>(p)->cgBuildDone();
}
const void* rdf3x_hj_lookup(void* p, unsigned key) {
    return static_cast<HashJoin*>(p)->cgLookup(key);
}
const void* rdf3x_hj_entry_next(const void* e) {
    return HashJoin::cgEntryNext(e);
}
unsigned rdf3x_hj_entry_count(const void* e) {
    return HashJoin::cgEntryCount(e);
}
const unsigned* rdf3x_hj_entry_values(const void* e) {
    return HashJoin::cgEntryValues(e);
}

// Runtime Helpers for HashGroupify Operator
void rdf3x_groupify_clear(void* p) {
    static_cast<HashGroupify*>(p)->cgClear();
}
void rdf3x_groupify_append(void* p, unsigned count, const unsigned* vals) {
    static_cast<HashGroupify*>(p)->cgAppend(count, vals);
}
void rdf3x_groupify_run(void* p) {
    static_cast<HashGroupify*>(p)->cgFinalize();
}
const void* rdf3x_groupify_head(void* p) {
    return static_cast<HashGroupify*>(p)->cgHead();
}
const void* rdf3x_groupify_group_next(const void* g) {
    return HashGroupify::cgGroupNext(g);
}
unsigned rdf3x_groupify_group_count(const void* g) {
    return HashGroupify::cgGroupCount(g);
}
const unsigned* rdf3x_groupify_group_values(const void* g) {
    return HashGroupify::cgGroupValues(g);
}

// Runtime Helpers for NestedLoopJoin Operator (cross product buffer)
void rdf3x_nlj_clear(void* p) {
    static_cast<NestedLoopJoin*>(p)->buffer.clear();
}
void rdf3x_nlj_append(void* p, unsigned count, const unsigned* values) {
    NestedLoopJoin* op = static_cast<NestedLoopJoin*>(p);
    op->buffer.push_back(count);
    for (unsigned i = 0, n = op->valueCount(); i < n; i++)
        op->buffer.push_back(values[i]);
}
unsigned rdf3x_nlj_size(void* p) {
    NestedLoopJoin* op = static_cast<NestedLoopJoin*>(p);
    return op->buffer.size() / (1 + op->valueCount());
}
const unsigned* rdf3x_nlj_base(void* p) {
    NestedLoopJoin* op = static_cast<NestedLoopJoin*>(p);
    return op->buffer.empty() ? nullptr : op->buffer.data();
}

// Runtime Helpers for Sort Operator
void rdf3x_sort_clear(void* p) {
    static_cast<Sort*>(p)->buffer.clear();
}
void rdf3x_sort_append(void* p, unsigned count, const unsigned* values) {
    Sort* op = static_cast<Sort*>(p);
    op->buffer.push_back(count);
    for (unsigned i = 0, n = op->valueCount(); i < n; i++)
        op->buffer.push_back(values[i]);
}
void rdf3x_sort_run(void* p) {
    static_cast<Sort*>(p)->sortBuffer();
}
unsigned rdf3x_sort_size(void* p) {
    Sort* op = static_cast<Sort*>(p);
    return op->buffer.size() / (1 + op->valueCount());
}
const unsigned* rdf3x_sort_base(void* p) {
    Sort* op = static_cast<Sort*>(p);
    return op->buffer.empty() ? nullptr : op->buffer.data();
}

// Generic Runtime Helpers
Database *rdf3x_get_database(Runtime *runtime) {
    return &runtime->getDatabase();
}

static bool isNumeric(Type::ID t) {
    return t == Type::Integer || t == Type::Decimal || t == Type::Double;
}

// Compare two lexical forms, strcmp-style. Numeric on both sides compares as
// numbers, everything else as bytes.
static int compareLexical(const char *ls, const char *le, Type::ID lt,
                          const char *rs, const char *re, Type::ID rt) {
    if (isNumeric(lt) && isNumeric(rt)) {
        double a = std::stod(std::string(ls, le)); // [start,stop) → no null needed
        double b = std::stod(std::string(rs, re));
        return (a < b) ? -1 : (a > b) ? 1 : 0;
    }

    // string / URI / literal → lexicographic over the byte ranges
    size_t ln = le - ls, rn = re - rs, n = std::min(ln, rn);
    int c = std::memcmp(ls, rs, n);
    if (c) return c;
    // Equal prefix: the shorter string sorts first, identical ranges are equal
    return (ln < rn) ? -1 : (ln > rn) ? 1 : 0;
}

// returns <0, 0, >0  (strcmp-style)
unsigned rdf3x_compare_ids(Runtime *runtime, unsigned lid, unsigned rid) {
    DictionarySegment &dict = runtime->getDatabase().getDictionary();

    // lookupById leaves its out-parameters untouched when the id is not a
    // dictionary term (~0u, which is what rdf3x_lookup_id returns for a
    // constant the database does not hold). Reading them then compares
    // uninitialized pointers, so an unresolvable id has to be handled here.
    // Ordering against such a constant is not expressible in id space at all --
    // rdf3x_compare_id_str below is the path that gets it right -- so the only
    // sound answer here is "different", which keeps == and != correct.
    const char *ls, *le, *rs, *re;
    Type::ID lt = Type::URI, rt = Type::URI;
    unsigned lsub = 0, rsub = 0;
    bool lok = dict.lookupById(lid, ls, le, lt, lsub);
    bool rok = dict.lookupById(rid, rs, re, rt, rsub);
    if (!lok || !rok)
        return lok ? 1 : static_cast<unsigned>(-1);

    return compareLexical(ls, le, lt, rs, re, rt);
}

// Compare a dictionary id against a literal string that is NOT a dictionary
// term, strcmp-style (id on the left). An order comparison against a constant
// the database does not store -- FILTER (?d > "1950-01-01"^^xsd:date) over
// xsd:dateTime values, say -- cannot go through ids, because the constant has
// no id. Compare the lexical forms instead, exactly as the interpreter's
// Selection::Less does.
unsigned rdf3x_compare_id_str(Runtime *runtime, unsigned id, const char *str, unsigned len) {
    DictionarySegment &dict = runtime->getDatabase().getDictionary();

    const char *ls, *le;
    Type::ID lt = Type::URI;
    unsigned lsub = 0;
    if (!dict.lookupById(id, ls, le, lt, lsub))
        return static_cast<unsigned>(-1);

    // The constant's type is unknown here, so compare as bytes unless the id
    // side is numeric and the constant parses as a number too.
    Type::ID rt = Type::Literal;
    if (isNumeric(lt)) {
        try {
            size_t pos = 0;
            std::stod(std::string(str, len), &pos);
            if (pos == len) rt = lt;
        } catch (...) { /* not a number: fall through to a byte compare */ }
    }
    return compareLexical(ls, le, lt, str, str + len, rt);
}

// Resolve a literal/IRI string constant to its dictionary id, or ~0u if the
// value is not stored in the database. Lets string-valued temporary
// constants flow through rdf3x_compare_ids like any other id, so string
// comparisons keep working (a value absent from the dictionary yields ~0u,
// which never compares equal to a stored term).
unsigned rdf3x_lookup_id(Runtime *runtime, const char *str, unsigned len, unsigned isIRI) {
    DictionarySegment &dict = runtime->getDatabase().getDictionary();
    unsigned id = ~0u;
    Type::ID type = isIRI ? Type::URI : Type::Literal;
    if (!dict.lookup(std::string(str, len), type, 0, id))
        return ~0u;
    return id;
}

// Evaluate a SPARQL REGEX over the lexical form of a dictionary id. Shares
// rdf3xRegExMatch with the interpreter so the two engines cannot disagree, and
// mirrors Selection::Result::ensureString, which yields "NULL" for an id the
// dictionary cannot resolve.
unsigned rdf3x_regex_match(Runtime *runtime, unsigned id, const char *pattern, unsigned patternLen) {
    DictionarySegment &dict = runtime->getDatabase().getDictionary();

    const char *start, *stop;
    Type::ID type = Type::URI;
    unsigned subType = 0;
    std::string text;
    if ((~id) && dict.lookupById(id, start, stop, type, subType))
        text.assign(start, stop);
    else
        text = "NULL";

    try {
        return rdf3xRegExMatch(text, std::string(pattern, patternLen)) ? 1 : 0;
    } catch (const std::regex_error &) {
        return 0;
    }
}

// Decode a dictionary id into its numeric value.
// Used by arithmetic predicates, which must operate on the actual numbers
// and not on the (meaningless) dictionary ids.
double rdf3x_id_to_double(Runtime *runtime, unsigned id) {
    DictionarySegment &dict = runtime->getDatabase().getDictionary();

    const char *s, *e;
    Type::ID t = Type::URI;
    unsigned sub = 0;
    if (!(~id) || !dict.lookupById(id, s, e, t, sub))
        return 0.0;
    try {
        return std::stod(std::string(s, e));
    } catch (...) {
        return 0.0;
    }
}

// HELPERS FOR INDEXSCAN OPERATOR
FactsSegment::Scan *rdf3x_scan_create() {
    return new FactsSegment::Scan();
}

// Same, but skipping-enabled: the hint lives in the IndexScan operator, which
// outlives the scan. Without a hint FactsSegment::Scan::readNextPage walks every
// leaf via the next-page pointer, so a generated scan could never use the domain
// restrictions a hash-join build publishes.
FactsSegment::Scan *rdf3x_scan_create_hinted(void *op) {
    IndexScan *scan = static_cast<IndexScan *>(op);
    return new FactsSegment::Scan(Operator::disableSkipping ? 0 : scan->getCgHint());
}

void rdf3x_scan_destroy(FactsSegment::Scan *s) {
    delete s;
}

bool rdf3x_scan_first(FactsSegment::Scan *s, FactsSegment *f) {
    return s->first(*f);
}

bool rdf3x_scan_first_with_bounds(FactsSegment::Scan *s, FactsSegment *segment, unsigned start1, unsigned start2,
                                  unsigned start3) {
    return s->first(*segment, start1, start2, start3);
}

bool rdf3x_scan_next(FactsSegment::Scan *s) {
    return s->next();
}

void rdf3x_scan_close(FactsSegment::Scan *s) {
    s->close();
}

FactsSegment *rdf3x_get_facts(Database *db, int order) {
    return &db->getFacts(static_cast<Database::DataOrder>(order));
}

bool rdf3x_read_next_page_fact_segment(FactsSegment::Scan *s) {
    return s->readNextPage(true);
}

const FactsSegment::Triple *rdf3x_get_pos_fact_segment(FactsSegment::Scan *f) {
    return f->pos;
}

const FactsSegment::Triple *rdf3x_get_pos_limit_fact_segment(FactsSegment::Scan *f) {
    return f->posLimit;
}

// RUNTIME HELPERS FOR AGGREGATED INDEX SCAN
AggregatedFactsSegment::Scan *rdf3x_aggregated_scan_create() {
    return new AggregatedFactsSegment::Scan();
}

// Skipping-enabled variant, see rdf3x_scan_create_hinted.
AggregatedFactsSegment::Scan *rdf3x_aggregated_scan_create_hinted(void *op) {
    AggregatedIndexScan *scan = static_cast<AggregatedIndexScan *>(op);
    return new AggregatedFactsSegment::Scan(Operator::disableSkipping ? 0 : scan->getCgHint());
}

void rdf3x_aggregated_scan_destroy(AggregatedFactsSegment::Scan *s) {
    delete s;
}

AggregatedFactsSegment *rdf3x_get_aggregated_facts(Database *db, int order) {
    return &db->getAggregatedFacts(static_cast<Database::DataOrder>(order));
}

bool rdf3x_aggregated_scan_first(AggregatedFactsSegment::Scan *s, AggregatedFactsSegment *f) {
    return s->first(*f);
}

bool rdf3x_aggregated_scan_first_with_bounds(AggregatedFactsSegment::Scan *s, AggregatedFactsSegment *segment,
                                             unsigned start1, unsigned start2) {
    return s->first(*segment, start1, start2);
}

bool rdf3x_aggregated_scan_next(AggregatedFactsSegment::Scan *s) {
    return s->next();
}

void rdf3x_aggregated_scan_close(AggregatedFactsSegment::Scan *s) {
    s->close();
}

bool rdf3x_read_next_page_aggregate_fact_segment(AggregatedFactsSegment::Scan *s) {
    return s->readNextPage(true);
}

const AggregatedFactsSegment::Scan::Triple *rdf3x_get_pos_aggregated_fact_segment(AggregatedFactsSegment::Scan *f) {
    return f->pos;
}

const AggregatedFactsSegment::Scan::Triple *
rdf3x_get_pos_limit_aggregated_fact_segment(AggregatedFactsSegment::Scan *f) {
    return f->posLimit;
}

// RUNTIME HELPERS FOR FULLY AGGREGATED INDEX SCAN
FullyAggregatedFactsSegment::Scan *rdf3x_fully_aggregated_scan_create() {
    return new FullyAggregatedFactsSegment::Scan();
}

// Same, but skipping-enabled; see rdf3x_scan_create_hinted. Without a hint a
// generated fully-aggregated scan walks every leaf via the next-page pointer,
// so it could never be the skipping probe side of a merge join.
FullyAggregatedFactsSegment::Scan *rdf3x_fully_aggregated_scan_create_hinted(void *op) {
    FullyAggregatedIndexScan *scan = static_cast<FullyAggregatedIndexScan *>(op);
    return new FullyAggregatedFactsSegment::Scan(
        Operator::disableSkipping ? 0 : scan->getCgHint());
}

void rdf3x_fully_aggregated_scan_destroy(FullyAggregatedFactsSegment::Scan *s) {
    delete s;
}

FullyAggregatedFactsSegment *rdf3x_get_fully_aggregated_facts(Database *db, int order) {
    return &db->getFullyAggregatedFacts(static_cast<Database::DataOrder>(order));
}

bool rdf3x_fully_aggregated_scan_first(FullyAggregatedFactsSegment::Scan *s, FullyAggregatedFactsSegment *f) {
    return s->first(*f);
}

bool rdf3x_fully_aggregated_scan_first_with_bounds(FullyAggregatedFactsSegment::Scan *s,
                                                   FullyAggregatedFactsSegment *segment, unsigned start1) {
    return s->first(*segment, start1);
}

bool rdf3x_fully_aggregated_scan_next(FullyAggregatedFactsSegment::Scan *s) {
    return s->next();
}

void rdf3x_fully_aggregated_scan_close(FullyAggregatedFactsSegment::Scan *s) {
    s->close();
}

bool rdf3x_read_next_page_fully_aggregate_fact_segment(FullyAggregatedFactsSegment::Scan *s) {
    return s->readNextPage(true);
}

const FullyAggregatedFactsSegment::Scan::Triple *rdf3x_get_pos_fully_aggregated_fact_segment(
    FullyAggregatedFactsSegment::Scan *f) {
    return f->pos;
}

const FullyAggregatedFactsSegment::Scan::Triple *rdf3x_get_pos_limit_fully_aggregated_fact_segment(
    FullyAggregatedFactsSegment::Scan *f) {
    return f->posLimit;
}
}

// HINTED SCAN WRAPPERS (cursor-mode MergeJoin)
// Compiled code writes into the targets array (bound prefix once at open,
// the partner's current key before each advance); the hint feeds it to the
// segment scan on page transitions, turning long forward skips into B-tree
// re-descends — the compiled analog of IndexScan::Hint. The monotone
// "only ever raise, reset lower columns" protocol matches the interpreted
// hints, so mid-group page flips can never move the scan backwards.
// A column's contribution to the hint: the target written by compiled code,
// then the register's domain. Both may only raise the value; a raise resets
// the lower-order columns. This is the union of the targets protocol and
// IndexScan::CgHint, so a cursor skips on selection domains as well as on
// its merge partner's key.
static inline bool hintColumn(unsigned target, const Register *reg, unsigned &value) {
    bool raised = false;
    if (target > value) { value = target; raised = true; }
    if (reg && reg->domain) {
        unsigned v = reg->domain->nextCandidate(value);
        if (v > value) { value = v; raised = true; }
    }
    return raised;
}

struct HintedFactsScan {
    struct TargetsHint : FactsSegment::Scan::Hint {
        unsigned targets[3] = {0, 0, 0};
        const Register *regs[3] = {nullptr, nullptr, nullptr};
        void next(unsigned &value1, unsigned &value2, unsigned &value3) {
            if (hintColumn(targets[0], regs[0], value1)) { value2 = 0; value3 = 0; }
            if (hintColumn(targets[1], regs[1], value2)) { value3 = 0; }
            hintColumn(targets[2], regs[2], value3);
        }
    } hint;
    FactsSegment::Scan scan{&hint};
};

struct HintedAggregatedScan {
    struct TargetsHint : AggregatedFactsSegment::Scan::Hint {
        unsigned targets[2] = {0, 0};
        const Register *regs[2] = {nullptr, nullptr};
        void next(unsigned &value1, unsigned &value2) {
            if (hintColumn(targets[0], regs[0], value1)) { value2 = 0; }
            hintColumn(targets[1], regs[1], value2);
        }
    } hint;
    AggregatedFactsSegment::Scan scan{&hint};
};

struct HintedFullyAggregatedScan {
    struct TargetsHint : FullyAggregatedFactsSegment::Scan::Hint {
        unsigned targets[1] = {0};
        const Register *regs[1] = {nullptr};
        void next(unsigned &value1) {
            hintColumn(targets[0], regs[0], value1);
        }
    } hint;
    FullyAggregatedFactsSegment::Scan scan{&hint};
};

extern "C" {
void *rdf3x_hinted_scan_create(const Register *r1, const Register *r2, const Register *r3) {
    HintedFactsScan *p = new HintedFactsScan();
    p->hint.regs[0] = r1; p->hint.regs[1] = r2; p->hint.regs[2] = r3;
    return p;
}
void rdf3x_hinted_scan_destroy(void *p) {
    delete static_cast<HintedFactsScan *>(p);
}
FactsSegment::Scan *rdf3x_hinted_scan_scan(void *p) {
    return &static_cast<HintedFactsScan *>(p)->scan;
}
unsigned *rdf3x_hinted_scan_targets(void *p) {
    return static_cast<HintedFactsScan *>(p)->hint.targets;
}

void *rdf3x_hinted_aggregated_scan_create(const Register *r1, const Register *r2) {
    HintedAggregatedScan *p = new HintedAggregatedScan();
    p->hint.regs[0] = r1; p->hint.regs[1] = r2;
    return p;
}
void rdf3x_hinted_aggregated_scan_destroy(void *p) {
    delete static_cast<HintedAggregatedScan *>(p);
}
AggregatedFactsSegment::Scan *rdf3x_hinted_aggregated_scan_scan(void *p) {
    return &static_cast<HintedAggregatedScan *>(p)->scan;
}
unsigned *rdf3x_hinted_aggregated_scan_targets(void *p) {
    return static_cast<HintedAggregatedScan *>(p)->hint.targets;
}

void *rdf3x_hinted_fully_aggregated_scan_create(const Register *r1) {
    HintedFullyAggregatedScan *p = new HintedFullyAggregatedScan();
    p->hint.regs[0] = r1;
    return p;
}
void rdf3x_hinted_fully_aggregated_scan_destroy(void *p) {
    delete static_cast<HintedFullyAggregatedScan *>(p);
}
FullyAggregatedFactsSegment::Scan *rdf3x_hinted_fully_aggregated_scan_scan(void *p) {
    return &static_cast<HintedFullyAggregatedScan *>(p)->scan;
}
unsigned *rdf3x_hinted_fully_aggregated_scan_targets(void *p) {
    return static_cast<HintedFullyAggregatedScan *>(p)->hint.targets;
}
}

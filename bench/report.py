#!/usr/bin/env python3
import csv, sys, statistics as st
from collections import defaultdict

skipped={}

def load(paths):
    rows=[]
    for p in paths:
        with open(p) as f:
            for r in csv.DictReader(f):
                r["mode"]=r.get("mode") or "warm"
                if r["status"]!="ok":
                    skipped.setdefault((r["benchmark"],r["database"],r["mode"],r["query"]),
                                       set()).add(r["status"])
                    continue
                for k in ("ir_gen_us","linking_us","ir_opt_us","jit_us","exec_us","total_us"):
                    r[k]=int(r[k]) if r[k] else None
                rows.append(r)
    return rows

def agg(vals):
    vals=[v for v in vals if v is not None]
    if not vals: return None
    return dict(median=st.median(vals)/1000, mean=st.mean(vals)/1000,
                mn=min(vals)/1000, mx=max(vals)/1000, n=len(vals),
                spread=100*(max(vals)-min(vals))/max(vals))

def main(paths):
    rows=load(paths)
    if not rows and not skipped: sys.exit("no rows at all -- did the run fail?")
    by=defaultdict(list)
    for r in rows: by[(r["benchmark"],r["database"],r["mode"],r["query"],r["engine"])].append(r)

    totals=defaultdict(dict)

    suites=sorted({(r["benchmark"],r["database"],r["mode"]) for r in rows}
                  | {(b,d,m) for (b,d,m,_) in skipped},
                  key=lambda x:(x[0],x[1],x[2]!="warm",x[2]))
    for suite,db,mode in suites:
        qs=sorted({r["query"] for r in rows
                   if r["benchmark"]==suite and r["database"]==db and r["mode"]==mode}
                  | {q for (b,d,m,q) in skipped if b==suite and d==db and m==mode},
                  key=lambda x:(len(x),x))
        print(f"\n{'='*78}\n{suite}  on  {db}  [{mode} cache]\n{'='*78}")
        print(f"{'query':>6} | {'compiled':>10} {'interpreted':>12} {'speedup':>8} | "
              f"{'exec only':>10} {'compile':>9} {'spread':>7}")
        print("-"*78)
        tc=ti=te=0.0; measured=0
        for q in qs:
            c=agg([r["total_us"] for r in by[(suite,db,mode,q,"compiled")]])
            i=agg([r["total_us"] for r in by[(suite,db,mode,q,"interpreted")]])
            ce=agg([r["exec_us"] for r in by[(suite,db,mode,q,"compiled")]])
            comp=None
            if c and ce: comp=c["median"]-ce["median"]
            sp=f"{i['median']/c['median']:.2f}x" if c and i and c["median"] else "-"
            print(f"{q:>6} | {c['median']:9.1f}ms {i['median']:11.1f}ms {sp:>8} | "
                  f"{ce['median']:9.1f}ms {comp:8.1f}ms {c['spread']:6.1f}%"
                  if c and i and ce
                  else f"{q:>6} | {'/'.join(sorted(skipped.get((suite,db,mode,q),{'NO DATA'}))):<40}"
                       f" -- not a measurement")
            if c and i and ce: measured+=1
            if c: tc+=c["median"]
            if i: ti+=i["median"]
            if ce: te+=ce["median"]
        print("-"*78)
        sp=f"{ti/tc:.2f}x" if tc else "-"
        print(f"{'TOTAL':>6} | {tc:9.1f}ms {ti:11.1f}ms {sp:>8} | {te:9.1f}ms {tc-te:8.1f}ms")
        print(f"\n  execution-only speedup (compiled vs interpreted): "
              f"{ti/te:.2f}x" if te else "")
        n=max(measured,1)
        print(f"  measured {measured} of {len(qs)} queries"
              + ("" if measured==len(qs) else "  (rest not measurable -- see above)"))
        print(f"  compilation overhead: {tc-te:.1f}ms total, {(tc-te)/n:.1f}ms per measured query")
        print(f"  break-even: compilation pays off once execution saving "
              f"exceeds {(tc-te)/n:.0f}ms per query")
        totals[(suite,db)][mode]=dict(compiled=tc,interpreted=ti,exec=te)

    both=[(k,v) for k,v in totals.items() if "warm" in v and "cold" in v]
    if both:
        print(f"\n{'='*78}\ncold vs warm\n{'='*78}")
        print(f"{'suite':>22} | {'engine':>11} | {'warm':>9} {'cold':>9} "
              f"{'I/O share':>10}")
        print("-"*78)
        for (suite,db),v in both:
            for engine in ("compiled","interpreted"):
                w,c=v["warm"][engine],v["cold"][engine]
                io=f"{100*(c-w)/c:9.1f}%" if c else "        -"
                print(f"{suite+'/'+db:>22} | {engine:>11} | {w:8.1f}ms {c:8.1f}ms {io:>10}")
            sw=v["warm"]["interpreted"]/v["warm"]["compiled"] if v["warm"]["compiled"] else 0
            sc=v["cold"]["interpreted"]/v["cold"]["compiled"] if v["cold"]["compiled"] else 0
            print(f"{'':>22} | {'speedup':>11} | {sw:8.2f}x {sc:8.2f}x")
            print("-"*78)
        print("  I/O share = the fraction of the cold time that warm runs avoid,")
        print("  i.e. how much of the cold measurement is reading the database.")

if __name__=="__main__":
    if len(sys.argv)<2: sys.exit("usage: report.py <results.csv> [more.csv ...]")
    main(sys.argv[1:])

# Include platform dependent makefiles
ifeq ($(OS),Windows_NT)
include Makefile.nt
else
include Makefile.unix
endif

PREFIX:=bin/

# Runtime helpers, as LLVM bitcode. rdf3xcompiler links this module into every
# query it JITs. It is only buildable where a clang is available; the variable
# stays empty otherwise so the rest of the build still works.
ifneq ($(CLANGXX),)
ifneq ($(LLVMLINK),)
# RuntimeHelper.cpp holds the rdf3x_* entry points the generated code calls.
# HashJoin.cpp is here because those entry points are only thin wrappers: the
# work happens in HashJoin::cgLookup / cgBuildAppend, which run once per tuple.
# With their bodies absent from the module the JIT emits an opaque call per
# tuple; with them present the inliner absorbs them into the generated loop,
# worth -31% execution on c2, -13% on c3, -8% on b2.
#
# Adding more files here is usually a loss, because everything in this module
# is re-optimized by the O2 pipeline on every single query:
#   - HashGroupify.cpp was measured and removed: +30ms IR optimization for no
#     execution gain on any of the nine yago queries.
#   - Per-page work like FactsSegment.cpp cannot help at all; readNextPage runs
#     once per page and its cost is internal, not call overhead.
# Measure IR-optimization time as well as execution before adding anything.
runtimehelper_src:=rts/segment/RuntimeHelper.cpp rts/operator/HashJoin.cpp
runtimehelper_bc:=$(PREFIX)RuntimeHelper.bc
runtimehelper_parts:=$(addprefix $(PREFIX),$(runtimehelper_src:.cpp=.bc))
else
$(warning no llvm-link found: $(PREFIX)RuntimeHelper.bc will not be rebuilt, so rdf3xcompiler may run against stale bitcode)
endif
else
$(warning no clang++ found: $(PREFIX)RuntimeHelper.bc will not be rebuilt, so rdf3xcompiler may run against stale bitcode)
endif

#############################################################################
# Default target
all: $(PREFIX)rdf3xcompiler$(EXEEXT) $(PREFIX)rdf3xdump$(EXEEXT) $(PREFIX)rdf3xload$(EXEEXT) $(PREFIX)rdf3xquery$(EXEEXT) $(PREFIX)rdf3xupdate$(EXEEXT) $(PREFIX)rdf3xembedded$(EXEEXT) $(PREFIX)rdf3xreorg$(EXEEXT)

#############################################################################
# Collect all sources

include cts/LocalMakefile
include infra/LocalMakefile
include makeutil/LocalMakefile
include rts/LocalMakefile
include gtest/LocalMakefile
include test/LocalMakefile
include api/LocalMakefile

ifeq ($(LINEEDITOR),1)
src_lineeditor:=lineeditor/LineInput.cpp lineeditor/LineEditor.cpp lineeditor/Terminal.cpp lineeditor/Display.cpp lineeditor/Buffer.cpp
endif

include tools/LocalMakefile


source:=$(src_cts) $(src_infra) $(src_rts) $(src_tools) $(src_lineeditor)

#############################################################################
# Dependencies

generatedependencies=$(call nativefile,$(PREFIX)makeutil/getdep) -o$(basename $@).d $(IFLAGS) $< $(basename $@)$(OBJEXT) $(genheaders) $(GENERATED-$<)

ifneq ($(IGNORE_DEPENDENCIES),1)
-include $(addprefix $(PREFIX),$(source:.cpp=.d)) $(addsuffix .d,$(basename $(wildcard $(generatedsource))))
endif

#############################################################################
# Compiling

compile=$(CXX) -c $(TARGET)$(call nativefile,$@) $(CXXFLAGS) $(CXXFLAGS-$(firstword $(subst /, ,$<))) $(IFLAGS) $(IFLAGS-$(firstword $(subst /, ,$<))) $(call nativefile,$<)

$(PREFIX)%$(OBJEXT): %.cpp $(PREFIX)makeutil/getdep$(EXEEXT)
	$(checkdir)
	$(generatedependencies)
	$(compile)

#############################################################################
# Runtime helper bitcode
#
# The helpers in RuntimeHelper.cpp reach into operator objects (MergeJoin's
# buffer, NestedLoopJoin's valueCount, ...) and the JIT'd code inherits their
# field offsets from this bitcode. If it is built from headers older than the
# executable's, the generated code reads the wrong offsets and corrupts memory
# at run time instead of failing to link -- so this must track the headers,
# which is what the generated .d file below is for.
#
# clang is used regardless of $(CXX): the module has to be LLVM bitcode.

ifneq ($(runtimehelper_bc),)
# One module per source, then merged. The dependency files are named
# <part>.bc.d rather than <part>.d: the .o rule already claims the latter for
# the same sources, and the two must not overwrite each other.
$(PREFIX)%.bc: %.cpp
	$(checkdir)
	$(CLANGXX) -emit-llvm -c $(BCFLAGS) $(IFLAGS) -MMD -MF $@.d -MT $@ -o $@ $<

$(runtimehelper_bc): $(runtimehelper_parts)
	$(checkdir)
	$(LLVMLINK) -o $@ $^

ifneq ($(IGNORE_DEPENDENCIES),1)
-include $(addsuffix .d,$(runtimehelper_parts))
endif
endif

#############################################################################
# Cleanup

clean:
	find bin -name '*.d' -delete -o -name '*.o' -delete -o -name '*.bc' -delete -o '(' -perm -u=x '!' -type d ')' -delete

#############################################################################
# Executable

$(PREFIX)query: $(addprefix $(PREFIX),$(source:.cpp=$(OBJEXT)))


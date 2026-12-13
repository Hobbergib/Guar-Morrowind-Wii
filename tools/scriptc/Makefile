# scriptc, the converter's script compiler (scriptc.cpp), built with the
# host's C++ compiler:  make -C tools/scriptc  (or make scriptc at the top).
CXX      ?= c++
CXXFLAGS := -std=c++20 -O2 -w -I ../../third_party/openmw
OUT      := build
OPENMW   := ../../third_party/openmw/components
SOURCES  := scriptc.cpp $(wildcard $(OPENMW)/compiler/*.cpp) $(OPENMW)/misc/messageformatparser.cpp
OBJECTS  := $(patsubst %.cpp,$(OUT)/obj/%.o,$(subst ../../third_party/openmw/,,$(SOURCES)))
HEADERS  := $(wildcard $(OPENMW)/*/*.hpp $(OPENMW)/*/*/*.hpp)
EXE      := $(OUT)/scriptc$(if $(filter Windows_NT,$(OS)),.exe,)
# Which compiler built it: changing it (or a build from before this file,
# say a PowerPC one made with devkitPPC's CXX) builds everything again.
STAMP    := $(OUT)/compiler.txt

.PHONY: all clean FORCE
all: $(EXE)

$(STAMP): FORCE
	@mkdir -p $(OUT)
	@echo '$(CXX) $(CXXFLAGS)' | cmp -s - $@ || echo '$(CXX) $(CXXFLAGS)' > $@

$(EXE): $(OBJECTS)
	$(CXX) -o $@ $(OBJECTS)

$(OUT)/obj/scriptc.o: scriptc.cpp $(HEADERS) $(STAMP)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c -o $@ $<

$(OUT)/obj/components/%.o: $(OPENMW)/%.cpp $(HEADERS) $(STAMP)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c -o $@ $<

clean:
	rm -rf $(OUT)

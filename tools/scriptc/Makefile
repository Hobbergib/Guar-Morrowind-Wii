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

.PHONY: all clean
all: $(EXE)

$(EXE): $(OBJECTS)
	$(CXX) -o $@ $^

$(OUT)/obj/scriptc.o: scriptc.cpp $(HEADERS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c -o $@ $<

$(OUT)/obj/components/%.o: $(OPENMW)/%.cpp $(HEADERS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c -o $@ $<

clean:
	rm -rf $(OUT)

LIBS = build/libsdsl.a build/libdivsufsort.a build/libdivsufsort64.a
CXX = c++
FLAGS = -O3 -std=c++17 -ffp-contract=off -D_POSIX_C_SOURCE=200809L -D_DARWIN_C_SOURCE
INC = -I. -IOPST -isystem "OPST/third_party/sdsl/include" -isystem "OPST/third_party/divsufsort/include"
all: bin/PEC bin/PEC-Pair bin/PEC-PF bin/EFO-Miner bin/OPF-Miner bin/OUTO-Miner bin/OPST
bin/PEC bin/PEC-Pair bin/PEC-PF: bin/%: %.cpp
	@mkdir -p bin
	$(CXX) $(FLAGS) $< -o $@
bin/EFO-Miner bin/OPF-Miner bin/OUTO-Miner: bin/%: %.cpp
	@mkdir -p bin
	$(CXX) $(FLAGS) $< -o $@
build/opst.o: OPST/OPST.cpp
	@mkdir -p build
	$(CXX) $(FLAGS) $(INC) -fmacro-prefix-map=OPST/third_party=../mining-only/third_party -Wno-deprecated-declarations -c $< -o $@
build/node.o: OPST/node.cpp
	@mkdir -p build
	$(CXX) $(FLAGS) $(INC) -c $< -o $@
bin/OPST: OPST/opst_multi.cpp build/opst.o build/node.o $(LIBS)
	@mkdir -p bin
	$(CXX) $(FLAGS) $(INC) -fmacro-prefix-map=OPST/third_party=../mining-only/third_party -Wno-deprecated-declarations $^ -pthread -o $@

CC = cc
AR = ar
LIB_CXXFLAGS = -fmacro-prefix-map=OPST/third_party=third_party -O3 -std=c++17 -ffp-contract=off -D_POSIX_C_SOURCE=200809L
CFLAGS = -fmacro-prefix-map=OPST/third_party=third_party -O3 -std=c11 -DHAVE_CONFIG_H=1
LIB_INCLUDES = -isystem OPST/third_party/sdsl/include -isystem OPST/third_party/divsufsort/include
SDSL_SRC = $(wildcard OPST/third_party/sdsl/src/*.cpp)
SDSL_OBJ = $(patsubst OPST/third_party/sdsl/src/%.cpp,build/sdsl/%.o,$(SDSL_SRC))
DIV_SRC = $(wildcard OPST/third_party/divsufsort/src/*.c)
DIV_OBJ = $(patsubst OPST/third_party/divsufsort/src/%.c,build/div32/%.o,$(DIV_SRC))
DIV64_OBJ = $(patsubst OPST/third_party/divsufsort/src/%.c,build/div64/%.o,$(DIV_SRC))
build/sdsl/%.o: OPST/third_party/sdsl/src/%.cpp
	@mkdir -p build/sdsl
	$(CXX) $(LIB_CXXFLAGS) -Wno-deprecated-declarations $(LIB_INCLUDES) -pthread -c $< -o $@
build/div32/%.o: OPST/third_party/divsufsort/src/%.c
	@mkdir -p build/div32
	$(CC) $(CFLAGS) $(LIB_INCLUDES) -c $< -o $@
build/div64/%.o: OPST/third_party/divsufsort/src/%.c
	@mkdir -p build/div64
	$(CC) $(CFLAGS) -DBUILD_DIVSUFSORT64 $(LIB_INCLUDES) -c $< -o $@
build/libsdsl.a: $(SDSL_OBJ)
	$(AR) rcs $@ $^
build/libdivsufsort.a: $(DIV_OBJ)
	$(AR) rcs $@ $^
build/libdivsufsort64.a: $(DIV64_OBJ)
	$(AR) rcs $@ $^

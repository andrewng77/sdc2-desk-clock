# PC simulator: upstream firmware/src + firmware/lib/model compiled against shim/, with the port's patches (port/patches) applied
# to a copy under $(BUILD)/up (upstream itself is never edited). The ESP-IDF build compiles the same patched sources.
BUILD   ?= build
WX      := ../port/weather
SL      := ../port/slide
TP      := ../port/third_party
PATCHED := $(shell ../port/patches/apply.sh $(BUILD)/up >&2 && echo $(BUILD)/up)
FW      := $(PATCHED)
CXX     ?= g++
CC      ?= gcc
SAN     ?=
# SAN=address,undefined (BUILD=build-asan) for the sanitizer run.
FLAGS   := -O1 -g -no-pie -fno-pie $(if $(SAN),-fsanitize=$(SAN) -fno-omit-frame-pointer,)
INC     := -Ishim -I$(WX) -I$(SL) -I$(TP)/littlefs -I$(TP)/tjpgd -I$(TP)/AnimatedGIF -I$(FW)/src -I$(FW)/lib/model -I$(FW)/include -Ithird_party/ArduinoJson
DEFS    := -DARDUINO=10607 -DSMOOTH_FONT=1 -DFW_VERSION=\"sim\"
# Upstream is compiled as-is (its own warnings are its business); shim and main are held to -Wall -Wextra.
# -fpermissive: store.cpp / api.cpp do uint32_t(&_FS_start), a 32-bit pointer cast that only the ESP8266 accepts.
UPSTREAM_CXX := -std=gnu++17 -fpermissive -w $(FLAGS) $(INC) $(DEFS)
SHIM_CXX     := -std=gnu++17 -Wall -Wextra -Wno-unused-parameter $(FLAGS) $(INC) $(DEFS)

# portal.cpp, wifisetup.cpp and the QR code are replaced by shim/setup_stubs.cpp (see there).
UP_SRC  := $(filter-out %/portal.cpp %/wifisetup.cpp,$(wildcard $(FW)/src/*.cpp) $(wildcard $(FW)/lib/model/*.cpp))
SHIM_SRC := $(wildcard shim/*.cpp) $(WX)/forecast.cpp $(wildcard $(SL)/*.cpp) main.cpp viewer.cpp
# vendored third-party code (port/third_party), compiled -w like upstream: littlefs (read-only, no malloc), tjpgd, AnimatedGIF
LFS_DEFS := -DLFS_READONLY -DLFS_NO_MALLOC -DLFS_NO_ASSERT -DLFS_NO_DEBUG -DLFS_NO_WARN -DLFS_NO_ERROR
TP_OBJ  := $(BUILD)/tp/lfs.o $(BUILD)/tp/lfs_util.o $(BUILD)/tp/tjpgd.o $(BUILD)/tp/AnimatedGIF.o
OBJ     := $(patsubst %.cpp,%.o,$(UP_SRC)) $(patsubst %.cpp,$(BUILD)/%.o,$(subst ../,,$(SHIM_SRC))) $(TP_OBJ)
BIN     := $(BUILD)/deskclock-sim

# Flash layout the firmware's store.cpp reads from linker symbols (stock 4M2M: data area 0x200000..0x3FA000).
LDSYM   := -Wl,--defsym=_FS_start=0x40400000 -Wl,--defsym=_FS_end=0x405FA000 -Wl,--defsym=_FS_block=0x2000 -Wl,--defsym=_FS_page=0x100

all: $(BIN)

$(BIN): $(OBJ)
	$(CXX) $(FLAGS) -o $@ $(OBJ) $(LDSYM)

$(BUILD)/up/%.o: $(BUILD)/up/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(UPSTREAM_CXX) -MMD -c $< -o $@

$(BUILD)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(SHIM_CXX) -MMD -c $< -o $@

$(BUILD)/tp/lfs.o $(BUILD)/tp/lfs_util.o: $(BUILD)/tp/%.o: $(TP)/littlefs/%.c
	@mkdir -p $(dir $@)
	$(CC) -w $(FLAGS) $(LFS_DEFS) -MMD -c $< -o $@

$(BUILD)/tp/tjpgd.o: $(TP)/tjpgd/tjpgd.c
	@mkdir -p $(dir $@)
	$(CC) -w -fwrapv $(FLAGS) -I$(TP)/tjpgd -MMD -c $< -o $@

$(BUILD)/tp/AnimatedGIF.o: $(TP)/AnimatedGIF/AnimatedGIF.cpp
	@mkdir -p $(dir $@)
	$(CXX) -w -std=gnu++17 $(FLAGS) $(INC) $(DEFS) -MMD -c $< -o $@

$(BUILD)/port/%.o: ../port/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(SHIM_CXX) -MMD -c $< -o $@

run: $(BIN)
	$(BIN)

clean:
	rm -rf build build-asan

-include $(OBJ:.o=.d)
.PHONY: all run clean

# Builds the wmbus_common library natively (no ESPHome, no ESP32) together
# with a small decoder, so the "// Test:" blocks of the drivers can be run on
# a PC and in CI:  make -C tests/host test
CXX      ?= g++
SRC_DIR  := ../../components/wmbus_common
BUILD    := build
CXXFLAGS ?= -O1 -g
CXXFLAGS += -std=gnu++17 -Wno-deprecated-declarations -I stubs -I $(BUILD)/inc -I $(SRC_DIR) -include stubs/host_compat.h

SOURCES  := $(wildcard $(SRC_DIR)/*.cpp)
OBJECTS  := $(patsubst $(SRC_DIR)/%.cpp,$(BUILD)/%.o,$(SOURCES))

.PHONY: all test clean
all: $(BUILD)/decode

$(BUILD)/%.o: $(SRC_DIR)/%.cpp $(wildcard $(SRC_DIR)/*.h) | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

# The component headers include each other as esphome/components/<name>/...
$(BUILD)/inc/esphome/components: | $(BUILD)
	mkdir -p $(BUILD)/inc/esphome
	ln -sfn $(abspath ../../components) $@

$(BUILD)/decode.o: decode.cpp ../../components/wmbus_meter/field_text.h $(BUILD)/inc/esphome/components | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

# Drivers register themselves from static initializers, so link the objects
# directly (not through an archive) to keep every driver.
$(BUILD)/decode: $(OBJECTS) $(BUILD)/decode.o
	$(CXX) $(CXXFLAGS) $^ -o $@

$(BUILD):
	mkdir -p $@

test: $(BUILD)/decode
	python3 ../run_driver_tests.py --decoder $(BUILD)/decode $(ARGS)

clean:
	rm -rf $(BUILD)

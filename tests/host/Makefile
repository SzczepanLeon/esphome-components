# Builds the wmbus_common library natively (no ESPHome, no ESP32) together
# with a small decoder, so the "// Test:" blocks of the drivers can be run on
# a PC and in CI:  make -C tests/host test
CXX      ?= g++
CC       ?= gcc
SRC_DIR  := ../../components/wmbus_common
BUILD    := build
CXXFLAGS ?= -O1 -g
CFLAGS   ?= -O1 -g
CXXFLAGS += -std=gnu++17 -Wno-deprecated-declarations -I stubs -I $(BUILD)/inc -I $(SRC_DIR) -include stubs/host_compat.h
CFLAGS   += -I $(SRC_DIR)

SOURCES   := $(wildcard $(SRC_DIR)/*.cpp)
C_SOURCES := $(wildcard $(SRC_DIR)/*.c)
OBJECTS   := $(patsubst $(SRC_DIR)/%.cpp,$(BUILD)/%.o,$(SOURCES)) $(patsubst $(SRC_DIR)/%.c,$(BUILD)/%.o,$(C_SOURCES))

.PHONY: all test clean
all: $(BUILD)/decode $(BUILD)/decode_esphome_tz $(BUILD)/routing

$(BUILD)/%.o: $(SRC_DIR)/%.cpp $(wildcard $(SRC_DIR)/*.h) | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/%.o: $(SRC_DIR)/%.c $(SRC_DIR)/xmq.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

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

$(BUILD)/routing.o: routing.cpp ../../components/wmbus_radio/packet.h $(wildcard $(SRC_DIR)/*.h) $(BUILD)/inc/esphome/components | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/packet.o: ../../components/wmbus_radio/packet.cpp ../../components/wmbus_radio/packet.h ../../components/wmbus_radio/decode3of6.h $(wildcard $(SRC_DIR)/*.h) $(BUILD)/inc/esphome/components | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/decode3of6.o: ../../components/wmbus_radio/decode3of6.cpp ../../components/wmbus_radio/decode3of6.h $(BUILD)/inc/esphome/components | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/routing: $(OBJECTS) $(BUILD)/routing.o $(BUILD)/packet.o $(BUILD)/decode3of6.o
	$(CXX) $(CXXFLAGS) $^ -o $@

# Same decoder with ESPHome's localtime_r() override (see the shim).
$(BUILD)/esphome_localtime_shim.o: esphome_localtime_shim.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/decode_esphome_tz: $(OBJECTS) $(BUILD)/decode.o $(BUILD)/esphome_localtime_shim.o
	$(CXX) $(CXXFLAGS) $^ -o $@

$(BUILD):
	mkdir -p $@

test: $(BUILD)/decode $(BUILD)/decode_esphome_tz $(BUILD)/routing
	python3 ../test_codegen.py
	$(BUILD)/routing
	python3 ../run_driver_tests.py --decoder $(BUILD)/decode $(ARGS)
	WMBUS_TEST_SHARED_HEADER=1 python3 ../run_driver_tests.py --decoder $(BUILD)/decode $(ARGS)
	WMBUS_TEST_SHARED_HEADER=1 WMBUS_TEST_NO_EXPLANATIONS=1 python3 ../run_driver_tests.py --decoder $(BUILD)/decode $(ARGS)
	@echo "--- again as on ESPHome (localtime_r replaced, mktime in UTC)"
	TZ=UTC python3 ../run_driver_tests.py --decoder $(BUILD)/decode_esphome_tz $(ARGS)

clean:
	rm -rf $(BUILD)

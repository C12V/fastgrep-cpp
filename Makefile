CXX       := g++
CXXFLAGS  := -std=c++20 -O2 -Wall -Wextra -pthread -Iinclude
LDFLAGS   := -pthread

BUILD_DIR := build
TARGET    := $(BUILD_DIR)/fastgrep
TEST_BIN  := $(BUILD_DIR)/test_fastgrep

LIB_SRCS  := src/options.cpp \
             src/matcher.cpp \
             src/scanner.cpp \
             src/formatter.cpp

LIB_OBJS  := $(patsubst src/%.cpp,$(BUILD_DIR)/%.o,$(LIB_SRCS))
MAIN_OBJ  := $(BUILD_DIR)/main.o
TEST_OBJ  := $(BUILD_DIR)/test_fastgrep.o

.PHONY: all test clean

all: $(TARGET)

$(BUILD_DIR):
	@mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/%.o: src/%.cpp | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(TEST_OBJ): tests/test_fastgrep.cpp | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(TARGET): $(LIB_OBJS) $(MAIN_OBJ)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)

$(TEST_BIN): $(LIB_OBJS) $(TEST_OBJ)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)

test: $(TARGET) $(TEST_BIN)
	./$(TEST_BIN)

clean:
	rm -rf $(BUILD_DIR) *.o fastgrep test_fastgrep

CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Iinclude
LDFLAGS  ?= -pthread -lcurl

BIN_DIR := bin

.PHONY: all clean

all: $(BIN_DIR)/mini_crawler

$(BIN_DIR):
	mkdir -p $(BIN_DIR)

$(BIN_DIR)/mini_crawler: src/main.cpp include/ThreadSafeQueue.h | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) src/main.cpp -o $@ $(LDFLAGS)

clean:
	rm -rf $(BIN_DIR)

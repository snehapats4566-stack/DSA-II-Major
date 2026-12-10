CXX      := clang++
CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -Wpedantic -Iinclude
TARGET   := external_sorting
SRCS     := src/main.cpp \
            src/generate_logs.cpp \
            src/in_memory_sort.cpp \
            src/external_sort.cpp \
            src/k_way_merge.cpp \
            src/benchmark.cpp \
            src/validation.cpp

all: $(TARGET)

$(TARGET): $(SRCS)
	$(CXX) $(CXXFLAGS) $(SRCS) -o $(TARGET)

run: $(TARGET)
	./$(TARGET) --repeats 3

test: $(TARGET)
	./$(TARGET) --skip-benchmarks

graphs:
	python3 graphs/plot_graphs.py

clean:
	rm -f $(TARGET)

.PHONY: all run test graphs clean

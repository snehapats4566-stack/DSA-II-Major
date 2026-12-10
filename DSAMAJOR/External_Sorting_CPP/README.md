# External Sorting for Huge Log Files (C++17)
### External-Memory Algorithms & K-Way Merge

A complete C++17 academic Data Structures & Algorithms implementation comparing **In-Memory Sorting (`std::sort`)** against **External Merge Sort** with **Min-Heap K-Way Merge (`std::priority_queue`)**.

## Project Structure

```
External_Sorting_CPP/
├── include/
│   ├── LogRecord.h
│   ├── ExternalSort.h
│   ├── KWayMerge.h
│   └── Benchmark.h
├── src/
│   ├── main.cpp
│   ├── generate_logs.cpp
│   ├── in_memory_sort.cpp
│   ├── external_sort.cpp
│   ├── k_way_merge.cpp
│   ├── benchmark.cpp
│   └── validation.cpp
├── data/
├── runs/
├── output/
├── graphs/
│   └── plot_graphs.py    (optional visualization script reading C++ benchmark CSV)
├── results/
├── CMakeLists.txt
└── README.md
```

## Complexity Analysis

Variables:
- `N`: Total number of log records in the input dataset.
- `M`: Memory budget (maximum records buffered in RAM per chunk).
- `K`: K-way merge fan-in (runs merged simultaneously per pass, `K >= 2`).
- `R = ceil(N / M)`: Initial sorted run files generated in Phase 1.
- `P = ceil(log_K R)`: Balanced K-way merge passes in Phase 2 (`0` when `R <= 1`).
- `B`: Number of log records per physical external I/O block.

| Metric | In-Memory Sort (`std::sort`) | External Merge Sort (`M`, `K`) |
|---|---|---|
| CPU Time Complexity | `O(N log N)` | `O(N log M)` + `O(P * N log K)` = `O(N log N)` CPU work |
| K-Way Merge Pass | N/A | `O(N log K)` per full pass via `std::priority_queue` |
| RAM Space | `O(N)` | `O(M + K)` |
| Initial Runs | `1` | `R = ceil(N / M)` |
| Merge Passes | `0` | `P = ceil(log_K R)` |
| External I/O Complexity | `O(N / B)` | `O((N / B)(1 + log_K R))` |

## Compilation & Execution

### Build with Make (Recommended — `make` & `clang++` are pre-installed)
```bash
cd /Users/apple/Desktop/DSAMAJOR/External_Sorting_CPP
make
./external_sorting --repeats 3
```

### Direct Compilation (`g++` or `clang++` with C++17)
```bash
cd /Users/apple/Desktop/DSAMAJOR/External_Sorting_CPP
clang++ -std=c++17 -O2 -Wall -Wextra -Iinclude \
  src/main.cpp src/generate_logs.cpp src/in_memory_sort.cpp \
  src/external_sort.cpp src/k_way_merge.cpp src/benchmark.cpp src/validation.cpp \
  -o external_sorting

./external_sorting --repeats 3
```

### CMake Build (requires `cmake`, e.g. `brew install cmake`)
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/external_sorting --repeats 3
```

### Optional Graph Rendering (from C++ CSV Output)
```bash
python3 graphs/plot_graphs.py
```

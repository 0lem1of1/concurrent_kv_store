// Proves the benchmark pipeline builds and runs.
// Replace with real ckv workloads in Phase 3.
#include <benchmark/benchmark.h>

static void BM_Scaffold(benchmark::State& state) {
    for (auto _ : state) {
        int x = 1 + 1;
        benchmark::DoNotOptimize(x);
    }
}
BENCHMARK(BM_Scaffold);

BENCHMARK_MAIN();

// calibrate.cpp - Benchmark to measure machine speed for time management
// Compile: g++ -O3 -std=c++17 -o calibrate calibrate.cpp
// Writes calibration.txt with {"speed_factor": X.XXX}

#include <cstdio>
#include <ctime>
#include <cmath>
#include <algorithm>

static double run_benchmark(double duration) {
    volatile long long accum = 0;
    long long ops = 0;

    double start = (double)clock() / CLOCKS_PER_SEC;
    double end_time = start + duration;

    while ((double)clock() / CLOCKS_PER_SEC < end_time) {
        for (int i = 0; i < 10000; i++) {
            accum += (i * 31337) ^ (i >> 3);
            accum ^= accum << 5;
            accum += (i * 7919) ^ (accum >> 11);
        }
        ops += 10000;
    }

    double elapsed = (double)clock() / CLOCKS_PER_SEC - start;
    return ops / elapsed;
}

int main() {
    static const double REFERENCE_OPS = 250000000.0;

    // Run 5 times for 0.5s each, take the median for stability
    const int NUM_RUNS = 5;
    double results[NUM_RUNS];

    for (int i = 0; i < NUM_RUNS; i++) {
        results[i] = run_benchmark(0.5);
    }

    std::sort(results, results + NUM_RUNS);
    double ops_per_sec = results[NUM_RUNS / 2]; // median

    double speed_factor = ops_per_sec / REFERENCE_OPS;

    FILE* f = fopen("calibration.txt", "w");
    if (f) {
        fprintf(f, "{\"speed_factor\": %.3f}", speed_factor);
        fclose(f);
    }

    printf("Calibration OK: speed_factor=%.3f (%.0f ops/sec)\n", speed_factor, ops_per_sec);

    return 0;
}
// Flow rate (g/s) from recent weight samples. Pure logic, unit-tested on a PC.
//
// Uses a least-squares line through the samples of the last second rather than
// "last minus first", so one noisy reading cannot swing the result much.
#pragma once
#include <stdint.h>

class FlowEstimator {
public:
    void reset() { _count = 0; }

    void add(uint32_t ms, float grams) {
        _t[_head] = ms;
        _w[_head] = grams;
        _head = (_head + 1) % N;
        if (_count < N) _count++;
    }

    // Slope of weight over the last windowMs, in g/s. 0 if there is too little data.
    float gramsPerSec(uint32_t now, uint32_t windowMs = 1000) const {
        double sx = 0, sy = 0, sxx = 0, sxy = 0;
        int n = 0;
        for (int i = 0; i < _count; i++) {
            int idx = (_head - 1 - i + N) % N;
            int32_t age = (int32_t)(now - _t[idx]);   // signed: a sample may be stamped just after `now`
            if (age < 0) age = 0;
            if ((uint32_t)age > windowMs) break;      // samples are newest-first
            double x = -age / 1000.0;                 // seconds, relative to now
            sx += x; sy += _w[idx]; sxx += x * x; sxy += x * _w[idx];
            n++;
        }
        if (n < 3) return 0.0f;
        double denom = n * sxx - sx * sx;
        if (denom < 1e-9) return 0.0f;
        return (float)((n * sxy - sx * sy) / denom);
    }

private:
    static const int N = 32;   // the scale sends ~10 frames/s, so this covers ~3 s
    uint32_t _t[N] = {};
    float    _w[N] = {};
    int      _head = 0, _count = 0;
};

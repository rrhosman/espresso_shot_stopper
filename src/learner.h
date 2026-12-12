// Learns the "stop lag": how long coffee keeps landing in the cup after the
// controller decides to stop (BLE delay + button press + valve + drips).
// Pure logic, unit-tested on a PC.
//
// After a shot that reached its target, feed it weight readings until the cup
// settles. Then:
//     overshoot = settled weight - weight when the stop was decided
//     lag       = overshoot / flow when the stop was decided
// and blend it into the running estimate. It stores one number, not a log.
#pragma once
#include <math.h>
#include <stdint.h>

struct LearnerConfig {
    float    minLagS, maxLagS;   // clamp, so one strange shot cannot do much harm
    float    learnRate;          // 0..1: share of each new shot in the estimate
    float    minFlowGs;          // below this flow, lag = overshoot / flow is meaningless
    float    settleBandG;        // weight changes smaller than this count as "still"
    uint32_t settleMs;           // still for this long = settled
    uint32_t maxWaitMs;          // stop waiting after this long and use what we have
    float    liftDropG;          // weight falling this far below the stop weight = cup lifted
};

class OvershootLearner {
public:
    enum Status  { IDLE, SETTLING, DONE };
    enum Outcome { NONE, LEARNED, REJECTED };

    OvershootLearner(const LearnerConfig& cfg, float initialLagS) : _cfg(cfg) { setLag(initialLagS); }

    float lag() const { return _lag; }
    void  setLag(float s) { _lag = clampLag(s); }

    Status  status()  const { return _status; }
    Outcome outcome() const { return _outcome; }
    bool    hasFinal() const { return _hasFinal; }   // false if the cup was lifted before it settled
    float   finalWeight() const { return _final; }
    float   error() const { return _final - _target; } // + = over target
    float   shotLag() const { return _shotLag; }       // this shot's own measurement
    float   stopWeight() const { return _stopW; }
    float   stopFlow() const { return _stopFlow; }

    void begin(uint32_t now, float stopWeight, float stopFlow, float target) {
        _status = SETTLING;
        _outcome = NONE;
        _hasFinal = false;
        _t0 = _lastChange = now;
        _stopW = _ref = stopWeight;
        _stopFlow = stopFlow;
        _target = target;
        _shotLag = 0;
    }

    void cancel() { if (_status == SETTLING) _status = IDLE; }

    // Call with each weight reading while SETTLING. Returns true once, when done.
    bool update(uint32_t now, float grams) {
        if (_status != SETTLING) return false;
        if (grams < _stopW - _cfg.liftDropG) return finish(REJECTED);   // cup lifted / re-tared

        if (fabsf(grams - _ref) > _cfg.settleBandG) { _ref = grams; _lastChange = now; }
        bool settled = now - _lastChange >= _cfg.settleMs;
        bool timeout = now - _t0 >= _cfg.maxWaitMs;
        if (!settled && !timeout) return false;

        _final = grams;
        _hasFinal = true;
        float overshoot = grams - _stopW;
        if (_stopFlow < _cfg.minFlowGs || overshoot < -_cfg.settleBandG) return finish(REJECTED);

        _shotLag = clampLag(overshoot / _stopFlow);
        _lag = clampLag(_lag + _cfg.learnRate * (_shotLag - _lag));
        return finish(LEARNED);
    }

private:
    bool finish(Outcome o) { _outcome = o; _status = DONE; return true; }
    float clampLag(float s) const {
        return s < _cfg.minLagS ? _cfg.minLagS : (s > _cfg.maxLagS ? _cfg.maxLagS : s);
    }

    LearnerConfig _cfg;
    float    _lag = 0;
    Status   _status = IDLE;
    Outcome  _outcome = NONE;
    bool     _hasFinal = false;
    uint32_t _t0 = 0, _lastChange = 0;
    float    _stopW = 0, _ref = 0, _stopFlow = 0, _target = 0, _final = 0, _shotLag = 0;
};

// One learned stop lag per shot size, so switching between singles and
// doubles does not throw off the learned value. Pure logic, unit-tested on a PC.
//
// The lag (seconds) is multiplied by the live flow, so most of it carries over
// between sizes. What differs is the coffee draining from the basket after the
// stop, which depends on the basket, so each size learns its own value.
// The size is picked from the target weight: below the cutoff = single.
#pragma once

class LagProfiles {
public:
    enum Size { SINGLE = 0, DOUBLE = 1 };

    LagProfiles(float defaultLagS, float singleMaxTargetG)
        : _default(defaultLagS), _cutoff(singleMaxTargetG) {}

    Size sizeFor(float targetG) const { return targetG < _cutoff ? SINGLE : DOUBLE; }

    // The lag to use for this size: its own if learned, else the other size's
    // (closer than the default), else the default.
    float lagFor(Size s) const {
        if (_learned[s])     return _lag[s];
        if (_learned[1 - s]) return _lag[1 - s];
        return _default;
    }

    bool  learned(Size s) const { return _learned[s]; }
    void  set(Size s, float lagS) { _lag[s] = lagS; _learned[s] = true; }
    void  forget(Size s) { _learned[s] = false; }
    void  forgetAll() { _learned[SINGLE] = _learned[DOUBLE] = false; }

private:
    float _default, _cutoff;
    float _lag[2] = {0, 0};
    bool  _learned[2] = {false, false};
};

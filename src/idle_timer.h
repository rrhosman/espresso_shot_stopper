#pragma once
#include <stdint.h>

class IdleTimer {
public:
    void activity(uint32_t now) { lastActivity = now; }

    bool expired(uint32_t now, uint32_t timeout, bool shotActive) {
        if (shotActive) {
            activity(now);
            return false;
        }
        return now - lastActivity >= timeout;
    }

private:
    uint32_t lastActivity = 0;
};

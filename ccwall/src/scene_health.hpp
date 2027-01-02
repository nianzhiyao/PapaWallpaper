#pragma once
#include <cstdint>
namespace cc {
// A slot owns its retry budget. A new user selection clears it.
struct SceneHealth {
    uint64_t windowStart=0,retryAt=0,loadingAt=0;
    unsigned attempts=0;
    bool Fail(uint64_t now) {
        if(!attempts || now-windowStart>=60000){windowStart=now;attempts=0;}
        loadingAt=0;
        if(++attempts>3)return false;
        retryAt=now+(500ULL<<(attempts-1));
        return true;
    }
    bool Due(uint64_t now)const{return retryAt && now>=retryAt;}
    bool TimedOut(uint64_t now)const{return loadingAt && now-loadingAt>=20000;}
};
}

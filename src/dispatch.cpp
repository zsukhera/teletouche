#include "dispatch.h"

namespace fk {

TouchDecision DecideTouch(const TouchInput& in) {
    // Order matters: safety checks first, then link/test, then normal running.
    if (!in.statusOk) {
        return TouchDecision::IgnoreFailedStatus;
    }
    if (in.locked) {
        return TouchDecision::IgnoreLocked;
    }
    if (in.unlockSeen && in.msSinceUnlock < in.unlockGuardMs) {
        return TouchDecision::IgnoreAfterUnlock;
    }
    if (!in.sameUser) {
        return TouchDecision::IgnoreOtherUser;
    }
    if (in.linkMode) {
        return TouchDecision::Link;
    }
    if (in.testMode) {
        return TouchDecision::Test;
    }
    if (!in.listening) {
        return TouchDecision::IgnorePaused;
    }
    if (!in.linked) {
        return TouchDecision::IgnoreNotLinked;
    }
    // Second touch inside the double touch window.  Cooldown does not apply here,
    // otherwise a quick double touch could never get through.
    if (in.waitingForSecond) {
        return TouchDecision::RunDouble;
    }
    if (!in.hasAction && !in.hasDoubleAction) {
        return TouchDecision::IgnoreNoAction;
    }
    if (in.firedBefore && in.msSinceLastFire < in.cooldownMs) {
        return TouchDecision::IgnoreCooldown;
    }
    if (in.hasDoubleAction) {
        return TouchDecision::WaitForSecond;
    }
    return TouchDecision::Run;
}

const wchar_t* DecisionName(TouchDecision d) {
    switch (d) {
        case TouchDecision::IgnoreFailedStatus: return L"ignored: failed status";
        case TouchDecision::IgnoreLocked:       return L"ignored: locked";
        case TouchDecision::IgnoreAfterUnlock:  return L"ignored: just unlocked";
        case TouchDecision::IgnoreOtherUser:    return L"ignored: other user";
        case TouchDecision::Link:               return L"link";
        case TouchDecision::Test:               return L"test";
        case TouchDecision::IgnorePaused:       return L"ignored: paused";
        case TouchDecision::IgnoreNotLinked:    return L"ignored: not linked";
        case TouchDecision::IgnoreNoAction:     return L"ignored: no action";
        case TouchDecision::IgnoreCooldown:     return L"ignored: cooldown";
        case TouchDecision::RunDouble:          return L"run double";
        case TouchDecision::WaitForSecond:      return L"wait for second touch";
        case TouchDecision::Run:                return L"run";
    }
    return L"?";
}

}  // namespace fk

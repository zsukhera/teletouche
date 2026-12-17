#pragma once
// Pure decision logic for one sensor touch. No Windows or WinBio calls here, so the
// unit tests can check every rule without a sensor.

namespace fk {

enum class TouchDecision {
    IgnoreFailedStatus,   // WINBIO_E_UNKNOWN_ID, bad capture, ...: log and keep listening
    IgnoreLocked,         // session is locked
    IgnoreAfterUnlock,    // within the guard window after unlock (the unlock touch)
    IgnoreOtherUser,      // identity is not a SID or not the logged in user's SID
    Link,                 // link mode: record this SubFactor for the chosen position
    Test,                 // test mode: highlight the finger, run nothing
    IgnorePaused,         // listening is disabled
    IgnoreNotLinked,      // no finger in the config has this SubFactor
    IgnoreNoAction,       // linked, but the action type is "none"
    IgnoreCooldown,       // same finger fired less than cooldown_ms ago
    RunDouble,            // second touch of a waiting finger: run its double action
    WaitForSecond,        // finger has a double action: wait to see if a second touch comes
    Run                   // run the finger's action
};

struct TouchInput {
    bool statusOk = false;
    bool locked = false;
    bool unlockSeen = false;                 // false until the first unlock event
    unsigned long long msSinceUnlock = 0;
    unsigned long long unlockGuardMs = 2000;
    bool sameUser = false;
    bool linkMode = false;
    bool testMode = false;
    bool listening = true;
    bool linked = false;
    bool hasAction = false;                  // single touch action is set
    bool hasDoubleAction = false;            // double touch action is set
    bool waitingForSecond = false;           // this finger touched once and is still waiting
    bool firedBefore = false;                // this SubFactor has fired at least once
    unsigned long long msSinceLastFire = 0;
    unsigned cooldownMs = 800;
};

TouchDecision DecideTouch(const TouchInput& in);

// Short name for logs, e.g. "run", "ignored: cooldown".
const wchar_t* DecisionName(TouchDecision d);

}  // namespace fk

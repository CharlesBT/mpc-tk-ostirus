// GPL-3.0-only. Receiver side of the Snow Audio Send link.
#pragma once

#include <cstdint>

namespace SnowAudioBridge {
struct StereoPeak { float left = 0.f, right = 0.f; };

class Receiver {
public:
    Receiver();
    ~Receiver();
    Receiver(const Receiver&) = delete;
    Receiver& operator=(const Receiver&) = delete;

    void activate(bool enabled);
    // Called from the existing browser/control worker, never the audio callback.
    void reconnect();
    StereoPeak process(float** monitorOut, int32_t frames);

private:
    struct State;
    State* const state_;
};
}

// Cuantic EQ — RT-safe linear parameter smoother (JUCE-free).
//
// A minimal linear ramp toward a target over a fixed time. No allocation, no
// locks; all methods are noexcept and safe to call from the audio thread.

#pragma once

namespace cuantic {

class SmoothedValue {
public:
    // Set sample rate and ramp time (seconds). Resets step from the current
    // value toward the current target. Call from prepare().
    void reset(double sampleRate, double rampSeconds) noexcept
    {
        rampSamples_ = rampSeconds > 0.0 ? sampleRate * rampSeconds : 0.0;
        countdown_   = 0;
        step_        = 0.0f;
    }

    // Jump immediately to a value (no ramp). Use for initial state.
    void setCurrentAndTarget(float v) noexcept
    {
        current_ = target_ = v;
        countdown_ = 0;
        step_ = 0.0f;
    }

    // Set a new target; a ramp begins on the next getNext() calls.
    void setTarget(float v) noexcept
    {
        if (v == target_)
            return;
        target_ = v;
        if (rampSamples_ <= 0.0)
        {
            current_ = target_;
            countdown_ = 0;
            step_ = 0.0f;
            return;
        }
        const auto steps = static_cast<int>(rampSamples_);
        countdown_ = steps > 0 ? steps : 1;
        step_ = (target_ - current_) / static_cast<float>(countdown_);
    }

    float getTarget()  const noexcept { return target_; }
    float getCurrent() const noexcept { return current_; }
    bool  isSmoothing() const noexcept { return countdown_ > 0; }

    // Advance one sample and return the new current value.
    float getNext() noexcept
    {
        if (countdown_ <= 0)
            return current_;
        current_ += step_;
        if (--countdown_ <= 0)
            current_ = target_;   // land exactly on target
        return current_;
    }

    // Skip the ramp for a whole block (when nothing is smoothing).
    void skip(int) noexcept {}

private:
    double rampSamples_ = 0.0;
    float  current_     = 0.0f;
    float  target_      = 0.0f;
    float  step_        = 0.0f;
    int    countdown_   = 0;
};

} // namespace cuantic

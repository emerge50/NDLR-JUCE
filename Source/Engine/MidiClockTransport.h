#pragma once

#include <JuceHeader.h>
#include <limits>

namespace ndlr
{
class MidiClockTransport
{
public:
    struct ExternalState
    {
        bool detected = false;
        bool running = false;
        bool startedThisBlock = false;
        bool stoppedThisBlock = false;
        double ppq = 0.0;
        double bpm = 120.0;
    };

    void prepare (double newSampleRate) noexcept;
    void reset() noexcept;

    ExternalState processInput (const juce::MidiBuffer& realtimeMessages,
                                int numSamples, bool externalEnabled) noexcept;

    void appendOutput (juce::MidiBuffer& output,
                       const juce::MidiBuffer& realtimeInput,
                       int numSamples,
                       bool enabled,
                       bool externalSource,
                       bool transportPlaying,
                       double blockStartPpq,
                       double bpm,
                       bool hasAbsolutePpq);

private:
    void resetExternalState() noexcept;
    [[nodiscard]] double extrapolatedPpq (int64_t absoluteSample) const noexcept;
    [[nodiscard]] int64_t clockTimeoutSamples() const noexcept;
    static bool isRealtimeTransportMessage (const juce::MidiMessage&) noexcept;

    double sampleRate = 44100.0;
    int64_t sampleCursor = 0;
    bool externalWasEnabled = false;
    bool externalRunning = false;
    bool externalDetected = false;
    bool autoStartArmed = true;
    bool waitingForFirstClock = true;
    double externalBpm = 120.0;
    double clockAnchorPpq = 0.0;
    int64_t clockAnchorSample = 0;
    int64_t previousClockSample = -1;
    int64_t lastClockSample = -1;

    bool outputEnabled = false;
    bool outputWasExternal = false;
    bool outputWasPlaying = false;
    double outputPpq = 0.0;
    int64_t lastOutputClock = std::numeric_limits<int64_t>::min();
};
}

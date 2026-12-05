#include "MidiClockTransport.h"

#include <cmath>

namespace ndlr
{
namespace
{
constexpr auto midiClocksPerQuarter = 24.0;
constexpr auto minimumClockIntervalMs = 5.0;
constexpr auto maximumClockIntervalMs = 200.0;
}

void MidiClockTransport::prepare (double newSampleRate) noexcept
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
    reset();
}

void MidiClockTransport::reset() noexcept
{
    sampleCursor = 0;
    externalWasEnabled = false;
    resetExternalState();
    outputEnabled = false;
    outputWasExternal = false;
    outputWasPlaying = false;
    outputPpq = 0.0;
    lastOutputClock = std::numeric_limits<int64_t>::min();
}

void MidiClockTransport::resetExternalState() noexcept
{
    externalRunning = false;
    externalDetected = false;
    autoStartArmed = true;
    waitingForFirstClock = true;
    externalBpm = 120.0;
    clockAnchorPpq = 0.0;
    clockAnchorSample = sampleCursor;
    previousClockSample = -1;
    lastClockSample = -1;
}

double MidiClockTransport::extrapolatedPpq (int64_t absoluteSample) const noexcept
{
    if (! externalRunning || lastClockSample < 0)
        return clockAnchorPpq;

    const auto elapsedSamples = static_cast<double> (absoluteSample - clockAnchorSample);
    return clockAnchorPpq + elapsedSamples * externalBpm / (60.0 * sampleRate);
}

int64_t MidiClockTransport::clockTimeoutSamples() const noexcept
{
    const auto measuredInterval = previousClockSample >= 0 && lastClockSample > previousClockSample
        ? lastClockSample - previousClockSample
        : static_cast<int64_t> (sampleRate * 60.0 / (externalBpm * midiClocksPerQuarter));
    return juce::jmax (static_cast<int64_t> (sampleRate), measuredInterval * 6);
}

bool MidiClockTransport::isRealtimeTransportMessage (const juce::MidiMessage& message) noexcept
{
    return message.isMidiClock() || message.isMidiStart() || message.isMidiContinue()
        || message.isMidiStop() || message.isSongPositionPointer();
}

MidiClockTransport::ExternalState MidiClockTransport::processInput (
    const juce::MidiBuffer& realtimeMessages, int numSamples, bool externalEnabled) noexcept
{
    const auto blockStartSample = sampleCursor;
    const auto safeNumSamples = juce::jmax (0, numSamples);
    auto state = ExternalState {};

    if (externalEnabled != externalWasEnabled)
    {
        resetExternalState();
        externalWasEnabled = externalEnabled;
    }

    if (! externalEnabled)
    {
        sampleCursor += safeNumSamples;
        return state;
    }

    auto blockPpq = extrapolatedPpq (blockStartSample);
    auto receivedClockThisBlock = false;

    for (const auto metadata : realtimeMessages)
    {
        const auto message = metadata.getMessage();
        if (! isRealtimeTransportMessage (message))
            continue;

        const auto sampleOffset = juce::jlimit (0, juce::jmax (0, safeNumSamples - 1),
                                                metadata.samplePosition);
        const auto absoluteSample = blockStartSample + sampleOffset;

        if (message.isSongPositionPointer())
        {
            clockAnchorPpq = static_cast<double> (
                message.getSongPositionPointerMidiBeat()) / 4.0;
            clockAnchorSample = absoluteSample;
            blockPpq = clockAnchorPpq;
            waitingForFirstClock = true;
            continue;
        }

        if (message.isMidiStart())
        {
            externalRunning = true;
            autoStartArmed = false;
            waitingForFirstClock = true;
            clockAnchorPpq = 0.0;
            clockAnchorSample = absoluteSample;
            previousClockSample = -1;
            lastClockSample = -1;
            blockPpq = 0.0;
            state.startedThisBlock = true;
            continue;
        }

        if (message.isMidiContinue())
        {
            if (! externalRunning)
                state.startedThisBlock = true;
            externalRunning = true;
            autoStartArmed = false;
            waitingForFirstClock = true;
            clockAnchorSample = absoluteSample;
            blockPpq = clockAnchorPpq;
            continue;
        }

        if (message.isMidiStop())
        {
            if (externalRunning)
                state.stoppedThisBlock = true;
            clockAnchorPpq = extrapolatedPpq (absoluteSample);
            clockAnchorSample = absoluteSample;
            externalRunning = false;
            blockPpq = clockAnchorPpq;
            continue;
        }

        if (! message.isMidiClock())
            continue;

        receivedClockThisBlock = true;
        externalDetected = true;
        if (autoStartArmed)
        {
            externalRunning = true;
            autoStartArmed = false;
            waitingForFirstClock = true;
            clockAnchorPpq = 0.0;
            state.startedThisBlock = true;
        }

        if (lastClockSample >= 0)
        {
            const auto intervalSamples = absoluteSample - lastClockSample;
            const auto intervalMs = 1000.0 * static_cast<double> (intervalSamples) / sampleRate;
            if (intervalMs >= minimumClockIntervalMs && intervalMs <= maximumClockIntervalMs)
            {
                const auto measuredBpm = 60.0 * sampleRate
                    / (static_cast<double> (intervalSamples) * midiClocksPerQuarter);
                externalBpm = previousClockSample < 0
                    ? measuredBpm : externalBpm * 0.75 + measuredBpm * 0.25;
                externalBpm = juce::jlimit (10.0, 300.0, externalBpm);
            }
        }

        if (waitingForFirstClock)
            waitingForFirstClock = false;
        else
            clockAnchorPpq += 1.0 / midiClocksPerQuarter;

        previousClockSample = lastClockSample;
        lastClockSample = absoluteSample;
        clockAnchorSample = absoluteSample;
        if (externalRunning)
            blockPpq = juce::jmax (0.0, clockAnchorPpq
                - static_cast<double> (sampleOffset) * externalBpm / (60.0 * sampleRate));
    }

    const auto blockEndSample = blockStartSample + safeNumSamples;
    if (externalRunning && ! receivedClockThisBlock && lastClockSample >= 0
        && blockEndSample - lastClockSample > clockTimeoutSamples())
    {
        clockAnchorPpq = extrapolatedPpq (lastClockSample + clockTimeoutSamples());
        clockAnchorSample = blockEndSample;
        externalRunning = false;
        externalDetected = false;
        state.stoppedThisBlock = true;
    }
    else if (lastClockSample >= 0
             && blockEndSample - lastClockSample > clockTimeoutSamples())
    {
        externalDetected = false;
    }

    state.detected = externalDetected;
    state.running = externalRunning;
    state.ppq = blockPpq;
    state.bpm = externalBpm;
    sampleCursor = blockEndSample;
    return state;
}

void MidiClockTransport::appendOutput (juce::MidiBuffer& output,
                                       const juce::MidiBuffer& realtimeInput,
                                       int numSamples,
                                       bool enabled,
                                       bool externalSource,
                                       bool transportPlaying,
                                       double blockStartPpq,
                                       double bpm,
                                       bool hasAbsolutePpq)
{
    const auto safeNumSamples = juce::jmax (0, numSamples);
    if (! enabled)
    {
        if (outputEnabled && outputWasPlaying)
            output.addEvent (juce::MidiMessage::midiStop(), 0);
        outputEnabled = false;
        outputWasPlaying = false;
        lastOutputClock = std::numeric_limits<int64_t>::min();
        return;
    }

    const auto sourceChanged = outputEnabled && outputWasExternal != externalSource;
    if (sourceChanged && outputWasPlaying)
        output.addEvent (juce::MidiMessage::midiStop(), 0);
    if (! outputEnabled || sourceChanged)
    {
        outputWasPlaying = false;
        lastOutputClock = std::numeric_limits<int64_t>::min();
    }
    outputEnabled = true;
    outputWasExternal = externalSource;

    if (externalSource)
    {
        auto forwardsStart = false;
        auto forwardsStop = false;
        for (const auto metadata : realtimeInput)
        {
            const auto message = metadata.getMessage();
            forwardsStart = forwardsStart || message.isMidiStart() || message.isMidiContinue();
            forwardsStop = forwardsStop || message.isMidiStop();
        }
        if (transportPlaying && ! outputWasPlaying && ! forwardsStart)
            output.addEvent (juce::MidiMessage::midiStart(), 0);
        if (! transportPlaying && outputWasPlaying && ! forwardsStop)
            output.addEvent (juce::MidiMessage::midiStop(), 0);
        for (const auto metadata : realtimeInput)
            if (isRealtimeTransportMessage (metadata.getMessage()))
                output.addEvent (metadata.getMessage(), metadata.samplePosition);
        outputWasPlaying = transportPlaying;
        return;
    }

    const auto safeBpm = juce::jlimit (10.0, 300.0, bpm);
    auto startPpq = hasAbsolutePpq ? blockStartPpq : outputPpq;
    const auto started = transportPlaying && ! outputWasPlaying;
    const auto stopped = ! transportPlaying && outputWasPlaying;

    if (started && ! hasAbsolutePpq)
    {
        startPpq = 0.0;
        outputPpq = 0.0;
    }

    if (hasAbsolutePpq && outputWasPlaying && std::abs (startPpq - outputPpq) > 0.05)
        lastOutputClock = std::numeric_limits<int64_t>::min();

    if (stopped)
        output.addEvent (juce::MidiMessage::midiStop(), 0);

    if (started)
    {
        if (hasAbsolutePpq && startPpq >= 0.25)
        {
            output.addEvent (juce::MidiMessage::songPositionPointer (
                juce::jlimit (0, 16383, juce::roundToInt (std::floor (startPpq * 4.0)))), 0);
            output.addEvent (juce::MidiMessage::midiContinue(), 0);
        }
        else
        {
            output.addEvent (juce::MidiMessage::midiStart(), 0);
        }
        lastOutputClock = std::numeric_limits<int64_t>::min();
    }

    if (transportPlaying && safeNumSamples > 0)
    {
        const auto samplesPerQuarter = sampleRate * 60.0 / safeBpm;
        const auto endPpq = startPpq + static_cast<double> (safeNumSamples) / samplesPerQuarter;
        // Reconsider the clock immediately before the block boundary. Its ideal
        // position may have rounded to numSamples in the preceding block, in
        // which case it must be emitted at sample zero here. lastOutputClock
        // filters it out when it was already emitted in the preceding block.
        const auto firstClock = static_cast<int64_t> (
            std::floor (startPpq * midiClocksPerQuarter));
        const auto endClock = static_cast<int64_t> (
            std::ceil (endPpq * midiClocksPerQuarter - 1.0e-9));
        for (auto clock = firstClock; clock < endClock; ++clock)
        {
            if (clock <= lastOutputClock)
                continue;
            const auto clockPpq = static_cast<double> (clock) / midiClocksPerQuarter;
            const auto sampleOffset = juce::roundToInt ((clockPpq - startPpq) * samplesPerQuarter);
            if (sampleOffset >= 0 && sampleOffset < safeNumSamples)
            {
                output.addEvent (juce::MidiMessage::midiClock(), sampleOffset);
                lastOutputClock = clock;
            }
        }
        outputPpq = endPpq;
    }
    else if (hasAbsolutePpq)
    {
        outputPpq = startPpq;
    }

    outputWasPlaying = transportPlaying;
}
}

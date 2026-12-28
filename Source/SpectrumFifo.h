#pragma once
#include <juce_audio_basics/juce_audio_basics.h>

/** Cola sin bloqueos (un productor, un consumidor) con la suma mono de la señal. */
class SpectrumFifo
{
public:
    static constexpr int size = 1 << 15;

    /** Hilo de audio. Si la cola está llena, descarta lo que sobra. */
    template <typename Sample>
    void push (const Sample* const* channels, int numChannels, int numSamples) noexcept
    {
        const auto scope = fifo.write (juce::jmin (numSamples, fifo.getFreeSpace()));
        int i = 0;
        auto copy = [&] (int start, int count)
        {
            for (int n = 0; n < count; ++n, ++i)
            {
                const double v = numChannels > 1 ? 0.5 * (double (channels[0][i]) + double (channels[1][i]))
                                                 : double (channels[0][i]);
                data[size_t (start + n)] = float (v);
            }
        };
        copy (scope.startIndex1, scope.blockSize1);
        copy (scope.startIndex2, scope.blockSize2);
    }

    /** Hilo de la interfaz. */
    int pull (float* destination, int maximum) noexcept
    {
        const auto scope = fifo.read (juce::jmin (maximum, fifo.getNumReady()));
        std::copy (data.begin() + scope.startIndex1, data.begin() + scope.startIndex1 + scope.blockSize1, destination);
        std::copy (data.begin() + scope.startIndex2, data.begin() + scope.startIndex2 + scope.blockSize2,
                   destination + scope.blockSize1);
        return scope.blockSize1 + scope.blockSize2;
    }

private:
    juce::AbstractFifo fifo { size };
    std::array<float, size> data {};
};

#include "ClickGenerator.h"

namespace ldd
{
juce::AudioBuffer<float> ClickGenerator::renderClick (const Config& cfg)
{
    const auto samplesPerBeat = (int) (60.0 / juce::jmax (20.0, cfg.bpm) * cfg.sampleRate);
    const auto numSamples = samplesPerBeat * juce::jmax (1, cfg.beatsPerBar);
    juce::AudioBuffer<float> buf (1, numSamples);
    buf.clear();

    auto addTick = [&] (int startSample, bool accent)
    {
        const float freq = accent ? 2000.0f : 1500.0f;
        const float amp = cfg.volume * (accent ? 1.0f : 0.7f);
        const int tickLen = juce::jmin ((int) (cfg.sampleRate * 0.03), numSamples - startSample);
        for (int i = 0; i < tickLen; ++i)
        {
            const float env = std::exp (-5.0f * (float) i / (float) tickLen);
            buf.addSample (0, startSample + i,
                           amp * env * std::sin (juce::MathConstants<float>::twoPi * freq * (float) i / (float) cfg.sampleRate));
        }
    };

    for (int b = 0; b < cfg.beatsPerBar; ++b)
        addTick (b * samplesPerBeat, cfg.accentFirstBeat && b == 0);

    return buf;
}

juce::String ClickGenerator::makeFileName (const Config& cfg)
{
    auto bpm = juce::String (cfg.bpm, 2);
    while (bpm.containsChar ('.') && (bpm.endsWithChar ('0') || bpm.endsWithChar ('.')))
        bpm = bpm.dropLastCharacters (1);
    juce::String name = "click_" + bpm + "bpm_" + juce::String (juce::jmax (1, cfg.beatsPerBar)) + "battiti_"
                        + juce::String (juce::roundToInt (cfg.sampleRate)) + "hz";
    if (cfg.lengthSeconds > 0.0)
        name << "_" << juce::String (juce::roundToInt (std::ceil (cfg.lengthSeconds))) << "s";
    else
        name << "_" << juce::String (juce::jmax (1, cfg.numBars)) << "misure";
    return name + ".wav";
}

juce::File ClickGenerator::generateToFile (const juce::File& target, const Config& cfg, juce::String& error)
{
    juce::WavAudioFormat wav;
    target.deleteFile();
    std::unique_ptr<juce::FileOutputStream> out (target.createOutputStream());
    if (out == nullptr)
    {
        error = "Impossibile creare il file: " + target.getFullPathName();
        return {};
    }

    std::unique_ptr<juce::AudioFormatWriter> writer (
        wav.createWriterFor (out.get(), cfg.sampleRate, 1, 16, {}, 0));
    if (writer == nullptr)
    {
        error = "Impossibile inizializzare il writer WAV.";
        return {};
    }
    out.release(); // il writer possiede lo stream

    // Posizioni dei battiti calcolate in double sull'intero file: nessuna
    // deriva cumulativa (prima la misura era arrotondata a campioni interi
    // e ripetuta, quindi il click scivolava rispetto alle basi).
    const double sr = cfg.sampleRate;
    const double samplesPerBeat = 60.0 / juce::jlimit (20.0, 400.0, cfg.bpm) * sr;
    const int beatsPerBar = juce::jmax (1, cfg.beatsPerBar);
    const int64_t totalSamples = cfg.lengthSeconds > 0.0
        ? (int64_t) std::ceil (cfg.lengthSeconds * sr)
        : (int64_t) std::ceil (samplesPerBeat * beatsPerBar * juce::jmax (1, cfg.numBars));
    const int tickLen = juce::jmax (1, (int) (sr * 0.03));

    constexpr int chunk = 65536;
    juce::AudioBuffer<float> buf (1, chunk);
    for (int64_t chunkStart = 0; chunkStart < totalSamples; chunkStart += chunk)
    {
        const int len = (int) juce::jmin<int64_t> (chunk, totalSamples - chunkStart);
        buf.clear();
        auto* d = buf.getWritePointer (0);

        // Battiti che possono cadere (anche con la coda) in questo blocco.
        int64_t firstBeat = (int64_t) std::floor ((double) (chunkStart - tickLen) / samplesPerBeat);
        if (firstBeat < 0) firstBeat = 0;
        for (int64_t beat = firstBeat;; ++beat)
        {
            const int64_t beatStart = (int64_t) std::llround ((double) beat * samplesPerBeat);
            if (beatStart >= chunkStart + len || beatStart >= totalSamples) break;
            const bool accent = cfg.accentFirstBeat && (beat % beatsPerBar) == 0;
            const float freq = accent ? 2000.0f : 1500.0f;
            const float amp = cfg.volume * (accent ? 1.0f : 0.7f);
            for (int i = 0; i < tickLen; ++i)
            {
                const int64_t at = beatStart + i - chunkStart;
                if (at < 0) continue;
                if (at >= len) break;
                const float env = std::exp (-5.0f * (float) i / (float) tickLen);
                d[at] += amp * env * std::sin (juce::MathConstants<float>::twoPi * freq * (float) i / (float) sr);
            }
        }

        if (! writer->writeFromAudioSampleBuffer (buf, 0, len))
        {
            error = "Errore di scrittura durante la generazione.";
            return {};
        }
    }

    writer->flush();
    return target;
}
}

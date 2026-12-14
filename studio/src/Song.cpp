#include "Song.h"

namespace souqstudio {

AudioSourcePtr loadAudioSource(const juce::File& file, double sampleRate, juce::String& error) {
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr) {
        error = "Format audio non reconnu : " + file.getFileName();
        return {};
    }
    const auto length = static_cast<int>(juce::jmin<juce::int64>(reader->lengthInSamples, std::numeric_limits<int>::max() / 2));
    if (length <= 0 || reader->sampleRate <= 0) {
        error = "Fichier audio vide : " + file.getFileName();
        return {};
    }
    juce::AudioBuffer<float> raw(2, length);
    reader->read(&raw, 0, length, 0, true, true);  // a mono file fills both channels

    auto source = std::make_shared<AudioSource>();
    source->file = file;
    source->sampleRate = sampleRate;
    if (std::abs(reader->sampleRate - sampleRate) < 0.5) {
        source->buffer = std::move(raw);
    } else {
        const double ratio = reader->sampleRate / sampleRate;  // input samples per output sample
        const int outLength = static_cast<int>(std::ceil(length / ratio));
        source->buffer.setSize(2, outLength);
        // the interpolator delays its output by its base latency (in input samples):
        // produce that much more and drop it, so the clip is not shifted
        const int skip = static_cast<int>(std::round(juce::WindowedSincInterpolator::getBaseLatency() / ratio));
        std::vector<float> in(static_cast<size_t>(length) + 512, 0.0f);
        std::vector<float> out(static_cast<size_t>(outLength + skip), 0.0f);
        for (int ch = 0; ch < 2; ++ch) {
            juce::WindowedSincInterpolator interp;
            std::fill(in.begin(), in.end(), 0.0f);
            std::copy(raw.getReadPointer(ch), raw.getReadPointer(ch) + length, in.begin());
            interp.process(ratio, in.data(), out.data(), outLength + skip);
            std::copy(out.begin() + skip, out.end(), source->buffer.getWritePointer(ch));
        }
    }

    const int n = source->buffer.getNumSamples();
    source->peaks.resize(static_cast<size_t>((n + AudioSource::kPeakBlock - 1) / AudioSource::kPeakBlock));
    for (size_t b = 0; b < source->peaks.size(); ++b) {
        const int s0 = static_cast<int>(b) * AudioSource::kPeakBlock;
        const int count = juce::jmin(AudioSource::kPeakBlock, n - s0);
        source->peaks[b] = juce::jmax(source->buffer.getMagnitude(0, s0, count), source->buffer.getMagnitude(1, s0, count));
    }
    return source;
}

int Track::latencySamples() const {
    int total = 0;
    for (auto& p : plugins) total += juce::jmax(0, p->getLatencySamples());
    return total;
}

double Song::lengthSeconds() const {
    double end = 0.0;
    for (auto& t : tracks)
        for (auto& c : t->clips) end = juce::jmax(end, c.end());
    return end;
}

Track* Song::findTrack(int id) const {
    for (auto& t : tracks)
        if (t->id == id) return t.get();
    return nullptr;
}

juce::File Song::recordingsFolder() const {
    if (file != juce::File()) return file.getParentDirectory().getChildFile("Enregistrements");
    return juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("SouqSound Studio").getChildFile("Enregistrements");
}

juce::Colour trackColour(int index) {
    // the plugins' accent colours
    static const juce::uint32 colours[] = {0xff3ddc97, 0xffffcf6b, 0xffff8a5c, 0xffe8c27a, 0xffff7ad9,
                                           0xff7cf0ff, 0xffc6b6ff, 0xffffb36b, 0xff5fe3d3, 0xff7cc8f2};
    return juce::Colour(colours[static_cast<size_t>(index) % (sizeof(colours) / sizeof(colours[0]))]);
}

}  // namespace souqstudio

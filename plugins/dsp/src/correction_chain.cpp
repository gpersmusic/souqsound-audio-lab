#include "souq/correction_chain.h"

#include <algorithm>

namespace souq {

int chainRank(CorrectionType t) {
    switch (t) {
        case CorrectionType::dcRemove: return 0;
        case CorrectionType::highpass: return 1;
        case CorrectionType::peakingEq: return 2;
        case CorrectionType::highShelf: return 4;
        case CorrectionType::bassMono: return 6;
        default: return 99;
    }
}

void CorrectionChain::prepare(double sampleRate, int channels) {
    sampleRate_ = sampleRate;
    channels_ = std::max(1, std::min(2, channels));
    stereo_.prepare(sampleRate);
}

void CorrectionChain::configure(const std::vector<Correction>& modules) {
    auto sorted = modules;
    std::stable_sort(sorted.begin(), sorted.end(), [](const Correction& a, const Correction& b) {
        const int ra = chainRank(a.type), rb = chainRank(b.type);
        return ra != rb ? ra < rb : a.freqHz < b.freqHz;
    });
    filters_.clear();
    bassMono_ = false;
    for (const auto& m : sorted) {
        std::vector<BiquadCoefs> sections;
        switch (m.type) {
            case CorrectionType::dcRemove: sections = butterworth(PassKind::highpass, 5.0, 1, sampleRate_); break;
            case CorrectionType::highpass: sections = butterworth(PassKind::highpass, m.freqHz, std::max(1, m.order), sampleRate_); break;
            case CorrectionType::peakingEq: if (m.gainDb != 0.0) sections = {peaking(m.freqHz, m.gainDb, m.q, sampleRate_)}; break;
            case CorrectionType::highShelf: if (m.gainDb != 0.0) sections = {highShelf(m.freqHz, m.gainDb, sampleRate_)}; break;
            case CorrectionType::bassMono:
                if (channels_ == 2) { bassMono_ = true; stereo_.setBassMono(m.freqHz, m.amount); }
                break;
            default: break;
        }
        if (sections.empty()) continue;
        std::vector<Cascade> perChannel(static_cast<size_t>(channels_));
        for (auto& c : perChannel) c.setSections(sections);
        filters_.push_back(std::move(perChannel));
    }
    stereo_.setWidth(1.0);
    stereo_.reset();
}

void CorrectionChain::reset() {
    for (auto& m : filters_) for (auto& c : m) c.reset();
    stereo_.reset();
}

void CorrectionChain::process(double* const* ch, int frames) {
    for (auto& m : filters_)
        for (int c = 0; c < channels_; ++c) {
            auto& f = m[static_cast<size_t>(c)];
            double* x = ch[c];
            for (int i = 0; i < frames; ++i) x[i] = f.process(x[i]);
        }
    if (bassMono_) stereo_.process(ch[0], ch[1], frames);
}

} // namespace souq

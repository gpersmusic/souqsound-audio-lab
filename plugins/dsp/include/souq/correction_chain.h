// The Mix Doctor correction chain, in the Lab's order (diagnose.CHAIN_ORDER):
// DC removal, high-pass, bell EQs, shelves, mono bass. Same filters as
// packages/dsp/src/souqlab_dsp/process/chain.py (causal, so real time).
// configure() allocates; process() does not.
#pragma once

#include <vector>

#include "souq/biquad.h"
#include "souq/mix_analysis.h"
#include "souq/stereo.h"

namespace souq {

class CorrectionChain {
public:
    void prepare(double sampleRate, int channels);
    void configure(const std::vector<Correction>& modules);  // sorted here; disabled ones left out by the caller
    void reset();
    void process(double* const* ch, int frames);
    bool empty() const { return filters_.empty() && !bassMono_; }

private:
    double sampleRate_ = 48000.0;
    int channels_ = 2;
    std::vector<std::vector<Cascade>> filters_;  // [module][channel]
    bool bassMono_ = false;
    StereoTools stereo_;
};

int chainRank(CorrectionType t);

} // namespace souq

#include "souq/mix_analysis.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace souq {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
std::optional<double> dbPower(double p) { return p > 0 ? std::optional<double>(10.0 * std::log10(p)) : std::nullopt; }
std::optional<double> corr(double lr, double ll, double rr) {
    const double d = std::sqrt(ll * rr);
    return d > 0 ? std::optional<double>(lr / d) : std::nullopt;
}
}  // namespace

int welchSegmentLength(double sampleRate) {
    int n = 32768;
    while (sampleRate / n > 1.5 * 1.0001 && n < (1 << 18)) n *= 2;
    return n;
}

std::vector<double> fractionalOctaveCenters(int fraction, double fMin, double fMax) {
    const int kMin = static_cast<int>(std::ceil(fraction * std::log2(fMin / 1000.0)));
    const int kMax = static_cast<int>(std::floor(fraction * std::log2(fMax / 1000.0)));
    std::vector<double> out;
    for (int k = kMin; k <= kMax; ++k) out.push_back(1000.0 * std::pow(2.0, static_cast<double>(k) / fraction));
    return out;
}

void MixAnalyzer::prepare(double sampleRate, int channels) {
    sampleRate_ = sampleRate;
    channels_ = std::max(1, std::min(2, channels));
    loud_.prepare(sampleRate, channels_);
    tp_.prepare(sampleRate, channels_);
    nperseg_ = welchSegmentLength(sampleRate);
    fft_.setSize(nperseg_);
    window_.resize(static_cast<size_t>(nperseg_));
    windowPower_ = 0.0;
    for (int i = 0; i < nperseg_; ++i) {
        window_[static_cast<size_t>(i)] = 0.5 - 0.5 * std::cos(2.0 * kPi * i / nperseg_);  // periodic Hann
        windowPower_ += window_[static_cast<size_t>(i)] * window_[static_cast<size_t>(i)];
    }
    const int rings = channels_ == 2 ? 3 : 1;
    ring_.assign(static_cast<size_t>(rings), std::vector<double>(static_cast<size_t>(nperseg_), 0.0));
    acc_.assign(static_cast<size_t>(rings), std::vector<double>(static_cast<size_t>(nperseg_ / 2 + 1), 0.0));
    work_.assign(static_cast<size_t>(nperseg_), {});
    sum_.assign(static_cast<size_t>(channels_), 0.0);
    run_.assign(static_cast<size_t>(channels_), 0);
    const auto lp = butterworth(PassKind::lowpass, 150.0, 4, sampleRate);
    for (auto& c : lowLp_) c.setSections(lp);
    reset();
}

void MixAnalyzer::reset() {
    frames_ = 0;
    loud_.reset();
    tp_.reset();
    for (auto& r : ring_) std::fill(r.begin(), r.end(), 0.0);
    for (auto& a : acc_) std::fill(a.begin(), a.end(), 0.0);
    ringPos_ = 0;
    segments_ = 0;
    std::fill(sum_.begin(), sum_.end(), 0.0);
    std::fill(run_.begin(), run_.end(), 0);
    clips_ = 0;
    for (auto& c : lowLp_) c.reset();
    lowLL_ = lowRR_ = lowLR_ = LL_ = RR_ = LR_ = 0;
    subIndex_ = 0;
    lastBound_ = 0;
    nextBound_ = std::llround(sampleRate_ / 10.0);
    subSum_ = {};
    for (auto& s : subRing_) s = {};
    subLen_ = {};
    windows_ = negative_ = 0;
}

void MixAnalyzer::process(const double* const* ch, int frames) {
    loud_.process(ch, frames);
    tp_.process(ch, frames);
    static const double clipThr = std::pow(10.0, -0.01 / 20.0);
    const bool stereo = channels_ == 2;
    const long long step = nperseg_ / 2;
    for (int i = 0; i < frames; ++i) {
        const auto pos = static_cast<size_t>(ringPos_);
        for (int c = 0; c < channels_; ++c) {
            const double x = ch[c][i];
            ring_[static_cast<size_t>(c)][pos] = x;
            sum_[static_cast<size_t>(c)] += x;
            if (std::abs(x) >= clipThr) {
                if (++run_[static_cast<size_t>(c)] == 3) ++clips_;
            } else {
                run_[static_cast<size_t>(c)] = 0;
            }
        }
        if (stereo) {
            const double l = ch[0][i], r = ch[1][i];
            ring_[2][pos] = 0.5 * (l + r);
            const double ll = l * l, rr = r * r, lr = l * r;
            subSum_[0] += ll; subSum_[1] += rr; subSum_[2] += lr;
            const double a = lowLp_[0].process(l), b = lowLp_[1].process(r);
            lowLL_ += a * a; lowRR_ += b * b; lowLR_ += a * b;
        }
        ringPos_ = (ringPos_ + 1) % nperseg_;
        ++frames_;
        if (frames_ >= nperseg_ && (frames_ - nperseg_) % step == 0) runSegment();
        if (stereo && frames_ == nextBound_) {
            const int slot = static_cast<int>(subIndex_ % 4);
            subRing_[static_cast<size_t>(slot)] = subSum_;
            subLen_[static_cast<size_t>(slot)] = nextBound_ - lastBound_;
            LL_ += subSum_[0]; RR_ += subSum_[1]; LR_ += subSum_[2];
            subSum_ = {};
            ++subIndex_;
            lastBound_ = nextBound_;
            nextBound_ = std::llround((subIndex_ + 1) * sampleRate_ / 10.0);
            if (subIndex_ >= 4) {
                double w0 = 0, w1 = 0, w2 = 0;
                long long len = 0;
                for (int k = 0; k < 4; ++k) {
                    w0 += subRing_[static_cast<size_t>(k)][0];
                    w1 += subRing_[static_cast<size_t>(k)][1];
                    w2 += subRing_[static_cast<size_t>(k)][2];
                    len += subLen_[static_cast<size_t>(k)];
                }
                const double ms = (w0 + w1) / (2.0 * static_cast<double>(len));
                const double denom = std::sqrt(w0 * w1);
                if (ms > std::pow(10.0, -50.0 / 10.0) && denom > 0) {
                    ++windows_;
                    if (w2 / denom < 0) ++negative_;
                }
            }
        }
    }
}

void MixAnalyzer::runSegment() {
    // the ring holds the last nperseg samples, oldest at ringPos_
    for (size_t r = 0; r < ring_.size(); ++r) {
        const auto& src = ring_[r];
        for (int i = 0; i < nperseg_; ++i) {
            const auto k = static_cast<size_t>((ringPos_ + i) % nperseg_);
            work_[static_cast<size_t>(i)] = {src[k] * window_[static_cast<size_t>(i)], 0.0};
        }
        fft_.forward(work_);
        auto& a = acc_[r];
        for (size_t k = 0; k < a.size(); ++k) a[k] += std::norm(work_[k]);
    }
    ++segments_;
}

double MixAnalyzer::bandPower(const std::vector<double>& psd, double lo, double hi) const {
    const double df = sampleRate_ / nperseg_;
    double p = 0.0;
    for (size_t k = 0; k < psd.size(); ++k) {
        const double f = static_cast<double>(k) * df;
        const double ov = std::min(f + df / 2.0, hi) - std::max(f - df / 2.0, lo);
        if (ov > 0) p += psd[k] * ov;
    }
    return p;
}

MixMeasurements MixAnalyzer::measurements() const {
    MixMeasurements m;
    m.seconds = seconds();
    m.integratedLufs = loud_.integratedLufs();
    m.loudnessRangeLu = loud_.loudnessRangeLu();
    const double tp = tp_.peakDbtp();
    if (std::isfinite(tp)) m.truePeakDbtp = tp;
    if (m.truePeakDbtp && m.integratedLufs) m.plrDb = *m.truePeakDbtp - *m.integratedLufs;

    const double nyq = sampleRate_ / 2.0;
    m.bandCentersHz = fractionalOctaveCenters(6, 20.0, std::min(20000.0, nyq / std::pow(2.0, 1.0 / 12.0)));
    if (segments_ > 0) {
        const double scale = 1.0 / (sampleRate_ * windowPower_);
        auto psdOf = [&](const std::vector<double>& acc) {
            std::vector<double> p(acc.size());
            for (size_t k = 0; k < acc.size(); ++k) {
                p[k] = acc[k] / static_cast<double>(segments_) * scale;
                if (k > 0 && k + 1 < acc.size()) p[k] *= 2.0;
            }
            return p;
        };
        std::vector<double> mean(acc_[0].size(), 0.0);
        for (int c = 0; c < channels_; ++c) {
            const auto p = psdOf(acc_[static_cast<size_t>(c)]);
            for (size_t k = 0; k < p.size(); ++k) mean[k] += p[k] / channels_;
        }
        const double half = std::pow(2.0, 1.0 / 12.0);
        for (double c : m.bandCentersHz) m.bandLevelsDbfs.push_back(dbPower(bandPower(mean, c / half, c * half)));

        if (frames_ > static_cast<long long>(sampleRate_)) {
            const auto mid = psdOf(acc_[channels_ == 2 ? 2 : 0]);
            const double df = sampleRate_ / nperseg_;
            double total = 0, sub = 0;
            for (size_t k = 0; k < mid.size(); ++k) {
                const double f = static_cast<double>(k) * df;
                if (f >= 1 && f <= 20000) total += mid[k];
                if (f >= 1 && f < 20) sub += mid[k];
            }
            m.infrasonicShareDb = (sub > 0 && total > 0) ? 10.0 * std::log10(sub / total) : -120.0;
        }
    } else {
        m.bandLevelsDbfs.assign(m.bandCentersHz.size(), std::nullopt);
    }

    if (channels_ == 2 && subIndex_ > 0) {
        m.correlation = corr(LR_, LL_, RR_);
        m.lowBandCorrelation = corr(lowLR_, lowLL_, lowRR_);
        if (windows_ > 0) m.negativeCorrelationShare = static_cast<double>(negative_) / static_cast<double>(windows_);
    }
    for (int c = 0; c < channels_; ++c) {
        const double mean = frames_ ? sum_[static_cast<size_t>(c)] / static_cast<double>(frames_) : 0.0;
        m.dcOffsetDbfs.push_back(mean != 0.0 ? std::optional<double>(20.0 * std::log10(std::abs(mean))) : std::nullopt);
    }
    m.clipEvents = clips_;
    return m;
}

// ------------------------------------------------------------------ diagnosis
double roundFrequency(double f) {
    auto rnd = [](double x) { return std::nearbyint(x); };  // banker's rounding, like Python's round()
    if (f < 100) return rnd(f);
    if (f < 1000) return rnd(f / 5) * 5;
    return rnd(f / 50) * 50;
}

namespace {

double median(std::vector<double> v) {
    std::sort(v.begin(), v.end());
    const size_t n = v.size();
    return n % 2 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}

// weighted least squares fit of a polynomial of degree `deg` (1 or 2), highest power first like numpy
std::array<double, 3> polyfit(const std::vector<double>& x, const std::vector<double>& y, const std::vector<double>& w, int deg) {
    const int n = deg + 1;
    double A[3][4] = {};
    for (size_t i = 0; i < x.size(); ++i) {
        double p[3] = {1.0, x[i], x[i] * x[i]};
        for (int r = 0; r < n; ++r) {
            for (int c = 0; c < n; ++c) A[r][c] += w[i] * p[r] * p[c];
            A[r][n] += w[i] * p[r] * y[i];
        }
    }
    for (int c = 0; c < n; ++c) {  // Gauss-Jordan with partial pivoting
        int piv = c;
        for (int r = c + 1; r < n; ++r) if (std::abs(A[r][c]) > std::abs(A[piv][c])) piv = r;
        for (int k = 0; k <= n; ++k) std::swap(A[c][k], A[piv][k]);
        for (int r = 0; r < n; ++r) {
            if (r == c || A[c][c] == 0.0) continue;
            const double f = A[r][c] / A[c][c];
            for (int k = c; k <= n; ++k) A[r][k] -= f * A[c][k];
        }
    }
    std::array<double, 3> lowFirst{};
    for (int i = 0; i < n; ++i) lowFirst[static_cast<size_t>(i)] = A[i][i] != 0.0 ? A[i][n] / A[i][i] : 0.0;
    // return as c0 + c1 x + c2 x^2
    return lowFirst;
}

double polyval(const std::array<double, 3>& c, double x) { return c[0] + c[1] * x + c[2] * x * x; }

double bandwidthLimit(const std::vector<double>& centers, const std::vector<double>& levels) {
    std::vector<double> ref;
    for (size_t i = 0; i < centers.size(); ++i)
        if (centers[i] >= 1000 && centers[i] <= 4000 && std::isfinite(levels[i])) ref.push_back(levels[i]);
    if (ref.empty()) return centers.back();
    const double r = median(ref);
    int top = -1;
    for (size_t i = 0; i < centers.size(); ++i) if (std::isfinite(levels[i]) && levels[i] > r - 40.0) top = static_cast<int>(i);
    return top < 0 ? centers.back() : centers[static_cast<size_t>(top)];
}

std::vector<double> spectralTrend(const std::vector<double>& centers, const std::vector<double>& levels, double fLo, double fHi) {
    std::vector<double> trend(centers.size(), kNaN), xs, ys;
    std::vector<size_t> idx;
    for (size_t i = 0; i < centers.size(); ++i)
        if (centers[i] >= fLo && centers[i] <= fHi && std::isfinite(levels[i])) {
            xs.push_back(std::log2(centers[i] / 1000.0));
            ys.push_back(levels[i]);
            idx.push_back(i);
        }
    if (xs.size() < 8) return trend;
    std::vector<double> w(xs.size(), 1.0);
    std::array<double, 3> coef{};
    for (int it = 0; it < 6; ++it) {
        coef = polyfit(xs, ys, w, 2);
        std::vector<double> r(xs.size()), ar(xs.size());
        for (size_t i = 0; i < xs.size(); ++i) { r[i] = ys[i] - polyval(coef, xs[i]); ar[i] = std::abs(r[i]); }
        double s = median(ar) / 0.6745;
        if (s == 0.0) s = 1.0;
        double sum = 0;
        for (size_t i = 0; i < xs.size(); ++i) {
            const double u = r[i] / (4.685 * s);
            w[i] = std::abs(u) < 1 ? (1 - u * u) * (1 - u * u) : 0.0;
            sum += w[i];
        }
        if (sum < 6) break;
    }
    for (size_t k = 0; k < idx.size(); ++k) trend[idx[k]] = polyval(coef, xs[k]);
    return trend;
}

double round1(double x) { return std::nearbyint(x * 10.0) / 10.0; }

}  // namespace

MixDiagnosis diagnoseMix(const MixMeasurements& m, const DiagnosisSettings& s) {
    MixDiagnosis out;
    // the Lab's report stores centres to 0.1 Hz and levels to 0.01 dB, and diagnoses from those
    std::vector<double> centers(m.bandCentersHz.size()), levels(m.bandCentersHz.size(), kNaN);
    for (size_t i = 0; i < centers.size(); ++i) {
        centers[i] = std::nearbyint(m.bandCentersHz[i] * 10.0) / 10.0;
        if (i < m.bandLevelsDbfs.size() && m.bandLevelsDbfs[i]) levels[i] = std::nearbyint(*m.bandLevelsDbfs[i] * 100.0) / 100.0;
    }
    if (centers.empty()) return out;
    const double fLimit = bandwidthLimit(centers, levels);
    out.bandwidthLimitHz = fLimit;
    const double trendHi = std::min(fLimit / 1.25, 16000.0);
    const auto trend = spectralTrend(centers, levels, s.trendMinHz, trendHi);
    std::vector<double> dev(centers.size()), devS(centers.size(), kNaN);
    for (size_t i = 0; i < centers.size(); ++i) dev[i] = levels[i] - trend[i];
    for (size_t i = 1; i + 1 < centers.size(); ++i)
        if (std::isfinite(dev[i - 1]) && std::isfinite(dev[i]) && std::isfinite(dev[i + 1]))
            devS[i] = (dev[i - 1] + dev[i] + dev[i + 1]) / 3.0;
    for (size_t i = 0; i < centers.size(); ++i) {
        out.trendDbfs.push_back(std::isfinite(trend[i]) ? std::optional<double>(trend[i]) : std::nullopt);
        out.deviationDb.push_back(std::isfinite(devS[i]) ? std::optional<double>(devS[i]) : std::nullopt);
    }

    struct Region { const char* name; double lo, hi, thr, q; };
    const Region regions[] = {
        {"boom", 50, 120, s.boomDb, 1.0}, {"mud", 150, 450, s.mudDb, 1.2},
        {"boxy", 450, 1000, s.boxyDb, 1.4}, {"harsh", 2000, 5000, s.harshDb, 1.5},
    };
    for (const auto& r : regions) {
        if (r.hi > trendHi) continue;
        int best = -1;
        for (size_t i = 0; i < centers.size(); ++i)
            if (centers[i] >= r.lo && centers[i] <= r.hi && std::isfinite(devS[i]) && (best < 0 || devS[i] > devS[static_cast<size_t>(best)]))
                best = static_cast<int>(i);
        if (best < 0) continue;
        const double d = devS[static_cast<size_t>(best)];
        if (d < r.thr) continue;
        MixIssue is;
        is.type = r.name;
        is.severity = d >= r.thr + 2 ? Severity::medium : Severity::low;
        is.measured = d; is.threshold = r.thr; is.freqLowHz = r.lo; is.freqHighHz = r.hi;
        is.correction = {CorrectionType::peakingEq, roundFrequency(centers[static_cast<size_t>(best)]), -round1(std::min(d * 0.7, 6.0)), r.q, 0, 1.0};
        out.issues.push_back(is);
    }

    if (fLimit >= 15000) {
        std::vector<double> rx, ry, w;
        for (size_t i = 0; i < centers.size(); ++i)
            if (centers[i] >= 1000 && centers[i] <= 6000 && std::isfinite(levels[i])) { rx.push_back(std::log2(centers[i])); ry.push_back(levels[i]); w.push_back(1.0); }
        double sum = 0; int n = 0;
        if (rx.size() >= 6) {
            const auto c = polyfit(rx, ry, w, 1);
            for (size_t i = 0; i < centers.size(); ++i)
                if (centers[i] >= 8000 && centers[i] <= 12500 && std::isfinite(levels[i])) { sum += levels[i] - polyval(c, std::log2(centers[i])); ++n; }
        }
        if (n > 0) {
            const double d = sum / n;
            if (d <= s.dullDb) {
                MixIssue is;
                is.type = "dull"; is.severity = Severity::low; is.measured = d; is.threshold = s.dullDb;
                is.freqLowHz = 8000; is.freqHighHz = 12500;
                is.correction = {CorrectionType::highShelf, 10000.0, round1(std::min(-d * 0.5, 3.0)), 0.707, 0, 1.0};
                out.issues.push_back(is);
            }
        }
    }

    if (m.infrasonicShareDb && *m.infrasonicShareDb > s.rumbleShareDb) {
        MixIssue is;
        is.type = "rumble";
        is.severity = *m.infrasonicShareDb > s.rumbleShareDb + 10 ? Severity::medium : Severity::low;
        is.measured = *m.infrasonicShareDb; is.threshold = s.rumbleShareDb; is.freqLowHz = 1; is.freqHighHz = 20;
        is.correction = {CorrectionType::highpass, 20.0, 0, 0.707, 4, 1.0};
        out.issues.push_back(is);
    }
    if (m.lowBandCorrelation && *m.lowBandCorrelation < s.lowBandCorrelation) {
        MixIssue is;
        is.type = "wide_low_end";
        is.severity = *m.lowBandCorrelation < 0 ? Severity::high : Severity::medium;
        is.measured = *m.lowBandCorrelation; is.threshold = s.lowBandCorrelation; is.freqLowHz = 20; is.freqHighHz = 150;
        is.correction = {CorrectionType::bassMono, 120.0, 0, 0.707, 0, 1.0};
        out.issues.push_back(is);
    }
    if (m.negativeCorrelationShare && *m.negativeCorrelationShare > 0.05) {
        MixIssue is;
        is.type = "phase"; is.severity = Severity::high; is.measured = *m.negativeCorrelationShare * 100; is.threshold = 5.0;
        out.issues.push_back(is);
    }
    std::optional<double> worstDc;
    for (const auto& d : m.dcOffsetDbfs)
        if (d && *d > s.dcOffsetDbfs && (!worstDc || *d > *worstDc)) worstDc = d;
    if (worstDc) {
        MixIssue is;
        is.type = "dc_offset"; is.severity = Severity::medium; is.measured = *worstDc; is.threshold = s.dcOffsetDbfs;
        is.correction = {CorrectionType::dcRemove, 5.0, 0, 0.707, 1, 1.0};
        out.issues.push_back(is);
    }
    if (m.clipEvents > 0) {
        MixIssue is;
        is.type = "clipping"; is.severity = Severity::high; is.measured = static_cast<double>(m.clipEvents);
        out.issues.push_back(is);
    }
    if (m.plrDb && *m.plrDb < s.overCompressedPlrDb && m.loudnessRangeLu && *m.loudnessRangeLu < s.overCompressedLraLu) {
        MixIssue is;
        is.type = "over_compression"; is.severity = Severity::medium; is.measured = *m.plrDb; is.threshold = s.overCompressedPlrDb;
        out.issues.push_back(is);
    }
    std::stable_sort(out.issues.begin(), out.issues.end(), [](const MixIssue& a, const MixIssue& b) {
        if (a.severity != b.severity) return static_cast<int>(a.severity) < static_cast<int>(b.severity);
        return a.type < b.type;
    });
    return out;
}

} // namespace souq

// Radix-2 complex FFT, in place. Size must be a power of two. Used by the
// spectrum analysis (Welch) of Mix Doctor; not called on the audio thread.
#pragma once

#include <complex>
#include <vector>

namespace souq {

class Fft {
public:
    explicit Fft(int size = 0) { setSize(size); }
    void setSize(int size);
    int size() const { return n_; }
    void forward(std::vector<std::complex<double>>& data) const;

private:
    int n_ = 0;
    std::vector<int> rev_;
    std::vector<std::complex<double>> twiddle_;
};

} // namespace souq

#include "souq/fft.h"

#include <cmath>
#include <utility>

namespace souq {

void Fft::setSize(int size) {
    n_ = size;
    rev_.assign(static_cast<size_t>(size), 0);
    twiddle_.resize(static_cast<size_t>(size / 2));
    if (size < 2) return;
    int bits = 0;
    while ((1 << bits) < size) ++bits;
    for (int i = 0; i < size; ++i) {
        int r = 0;
        for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b);
        rev_[static_cast<size_t>(i)] = r;
    }
    const double pi = 3.14159265358979323846;
    for (int k = 0; k < size / 2; ++k)
        twiddle_[static_cast<size_t>(k)] = std::polar(1.0, -2.0 * pi * k / size);
}

void Fft::forward(std::vector<std::complex<double>>& a) const {
    const int n = n_;
    for (int i = 0; i < n; ++i) {
        const int r = rev_[static_cast<size_t>(i)];
        if (i < r) std::swap(a[static_cast<size_t>(i)], a[static_cast<size_t>(r)]);
    }
    for (int len = 2; len <= n; len <<= 1) {
        const int half = len >> 1, step = n / len;
        for (int i = 0; i < n; i += len)
            for (int j = 0; j < half; ++j) {
                const auto w = twiddle_[static_cast<size_t>(j * step)];
                auto& u = a[static_cast<size_t>(i + j)];
                auto& v = a[static_cast<size_t>(i + j + half)];
                const auto t = v * w;
                v = u - t;
                u = u + t;
            }
    }
}

} // namespace souq

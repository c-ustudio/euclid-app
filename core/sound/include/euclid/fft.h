// A small in-place radix-2 FFT (complex, double precision), for the reverb's convolution and the tests.
#pragma once
#include <cmath>
#include <complex>
#include <utility>
#include <vector>

namespace euclid {

class FFT {
public:
  explicit FFT(int n) : n_(n), tw_(n > 1 ? n - 1 : 1) {
    int lg = 0; while ((1 << lg) < n) lg++;
    for (int i = 0; i < n; i++){ int r = 0; for (int b = 0; b < lg; b++) if (i >> b & 1) r |= 1 << (lg - 1 - b); if (i < r) swaps_.push_back({ i, r }); }
    // each pass's own factors side by side (half of them from half - 1 on), so that a pass reads them one after the other
    std::vector<std::complex<double>> w(n / 2 + 1); for (int i = 0; i < n / 2; i++) w[(size_t)i] = std::polar(1.0, -2 * 3.14159265358979323846 * i / n);
    for (int half = 1; half < n; half <<= 1) for (int j = 0; j < half; j++) tw_[(size_t)(half - 1 + j)] = w[(size_t)(j * (n / (2 * half)))];
  }
  int size() const { return n_; }
  // forward (inverse = false) or inverse (unscaled: divide by n yourself)
  void run(std::complex<double>* a, bool inverse) const {
    order(a);
    for (int len = 2; len <= n_; len <<= 1) for (int i = 0; i < n_; i += len) flies(a, i, len >> 1, 0, len >> 1, inverse);
  }
  // the same sums as run(), in pieces: first order(), then each pass (len = 2, 4, ... n), itself in two halves (which = 0, 1)
  void order(std::complex<double>* a) const { for (const auto& s : swaps_) std::swap(a[s.first], a[s.second]); }
  void pass(std::complex<double>* a, int len, int which, bool inverse) const {
    const int half = len >> 1, groups = n_ / len;
    const int i0 = groups > 1 ? groups / 2 * which : 0, i1 = groups > 1 ? groups / 2 * (which + 1) : 1;
    const int j0 = groups > 1 ? 0 : half / 2 * which, j1 = groups > 1 ? half : half / 2 * (which + 1);
    for (int g = i0; g < i1; g++) flies(a, g * len, half, j0, j1, inverse);
  }
private:
  // one group's butterflies, from j0 to j1: written out in plain numbers, so that a compiler does several at once. The sums and their order are what they always were
  void flies(std::complex<double>* a, int i, int half, int j0, int j1, bool inverse) const {
    double* __restrict u = reinterpret_cast<double*>(a + i); double* __restrict x = reinterpret_cast<double*>(a + i + half); const double* __restrict w = reinterpret_cast<const double*>(tw_.data() + (half - 1));
    if (inverse) flies<true>(u, x, w, j0, j1); else flies<false>(u, x, w, j0, j1);
  }
  template <bool INV> static void flies(double* __restrict u, double* __restrict x, const double* __restrict w, int j0, int j1){
    for (int j = 2 * j0; j < 2 * j1; j += 2){
      const double wr = w[j], wi = INV ? -w[j + 1] : w[j + 1], xr = x[j], xi = x[j + 1], ur = u[j], ui = u[j + 1];
      const double vr = xr * wr - xi * wi, vi = xr * wi + xi * wr;
      u[j] = ur + vr; u[j + 1] = ui + vi; x[j] = ur - vr; x[j + 1] = ui - vi;
    }
  }
  int n_; std::vector<std::pair<int, int>> swaps_; std::vector<std::complex<double>> tw_;
};

}  // namespace euclid

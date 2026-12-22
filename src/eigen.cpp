#include "eigen.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <utility>

namespace gi {
namespace {

/// Reduces `a` to tridiagonal T = Q^T A Q. Fills the diagonal `d` and the
/// off-diagonal `e` (e[i] couples i and i+1) and returns Q^T.
Matrix tridiagonalize(Matrix& a, std::vector<double>& d, std::vector<double>& e) {
    const std::size_t n = a.size();
    std::vector<std::vector<double>> reflectors(n);
    std::vector<double> p(n);

    for (std::size_t k = 0; k + 2 < n; ++k) {
        // Reflect column k below the diagonal onto its first entry.
        std::vector<double> v(n, 0.0);
        double scale = 0.0;
        for (std::size_t i = k + 1; i < n; ++i) scale = std::max(scale, std::abs(a(i, k)));
        double tail = 0.0;
        for (std::size_t i = k + 2; i < n; ++i) tail = std::max(tail, std::abs(a(i, k)));
        if (tail == 0.0) {
            e[k] = a(k + 1, k);
            continue;
        }
        double norm = 0.0;
        for (std::size_t i = k + 1; i < n; ++i) {
            v[i] = a(i, k) / scale;
            norm += v[i] * v[i];
        }
        norm = std::sqrt(norm);
        const double alpha = v[k + 1] > 0 ? -norm : norm;
        v[k + 1] -= alpha;
        double length = 0.0;
        for (std::size_t i = k + 1; i < n; ++i) length += v[i] * v[i];
        length = std::sqrt(length);
        for (std::size_t i = k + 1; i < n; ++i) v[i] /= length;
        e[k] = alpha * scale;

        // A <- H A H with H = I - 2 v v^T, written as the rank-two update
        // A - v w^T - w v^T where w = 2 (A v - (v^T A v) v).
        double projection = 0.0;
        for (std::size_t i = k + 1; i < n; ++i) {
            const double* row = a.row(i);
            double sum = 0.0;
            for (std::size_t j = k + 1; j < n; ++j) sum += row[j] * v[j];
            p[i] = sum;
            projection += v[i] * sum;
        }
        for (std::size_t i = k + 1; i < n; ++i) p[i] = 2.0 * (p[i] - projection * v[i]);
        for (std::size_t i = k + 1; i < n; ++i) {
            double* row = a.row(i);
            const double vi = v[i];
            const double wi = p[i];
            for (std::size_t j = k + 1; j < n; ++j) row[j] -= vi * p[j] + wi * v[j];
        }
        reflectors[k] = std::move(v);
    }
    for (std::size_t i = 0; i < n; ++i) d[i] = a(i, i);
    if (n >= 2) e[n - 2] = a(n - 1, n - 2);

    Matrix q(n);
    for (std::size_t i = 0; i < n; ++i) q(i, i) = 1.0;
    std::vector<double> t(n);
    for (std::size_t k = n; k-- > 0;) {
        const auto& v = reflectors[k];
        if (v.empty()) continue;
        std::fill(t.begin(), t.end(), 0.0);
        for (std::size_t i = k + 1; i < n; ++i) {
            const double* row = q.row(i);
            for (std::size_t j = k + 1; j < n; ++j) t[j] += v[i] * row[j];
        }
        for (std::size_t i = k + 1; i < n; ++i) {
            double* row = q.row(i);
            const double factor = 2.0 * v[i];
            for (std::size_t j = k + 1; j < n; ++j) row[j] -= factor * t[j];
        }
    }
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = 0; j < i; ++j) std::swap(q(i, j), q(j, i));
    }
    return q;
}

/// Implicit QL with Wilkinson-style shifts. Rotations are applied to rows of
/// `z`, which keeps the inner loop on contiguous memory.
void implicit_ql(std::vector<double>& d, std::vector<double>& e, Matrix& z) {
    const std::size_t n = d.size();
    double norm = 0.0;
    for (std::size_t i = 0; i < n; ++i) norm = std::max(norm, std::abs(d[i]) + std::abs(e[i]));
    const double tolerance = std::numeric_limits<double>::epsilon() * norm;

    for (std::size_t l = 0; l < n; ++l) {
        for (int iteration = 0;; ++iteration) {
            std::size_t m = l;
            while (m + 1 < n && std::abs(e[m]) > tolerance) ++m;
            if (m == l) break;
            if (iteration == 100) throw std::runtime_error("eigenvalue iteration did not converge");

            double g = (d[l + 1] - d[l]) / (2.0 * e[l]);
            double r = std::hypot(g, 1.0);
            g = d[m] - d[l] + e[l] / (g + std::copysign(r, g));
            double s = 1.0;
            double c = 1.0;
            double p = 0.0;
            bool deflated = false;
            for (std::size_t i = m; i-- > l;) {
                const double f = s * e[i];
                const double b = c * e[i];
                r = std::hypot(f, g);
                e[i + 1] = r;
                if (r == 0.0) {
                    d[i + 1] -= p;
                    e[m] = 0.0;
                    deflated = true;
                    break;
                }
                s = f / r;
                c = g / r;
                g = d[i + 1] - p;
                r = (d[i] - g) * s + 2.0 * c * b;
                p = s * r;
                d[i + 1] = g + p;
                g = c * r - b;
                double* low = z.row(i);
                double* high = z.row(i + 1);
                for (std::size_t k = 0; k < n; ++k) {
                    const double x = high[k];
                    high[k] = s * low[k] + c * x;
                    low[k] = c * low[k] - s * x;
                }
            }
            if (deflated) continue;
            d[l] -= p;
            e[l] = g;
            e[m] = 0.0;
        }
    }
}

}  // namespace

EigenSystem eigen_symmetric(Matrix a) {
    const std::size_t n = a.size();
    std::vector<double> d(n);
    std::vector<double> e(n, 0.0);
    Matrix z = tridiagonalize(a, d, e);
    implicit_ql(d, e, z);

    std::vector<std::size_t> order(n);
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(),
                     [&](std::size_t x, std::size_t y) { return d[x] < d[y]; });

    EigenSystem result{std::vector<double>(n), Matrix(n)};
    for (std::size_t k = 0; k < n; ++k) {
        const double* source = z.row(order[k]);
        // An eigenvector's sign is arbitrary, so make its largest entry positive.
        // The slack stops rounding noise from choosing between equal magnitudes.
        std::size_t peak = 0;
        for (std::size_t i = 1; i < n; ++i) {
            if (std::abs(source[i]) > std::abs(source[peak]) + 1e-9) peak = i;
        }
        const double sign = source[peak] < 0 ? -1.0 : 1.0;
        result.values[k] = d[order[k]];
        std::transform(source, source + n, result.vectors.row(k),
                       [sign](double x) { return sign * x; });
    }
    return result;
}

double max_residual(const Matrix& a, const EigenSystem& system) {
    const std::size_t n = a.size();
    double worst = 0.0;
    for (std::size_t k = 0; k < n; ++k) {
        const double* v = system.vectors.row(k);
        for (std::size_t i = 0; i < n; ++i) {
            const double* row = a.row(i);
            double sum = -system.values[k] * v[i];
            for (std::size_t j = 0; j < n; ++j) sum += row[j] * v[j];
            worst = std::max(worst, std::abs(sum));
        }
    }
    return worst;
}

}  // namespace gi

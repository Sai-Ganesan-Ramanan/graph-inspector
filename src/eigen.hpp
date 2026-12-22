#pragma once

#include <cstddef>
#include <vector>

namespace gi {

/// Dense row-major square matrix.
class Matrix {
public:
    explicit Matrix(std::size_t n = 0) : n_(n), data_(n * n, 0.0) {}
    std::size_t size() const { return n_; }
    double* row(std::size_t i) { return data_.data() + i * n_; }
    const double* row(std::size_t i) const { return data_.data() + i * n_; }
    double& operator()(std::size_t i, std::size_t j) { return data_[i * n_ + j]; }
    double operator()(std::size_t i, std::size_t j) const { return data_[i * n_ + j]; }

private:
    std::size_t n_;
    std::vector<double> data_;
};

struct EigenSystem {
    std::vector<double> values;  ///< ascending
    Matrix vectors;              ///< row k is the unit eigenvector of values[k]
};

/// Full eigendecomposition of a symmetric matrix: Householder reduction to
/// tridiagonal form, then the implicitly shifted QL algorithm. O(n^3).
EigenSystem eigen_symmetric(Matrix a);

/// Largest entry of |A v - lambda v| over all computed pairs.
double max_residual(const Matrix& a, const EigenSystem& system);

}  // namespace gi

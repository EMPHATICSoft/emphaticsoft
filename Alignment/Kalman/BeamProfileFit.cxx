#include "Alignment/Kalman/BeamProfileFit.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace emph {
namespace alignment {

  std::array<double, 2> AlignProfileNormal(double u, double v,
                                            double referenceU, double referenceV)
  {
    const double length = std::hypot(u, v);
    const double referenceLength = std::hypot(referenceU, referenceV);
    if (!(length > 0.) || !std::isfinite(length) ||
        !(referenceLength > 0.) || !std::isfinite(referenceLength))
      throw std::runtime_error("BeamProfile: invalid sensor normal");
    const double sign = u * referenceU + v * referenceV < 0. ? -1. : 1.;
    return {{sign * u / length, sign * v / length}};
  }

  double PredictBeamProfile(const BeamParameters& parameters, const ProfilePoint& point,
                            const BeamProjection& projection)
  {
    if (point.components.empty()) return projection(parameters, point);
    double prediction = 0., weight = 0.;
    for (const auto& component : point.components) {
      if (!(component.weight > 0.) || !std::isfinite(component.weight) ||
          !std::isfinite(component.z) || !std::isfinite(component.u) ||
          !std::isfinite(component.v))
        throw std::runtime_error("BeamProfile: invalid sensor projection");
      const ProfilePoint sensor{component.z, component.u, component.v, point.mean, point.error};
      const double value = projection(parameters, sensor);
      if (!std::isfinite(value))
        throw std::runtime_error("BeamProfile: non-finite trajectory prediction");
      prediction += component.weight * value;
      weight += component.weight;
    }
    return prediction / weight;
  }

  BeamParameters FitBeamProfile(const std::vector<ProfilePoint>& references,
                                const BeamProjection& projection)
  {
    if (references.size() < 4)
      throw std::runtime_error("BeamProfile: at least four reference profiles are required");
    for (const auto& ref : references)
      if (!(ref.error > 0.) || !std::isfinite(ref.error) ||
          !std::isfinite(ref.mean) || !std::isfinite(ref.z) ||
          !std::isfinite(ref.u) || !std::isfinite(ref.v))
        throw std::runtime_error("BeamProfile: invalid reference profile");

    BeamParameters parameters{};
    for (int iteration = 0; iteration < 20; ++iteration) {
      double matrix[4][5]{};
      for (const auto& ref : references) {
        const double prediction = PredictBeamProfile(parameters, ref, projection);
        if (!std::isfinite(prediction))
          throw std::runtime_error("BeamProfile: non-finite trajectory prediction");
        double derivative[4];
        for (int i = 0; i < 4; ++i) {
          auto plus = parameters, minus = parameters;
          plus[i] += 1.e-3;
          minus[i] -= 1.e-3;
          derivative[i] = (PredictBeamProfile(plus, ref, projection) -
                           PredictBeamProfile(minus, ref, projection)) / 0.002;
        }
        const double weight = 1. / (ref.error * ref.error);
        for (int i = 0; i < 4; ++i) {
          for (int j = 0; j < 4; ++j)
            matrix[i][j] += weight * derivative[i] * derivative[j];
          matrix[i][4] += weight * derivative[i] * (ref.mean - prediction);
        }
      }
      double scale = 0.;
      for (int i = 0; i < 4; ++i) scale = std::max(scale, std::abs(matrix[i][i]));
      for (int col = 0; col < 4; ++col) {
        int pivot = col;
        for (int row = col + 1; row < 4; ++row)
          if (std::abs(matrix[row][col]) > std::abs(matrix[pivot][col]))
            pivot = row;
        if (!(std::abs(matrix[pivot][col]) > scale * 1.e-12))
          throw std::runtime_error("BeamProfile: fixed profiles do not determine a trajectory");
        for (int j = col; j < 5; ++j) std::swap(matrix[col][j], matrix[pivot][j]);
        const double d = matrix[col][col];
        for (int j = col; j < 5; ++j) matrix[col][j] /= d;
        for (int row = 0; row < 4; ++row) {
          if (row == col) continue;
          const double factor = matrix[row][col];
          for (int j = col; j < 5; ++j) matrix[row][j] -= factor * matrix[col][j];
        }
      }
      double maxStep = 0.;
      for (int i = 0; i < 4; ++i) {
        parameters[i] += matrix[i][4];
        maxStep = std::max(maxStep, std::abs(matrix[i][4]));
      }
      if (maxStep < 1.e-6) return parameters;
    }
    throw std::runtime_error("BeamProfile: reference trajectory did not converge");
  }

} // namespace alignment
} // namespace emph

#ifndef ALIGNMENT_BEAMPROFILEFIT_H
#define ALIGNMENT_BEAMPROFILEFIT_H

#include <array>
#include <functional>
#include <vector>

namespace emph {
namespace alignment {

  struct ProfileComponent {
    double z, u, v, weight;
  };

  struct ProfilePoint {
    double z, u, v, mean, error;
    std::vector<ProfileComponent> components{};
  };

  using BeamParameters = std::array<double, 4>;
  using BeamProjection = std::function<double(const BeamParameters&, const ProfilePoint&)>;

  std::array<double, 2> AlignProfileNormal(double u, double v,
                                            double referenceU, double referenceV);
  double PredictBeamProfile(const BeamParameters& parameters, const ProfilePoint& point,
                            const BeamProjection& projection);

  // Fits x, y and scaled x/y slopes to independent reference-profile means.
  BeamParameters FitBeamProfile(const std::vector<ProfilePoint>& references,
                                const BeamProjection& projection);

} // namespace alignment
} // namespace emph
#endif

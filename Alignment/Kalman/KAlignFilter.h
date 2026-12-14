#ifndef ALIGNMENT_KALIGNFILTER_H
#define ALIGNMENT_KALIGNFILTER_H

#include <vector>

namespace emph {
namespace alignment {

  class KAlignFilter {
  public:
    KAlignFilter(const std::vector<double>& priorMean,
                 const std::vector<std::vector<double>>& priorCovariance);

    const std::vector<double>& GetMean() const { return fMean; }
    const std::vector<std::vector<double>>& GetCovariance() const
    {
      return fCovariance;
    }

    // observation = jacobian * alignment + independent Gaussian noise.
    void UpdateIndependentMeasurement(const std::vector<double>& jacobian,
                                     double observation,
                                     double variance);

    // Applies a set of independent scalar observations (e.g. all innovations
    // of one track) as a single transaction: if any update throws, the mean
    // and covariance are left exactly as they were before the call.
    void UpdateIndependentMeasurements(
      const std::vector<std::vector<double>>& jacobians,
      const std::vector<double>& observations,
      const std::vector<double>& variances);

  private:
    static void Update(std::vector<double>& mean,
                       std::vector<std::vector<double>>& covariance,
                       const std::vector<double>& jacobian,
                       double observation,
                       double variance);

    std::vector<double> fMean;
    std::vector<std::vector<double>> fCovariance;
  };

} // namespace alignment
} // namespace emph

#endif

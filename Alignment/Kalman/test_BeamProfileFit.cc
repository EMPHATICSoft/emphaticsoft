#define BOOST_TEST_MODULE test_BeamProfileFit
#include <boost/test/unit_test.hpp>

#include "Alignment/Kalman/BeamProfileFit.h"
#include <cmath>
#include <stdexcept>

BOOST_AUTO_TEST_CASE(fits_reference_lines_and_predicts_shift)
{
  using namespace emph::alignment;
  const BeamParameters truth{{1.5, -2., 3., -4.}};
  const auto projection = [](const BeamParameters& p, const ProfilePoint& point) {
    return point.u * (p[0] + p[2] * point.z / 100.) +
           point.v * (p[1] + p[3] * point.z / 100.);
  };
  std::vector<ProfilePoint> points{
    {0., 1., 0., 0., 0.1}, {0., 0., 1., 0., 0.1},
    {100., 1., 0., 0., 0.1}, {100., 0., 1., 0., 0.1}
  };
  for (auto& point : points) point.mean = projection(truth, point);
  const auto fit = FitBeamProfile(points, projection);
  for (int i = 0; i < 4; ++i) BOOST_CHECK_SMALL(fit[i] - truth[i], 1.e-7);
  ProfilePoint shifted{50., 1., 0., projection(truth, {50., 1., 0., 0., 0.1}) + 2.5, 0.1};
  BOOST_CHECK_SMALL((projection(fit, shifted) - shifted.mean) + 2.5, 1.e-7);
}

BOOST_AUTO_TEST_CASE(rejects_underdetermined_reference)
{
  using namespace emph::alignment;
  std::vector<ProfilePoint> points(4, {0., 1., 0., 0., 1.});
  const auto projection = [](const BeamParameters& p, const ProfilePoint&) {
    return p[0];
  };
  BOOST_CHECK_THROW(FitBeamProfile(points, projection), std::runtime_error);
}

BOOST_AUTO_TEST_CASE(fits_count_weighted_rotated_and_staggered_sensors)
{
  using namespace emph::alignment;
  const double angle = 2. * std::acos(-1.) / 180.;
  const auto normal = AlignProfileNormal(-std::cos(angle), -std::sin(angle), 1., 0.);
  BOOST_CHECK_CLOSE(normal[0], std::cos(angle), 1.e-10);
  BOOST_CHECK_CLOSE(normal[1], std::sin(angle), 1.e-10);
  BOOST_CHECK_THROW(AlignProfileNormal(0., 0., 1., 0.), std::runtime_error);
  const BeamParameters truth{{3., -7., 2., 4.}};
  const auto projection = [](const BeamParameters& p, const ProfilePoint& point) {
    const double x = p[0] + p[2] * point.z / 100. + 0.0002 * point.z * point.z;
    const double y = p[1] + p[3] * point.z / 100.;
    return point.u * x + point.v * y;
  };
  std::vector<ProfilePoint> points{
    {0., 1., 0., 0., 0.1}, {0., 0., 1., 0., 0.1},
    {100., 1., 0., 0., 0.1}, {100., 0., 1., 0., 0.1}
  };
  points[0].components = {{0., 1., 0., 1.}, {10., normal[0], normal[1], 3.}};
  points[2].components = {{90., 1., 0., 3.}, {110., normal[0], normal[1], 1.}};
  for (auto& point : points) point.mean = PredictBeamProfile(truth, point, projection);
  const double first = projection(truth, {0., 1., 0., 0., 0.1});
  const double second = projection(truth, {10., normal[0], normal[1], 0., 0.1});
  BOOST_CHECK_SMALL(points[0].mean - (first + 3. * second) / 4., 1.e-12);
  const auto fit = FitBeamProfile(points, projection);
  for (int i = 0; i < 4; ++i) BOOST_CHECK_SMALL(fit[i] - truth[i], 1.e-7);
  BOOST_CHECK_SMALL(PredictBeamProfile(fit, points[0], projection) - points[0].mean, 1.e-9);
}

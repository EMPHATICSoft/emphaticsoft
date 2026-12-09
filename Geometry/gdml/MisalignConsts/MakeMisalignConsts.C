#include "TRandom.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>

// Keep station 0 and station 4 plane 0 fixed.
void MakeMisalignConsts(int nFiles = 100)
{

  TRandom myRand(542372104);

  double xoff = 3; // mm for x-position offset width
  double yoff = 3; // mm for y-position offset width
  double zoff = 0.; // mm for z-position offset width
  double phioff = 2.; // degrees for rotation about the z-axis
  int nStations = 8;
  int nPlanes = 3;
  int nSensors = 2;
  for (int iFile = 0; iFile<=nFiles; ++iFile) {

    std::stringstream fname;
    fname << "MisalignConst_" << iFile << ".txt";
    std::ofstream fout;
    fout.open(fname.str().c_str());
    if (!fout) throw std::runtime_error("Cannot open " + fname.str());
    fout.precision(std::numeric_limits<double>::max_digits10);
    for (int iStation = 0; iStation<nStations; ++iStation) {
      for (int iPlane = 0; iPlane<nPlanes; ++iPlane) {
        const bool fixed = iFile == 0 || iStation == 0 ||
                           (iStation == 4 && iPlane == 0);
        const double planeZ = fixed ? 0. : myRand.Gaus(0, zoff);
        double minX = 0., maxX = 0., minY = 0., maxY = 0.;
        double minPhi = 0., maxPhi = 0.;
        for (int iSensor = 0; iSensor<nSensors; ++iSensor) {
          double x = 0., y = 0., phi = 0.;
          if (!fixed) {
            // Sample each Gaussian subject to the limits against every
            // previously generated sensor in the plane.
            auto sample = [&](double width, double min, double max, double limit) {
              double value;
              do {
                value = myRand.Gaus(0, width);
              } while (iSensor > 0 &&
                       (std::abs(value - min) > limit ||
                        std::abs(value - max) > limit));
              return value;
            };
            x = sample(xoff, minX, maxX, 2.);
            y = sample(yoff, minY, maxY, 2.);
            phi = sample(phioff, minPhi, maxPhi, 1.);
            if (iSensor == 0) {
              minX = maxX = x;
              minY = maxY = y;
              minPhi = maxPhi = phi;
            } else {
              minX = std::min(minX, x); maxX = std::max(maxX, x);
              minY = std::min(minY, y); maxY = std::max(maxY, y);
              minPhi = std::min(minPhi, phi); maxPhi = std::max(maxPhi, phi);
            }
          }
          fout << iStation << "  " << iPlane << "  " << iSensor << "  "
               << x << "  " << y << "  " << planeZ << "  "
               << phi << "  " << 0 << "  " << 0 << '\n';
        }
      }
    }
    fout.close();
    if (!fout) throw std::runtime_error("Error writing " + fname.str());
  }
}

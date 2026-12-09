#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "art/Framework/Core/EDAnalyzer.h"
#include "art/Framework/Core/ModuleMacros.h"
#include "art/Framework/Principal/Event.h"
#include "art/Framework/Principal/Handle.h"
#include "art_root_io/TFileService.h"
#include "fhiclcpp/ParameterSet.h"
#include "TH1D.h"
#include "TGeoMatrix.h"

#include "Align/Align.h"
#include "Align/service/AlignService.h"
#include "Alignment/Kalman/BeamProfileFit.h"
#include "Alignment/Kalman/KAlignParameters.h"
#include "DetGeoMap/service/DetGeoMapService.h"
#include "Geometry/service/GeometryService.h"
#include "KalmanReco/KLSMeasurement.h"
#include "KalmanReco/KTracker.h"
#include "MagneticField/service/MagneticFieldService.h"
#include "RecoBase/LineSegment.h"
#include "RecoBase/TrackSegment.h"

namespace emph {
  class BeamProfileAlign : public art::EDAnalyzer {
  public:
    explicit BeamProfileAlign(fhicl::ParameterSet const& p);
    void analyze(const art::Event& event) override;
    void endJob() override;

  private:
    struct Plane {
      double u = 0., v = 0., z = 0.;
      std::vector<alignment::SensorKey> sensors;
      std::map<alignment::SensorKey, alignment::ProfileComponent> sensorGeometry;
      std::map<alignment::SensorKey, unsigned long> sensorCounts;
      TH1D* histogram = nullptr;
      unsigned long count = 0;
      double sum = 0., sum2 = 0.;
    };
    using PlaneKey = std::pair<int, int>;
    void initialize();

    fhicl::ParameterSet fKalman;
    std::string fLineLabel, fTrackLabel, fOutput, fBaselineOutput, fProposalOutput;
    double fMomentum;
    int fCharge;
    unsigned int fMinEntries;
    bool fIncludeUpstream;
    unsigned int fMinMeasurements;
    double fTargetZ = 0.;
    bool fInitialized = false;
    alignment::KAlignParameters fParameters;
    std::map<PlaneKey, Plane> fPlanes;
    kalman::KTracker fTracker;
  };

  BeamProfileAlign::BeamProfileAlign(fhicl::ParameterSet const& p)
    : EDAnalyzer(p), fKalman(p.get<fhicl::ParameterSet>("KalmanSettings")),
      fLineLabel(fKalman.get<std::string>("LineSegmentLabel")),
      fTrackLabel(fKalman.get<std::string>("TrackSegmentLabel")),
      fOutput(p.get<std::string>("OutputAlignFile", "")),
      fBaselineOutput(p.get<std::string>("OutputBaselineFile", "")),
      fProposalOutput(p.get<std::string>("OutputProposalFile", "")),
      fMomentum(p.get<double>("ReferenceMomentum")),
      fCharge(p.get<int>("ReferenceChargeSign")),
      fMinEntries(p.get<unsigned int>("MinEntries", 20)),
      fIncludeUpstream(fKalman.get<bool>("IncludeUpstream", true)),
      fMinMeasurements(fKalman.get<unsigned int>("MinMeasurements", 8))
  {
    if (!(fMomentum > 0.) || !std::isfinite(fMomentum) ||
        (fCharge != -1 && fCharge != 1) || fMinEntries < 2)
      throw std::invalid_argument("BeamProfileAlign: invalid reference momentum, charge, or MinEntries");
  }

  void BeamProfileAlign::initialize()
  {
    art::ServiceHandle<emph::geo::GeometryService> geo;
    art::ServiceHandle<emph::dgmap::DetGeoMapService> dgm;
    art::ServiceHandle<emph::MagneticFieldService> mag;
    art::ServiceHandle<art::TFileService> tfs;
    const auto* geometry = geo->Geo();
    fTracker.SetBField(mag->Field());
    fTargetZ = (geometry->TargetDSZPos() + geometry->TargetUSZPos()) / 2.;
    fTracker.SetFieldOffset(fKalman.get<double>("FieldOffsetX", 0.),
                            fKalman.get<double>("FieldOffsetY", 0.));
    fTracker.SetRK4Parameters(fKalman.get<int>("RK4MaxNStep", 10000),
                              fKalman.get<double>("RK4MaxZStep", 0.5));
    for (int s = 0; s < geometry->NSSDStations(); ++s) {
      const auto* station = geometry->GetSSDStation(s);
      for (int p = 0; p < station->NPlanes(); ++p) {
        const auto* plane = station->GetPlane(p);
        auto& profile = fPlanes[{s, p}];
        for (int n = 0; n < plane->NSSDs(); ++n) {
          alignment::SensorKey key{s, p, n};
          fParameters.AddSensor(key);
          rb::LineSegment ls;
          if (!dgm->Map()->StationSensorPlaneToLineSegment(
                s, n, p, ls, plane->SSD(n)->NStrips() / 2))
            throw std::runtime_error("BeamProfileAlign: cannot map sensor geometry");
          kalman::KLSMeasurement meas(ls);
          if (profile.sensors.empty()) {
            profile.u = meas.GetU();
            profile.v = meas.GetV();
            profile.z = ls.X0().Z();
          }
          const auto normal = alignment::AlignProfileNormal(
            meas.GetU(), meas.GetV(), profile.u, profile.v);
          profile.sensors.push_back(key);
          profile.sensorGeometry.emplace(key, alignment::ProfileComponent{
            ls.X0().Z(), normal[0], normal[1], 0.});
        }
        const std::string name = "profile_" + std::to_string(s) + "_" + std::to_string(p);
        profile.histogram = tfs->make<TH1D>(name.c_str(),
          (name + ";global coordinate normal to strips (mm);segments").c_str(),
          800, -200., 200.);
      }
    }
    fParameters.AddMagnet();
    for (const auto& spec : fKalman.get<std::vector<std::string>>("FixedParameters", {}))
      fParameters.Fix(spec);
    fParameters.Finalize();
    for (const auto& entry : fPlanes) {
      const auto& sensors = entry.second.sensors;
      const bool fixed = fParameters.IsFixed(sensors.front(), alignment::DOF::Tn);
      for (const auto& sensor : sensors)
        if (fParameters.IsFixed(sensor, alignment::DOF::Tn) != fixed)
          throw std::runtime_error(
            "BeamProfileAlign: a combined plane cannot mix fixed and free Tn sensors");
    }
    std::cout << "BeamProfileAlign: prototype uses Kalman topology and measurement-count "
                 "selection, but not Kalman track chi2 or innovation-pull cuts\n";
    fInitialized = true;
  }

  void BeamProfileAlign::analyze(const art::Event& event)
  {
    if (!fInitialized) initialize();
    art::Handle<std::vector<rb::LineSegment>> lines;
    art::Handle<std::vector<rb::TrackSegment>> tracks;
    event.getByLabel(fLineLabel, lines);
    event.getByLabel(fTrackLabel, tracks);
    if (!lines.isValid() || !tracks.isValid())
      throw std::runtime_error("BeamProfileAlign: missing line or track segments");
    int regions[3]{};
    for (const auto& track : *tracks)
      if (track.region >= 0 && track.region < 3) ++regions[track.region];
    if (regions[0] != 1 || regions[1] < 1 || regions[1] > 5 ||
        regions[2] < 1 || regions[2] > 5) return;
    size_t nMeasurements = 0;
    for (const auto& line : *lines)
      if (line.Sigma() > 0. && (fIncludeUpstream || line.X0().Z() > fTargetZ))
        ++nMeasurements;
    if (nMeasurements < fMinMeasurements) return;
    for (const auto& line : *lines) {
      if (!(line.Sigma() > 0.)) continue;
      if (!fIncludeUpstream && line.X0().Z() <= fTargetZ) continue;
      auto it = fPlanes.find({line.SSDStation(), line.SSDPlane()});
      if (it == fPlanes.end())
        throw std::runtime_error("BeamProfileAlign: line belongs to unknown plane");
      auto& profile = it->second;
      const alignment::SensorKey sensor{line.SSDStation(), line.SSDPlane(), line.SSDSensor()};
      const auto geometry = profile.sensorGeometry.find(sensor);
      if (geometry == profile.sensorGeometry.end())
        throw std::runtime_error("BeamProfileAlign: line belongs to unknown sensor");
      const double value = geometry->second.u * line.X0().X() +
                           geometry->second.v * line.X0().Y();
      if (!std::isfinite(value))
        throw std::runtime_error("BeamProfileAlign: non-finite line coordinate");
      profile.histogram->Fill(value);
      ++profile.count;
      ++profile.sensorCounts[sensor];
      profile.sum += value;
      profile.sum2 += value * value;
    }
  }

  void BeamProfileAlign::endJob()
  {
    if (!fInitialized)
      throw std::runtime_error("BeamProfileAlign: no events processed");
    std::vector<alignment::ProfilePoint> references;
    for (const auto& entry : fPlanes) {
      const auto& plane = entry.second;
      if (!fIncludeUpstream && plane.z <= fTargetZ) continue;
      const bool fixed = std::all_of(plane.sensors.begin(), plane.sensors.end(),
        [this](const alignment::SensorKey& key) {
          return fParameters.IsFixed(key, alignment::DOF::Tn);
        });
      if (!fixed || plane.count < fMinEntries) continue;
      const double mean = plane.sum / plane.count;
      const double variance = std::max(0., plane.sum2 / plane.count - mean * mean);
      const double error = std::max(1.e-4, std::sqrt(variance / plane.count));
      double weightedZ = 0.;
      alignment::ProfilePoint reference{plane.z, plane.u, plane.v, mean, error};
      for (const auto& sensor : plane.sensorCounts) {
        auto component = plane.sensorGeometry.at(sensor.first);
        component.weight = sensor.second;
        weightedZ += component.weight * component.z;
        reference.components.push_back(component);
      }
      reference.z = weightedZ / plane.count;
      references.push_back(reference);
    }
    if (references.size() < 4)
      throw std::runtime_error("BeamProfileAlign: insufficient populated fixed reference planes");
    const auto minmax = std::minmax_element(references.begin(), references.end(),
      [](const alignment::ProfilePoint& a, const alignment::ProfilePoint& b) {
        return a.z < b.z;
      });
    const double z0 = minmax.first->z;
    const double span = minmax.second->z - z0;
    if (!(span > 0.))
      throw std::runtime_error("BeamProfileAlign: reference planes have no z separation");
    const auto project = [this, z0, span](const alignment::BeamParameters& par,
                                          const alignment::ProfilePoint& point) {
      KStateVec state;
      state[0] = par[0]; state[1] = par[1];
      state[2] = par[2] / span; state[3] = par[3] / span;
      state[4] = fCharge / fMomentum;
      const auto propagated = fTracker.PropagateState(state, z0, point.z);
      return point.u * propagated[0] + point.v * propagated[1];
    };
    const auto fit = alignment::FitBeamProfile(references, project);
    art::ServiceHandle<emph::AlignService> service;
    auto* current = service->GetAlign();
    if ((!fBaselineOutput.empty() || !fOutput.empty()) && current->IsDisabled())
      throw std::runtime_error(
        "BeamProfileAlign: AlignService must be enabled to write alignment constants");
    emph::Align output;
    emph::Align baseline;
    std::ofstream proposals;
    if (!fProposalOutput.empty()) {
      proposals.open(fProposalOutput);
      if (!proposals)
        throw std::runtime_error("BeamProfileAlign: cannot open " + fProposalOutput);
      proposals << std::setprecision(17)
                << "# field_offset_x " << fKalman.get<double>("FieldOffsetX", 0.) << "\n"
                << "# field_offset_y " << fKalman.get<double>("FieldOffsetY", 0.) << "\n"
                << "# station plane sensor status Tn_mm dx_mm dy_mm\n";
    }
    for (const auto& entry : fPlanes) {
      const auto& key = entry.first;
      const auto& plane = entry.second;
      const bool included = fIncludeUpstream || plane.z > fTargetZ;
      if (included && plane.count < fMinEntries)
        throw std::runtime_error("BeamProfileAlign: insufficient entries for plane " +
                                 std::to_string(key.first) + ":" + std::to_string(key.second));
      const double mean = included ? plane.sum / plane.count : 0.;
      alignment::ProfilePoint point{plane.z, plane.u, plane.v, mean, 1.};
      for (const auto& sensor : plane.sensorCounts) {
        auto component = plane.sensorGeometry.at(sensor.first);
        component.weight = sensor.second;
        point.components.push_back(component);
      }
      const double expected = included ? alignment::PredictBeamProfile(fit, point, project) : 0.;
      const double correction = included ? expected - mean : 0.;
      if (included)
        std::cout << "BeamProfileAlign: " << key.first << ":" << key.second
                  << " z " << plane.z << " count " << plane.count << " mean " << mean
                  << " predicted " << expected
                  << " correction " << correction << " mm\n";
      for (const auto& sensor : plane.sensors) {
        const auto* old = current->SSDMatrix(sensor.station, sensor.plane, sensor.sensor);
        auto* result = output.SSDMatrix(sensor.station, sensor.plane, sensor.sensor);
        auto* base = baseline.SSDMatrix(sensor.station, sensor.plane, sensor.sensor);
        const double* t = old->GetTranslation();
        const bool fixed = fParameters.IsFixed(sensor, alignment::DOF::Tn);
        const double shift = fixed ? 0. : correction;
        const auto& normal = plane.sensorGeometry.at(sensor);
        base->SetTranslation(t[0], t[1], t[2]);
        result->SetTranslation(t[0] + shift * normal.u, t[1] + shift * normal.v, t[2]);
        TGeoRotation rotation;
        rotation.SetMatrix(old->GetRotationMatrix());
        base->SetRotation(rotation);
        result->SetRotation(rotation);
        if (proposals.is_open())
          proposals << sensor.station << " " << sensor.plane << " " << sensor.sensor
                    << " " << (!included ? "excluded" : fixed ? "fixed" : "free")
                    << " " << shift << " " << shift * normal.u << " "
                    << shift * normal.v << "\n";
      }
    }
    if (proposals.is_open()) {
      proposals.close();
      if (!proposals)
        throw std::runtime_error("BeamProfileAlign: cannot write " + fProposalOutput);
    }
    if (!fBaselineOutput.empty() && !baseline.WriteSSDConsts(fBaselineOutput))
      throw std::runtime_error("BeamProfileAlign: cannot write " + fBaselineOutput);
    if (!fOutput.empty()) {
      std::cerr << "BeamProfileAlign: WARNING: prototype constants require null-test "
                   "validation before use\n";
      if (!output.WriteSSDConsts(fOutput))
        throw std::runtime_error("BeamProfileAlign: cannot write " + fOutput);
    }
  }
}

DEFINE_ART_MODULE(emph::BeamProfileAlign)

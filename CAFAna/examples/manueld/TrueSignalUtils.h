// ============================================================================
// TrueSignalUtils.h
//
// MC-truth ARICH signal definition shared by TrueSignalDefinition.C and
// caf_signalinfo.C. See TrueSignalDefinition.C for the full description of the
// categories and of the CAF truth quirks this works around.
//
//   tsd::TruthSig s = tsd::Classify(rec->truth.beam, arichX0, arichY0, hasCrossFlag);
//
// Needs the StandardRecord dictionary (trajectories are vector<TLorentzVector>).
// ============================================================================
#ifndef TRUESIGNALUTILS_H
#define TRUESIGNALUTILS_H

#include "StandardRecord/StandardRecord.h"
#include "TLorentzVector.h"

#include <cmath>
#include <string>

namespace tsd {

// ---------------------------------------------------------------- GEO (mm) --
// beamline z from ConstBase/Geometry/phase1c_Graphite.gdml (2026-12-11)
const double kZTargetUS  = 370.5;    // target_pos 380.5 -/+ target_depth/2 (20)
const double kZTargetDS  = 390.5;
const double kZArichBox  = 1862.82;  // arich_shift (box US face)
const double kZAeroUS    = 1905.82;  // arich_shift + aerogel_shift (43.0)
const double kZAeroDS    = 1945.12;  // + aerogel_thick0 18.9 + aerogel_thick1 20.4
const double kZArichEnd  = 2142.82;  // arich_shift + arich_thick (280)
const double kAeroHalf   = 46.5;     // aerogel_size 93 / 2

enum Region { kRegNone = 0, kUpstream, kTarget, kSpectro, kArichPre, kRadiator,
              kArichPost, kDownstream, kNRegion };
const char* kRegionName[kNRegion] = {"none", "upstream", "target", "spectrometer",
                                     "ARICH box pre-radiator", "radiator",
                                     "ARICH box post-radiator", "downstream"};

enum Category { kSignal = 0, kIntUpstream, kIntTarget, kIntSpectro, kIntRadiator,
                kDecay, kOutOfAcc, kLost, kNCat };
const char* kCatName[kNCat] = {"SIGNAL", "INT_UPSTREAM", "INT_TARGET", "INT_SPECTRO",
                               "INT_RADIATOR", "DECAY", "OUT_OF_ACC", "LOST"};
const int   kCatColor[kNCat] = {kGreen + 2, kGray + 1, kRed + 1, kOrange + 7,
                                kMagenta + 1, kCyan + 2, kBlue - 7, kBlack};

enum Species { kPi = 0, kK, kP, kE, kMu, kOther, kNSpec };
const char* kSpecName[kNSpec] = {"pi", "K", "p", "e", "mu", "other"};
const int   kSpecColor[kNSpec] = {kBlue + 1, kGreen + 2, kRed + 1, kOrange + 7, kMagenta + 1, kGray + 2};

inline int SpeciesOf(int pdg)
{
  switch (std::abs(pdg)) {
    case 211:  return kPi;
    case 321:  return kK;
    case 2212: return kP;
    case 11:   return kE;
    case 13:   return kMu;
    default:   return kOther;
  }
}

inline Region RegionOf(double z)
{
  if (z <  kZTargetUS) return kUpstream;
  if (z <= kZTargetDS) return kTarget;
  if (z <  kZArichBox) return kSpectro;
  if (z <  kZAeroUS)   return kArichPre;
  if (z <= kZAeroDS)   return kRadiator;
  if (z <= kZArichEnd) return kArichPost;
  return kDownstream;
}

inline bool IsInelastic(const std::string& p)
{
  return p.find("Inelastic") != std::string::npos ||
         p.find("CaptureAtRest") != std::string::npos ||
         p == "nCapture";
}
inline bool IsDecay(const std::string& p)   { return p.find("Decay") != std::string::npos; }
inline bool IsElastic(const std::string& p) { return p.find("Elastic") != std::string::npos &&
                                                     p.find("Inelastic") == std::string::npos; }

inline bool IsChargedLong(int pdg)
{
  switch (std::abs(pdg)) { case 11: case 13: case 211: case 321: case 2212: return true; }
  return false;
}

// Momentum of the generator point. Point 0 is stored in MeV, the rest in GeV.
inline double BeamP0(const caf::SRTrajectory& tr)
{
  if (tr.size() == 0) return -1;
  double p0 = tr.Momentum(0).P();
  if (tr.size() > 1) {
    double p1 = tr.Momentum(1).P();
    if (p1 > 0 && p0 / p1 > 100.) p0 /= 1000.;
  }
  return p0;
}

// Linear interpolation of the trajectory at plane z = zc (first crossing).
// Returns false if the stored trajectory never reaches zc.
inline bool CrossPlane(const caf::SRTrajectory& tr, double zc,
                       double& x, double& y, double& p, double& tx, double& ty)
{
  for (size_t k = 1; k < tr.size(); ++k) {
    double z0 = tr.Z(k - 1), z1 = tr.Z(k);
    if (z0 <= zc && z1 >= zc && z1 > z0) {
      double f = (zc - z0) / (z1 - z0);
      x = tr.X(k - 1) + f * (tr.X(k) - tr.X(k - 1));
      y = tr.Y(k - 1) + f * (tr.Y(k) - tr.Y(k - 1));
      const TLorentzVector& m = tr.Momentum(k);   // k >= 1, so already in GeV
      p  = m.P();
      tx = (m.Pz() != 0) ? m.Px() / m.Pz() : 0;
      ty = (m.Pz() != 0) ? m.Py() / m.Pz() : 0;
      return true;
    }
  }
  return false;
}

// Everything the truth signal definition knows about one beam particle.
struct TruthSig {
  int    pdg = 0, species = kOther, category = kLost, isSignal = 0;
  double p0 = -1, zTrajEnd = -1e9;
  int    reachAeroZ = 0, inAeroXY = 0, g4Crossed = -1;
  int    aeroFromFlag = 0;            // crossing taken from G4 fcrossedArich (trajectory truncated)
  double pAero = -1, xAero = -999, yAero = -999, txAero = 0, tyAero = 0;
  int    intType = 0;                 // 0 none, 1 inelastic, 2 decay
  double intZ = -1e9, intX = -1e9, intY = -1e9;
  int    intRegion = kRegNone;
  std::string intProc;
  int    elastic = 0; double elasticZ = -1e9;
  int    nDau = 0, nDauInel = 0, nDauChargedAero = 0, nDauG4Crossed = -1;
  bool   intBeforeAero = false;
};

inline bool InTile(double x, double y, double x0, double y0)
{
  return std::fabs(x - x0) <= kAeroHalf && std::fabs(y - y0) <= kAeroHalf;
}

// The signal definition. hasCrossFlag: the CAF has SRParticle::fcrossedArich.
inline TruthSig Classify(const caf::SRTrueParticle& b, double arichX0, double arichY0,
                         bool hasCrossFlag)
{
  TruthSig s;
  const caf::SRTrajectory& tr = b.ftrajectory;
  s.pdg      = b.fpdgCode;
  s.species  = SpeciesOf(s.pdg);
  s.p0       = BeamP0(tr);
  s.zTrajEnd = tr.size() ? tr.Z(tr.size() - 1) : -1e9;
  s.g4Crossed = hasCrossFlag ? (int)b.fcrossedArich : -1;

  // --- interaction vertex from daughters (fendprocess is empty in the CAFs)
  s.nDau = b.daughters.size();
  for (const auto& d : b.daughters) {
    if (d.ftrajectory.size() == 0) continue;
    const double z0 = d.ftrajectory.Z(0);
    const int    t  = IsInelastic(d.fprocess) ? 1 : (IsDecay(d.fprocess) ? 2 : 0);
    if (t) {
      ++s.nDauInel;
      if (s.intType == 0 || z0 < s.intZ) {
        s.intType = t; s.intZ = z0; s.intProc = d.fprocess;
        s.intX = d.ftrajectory.X(0); s.intY = d.ftrajectory.Y(0);
      }
    } else if (IsElastic(d.fprocess)) {
      if (!s.elastic || z0 < s.elasticZ) { s.elastic = 1; s.elasticZ = z0; }
    }
  }
  if (s.intType) s.intRegion = RegionOf(s.intZ);

  // --- radiator crossing (only meaningful if not interacted before it)
  s.intBeforeAero = s.intType && s.intZ < kZAeroUS;
  if (!s.intBeforeAero &&
      CrossPlane(tr, kZAeroUS, s.xAero, s.yAero, s.pAero, s.txAero, s.tyAero)) {
    s.reachAeroZ = 1;
    s.inAeroXY   = InTile(s.xAero, s.yAero, arichX0, arichY0);
  }
  // Stored trajectory stops before the aerogel (seen for pions in mc7_ref_noise:
  // trajectories end at z < 500 mm) but G4 says the particle entered a radiator
  // volume: trust G4. x, y, p at the aerogel stay unknown (-999 / -1).
  // CAVEAT (2026-12-11): in mc7_ref_noise fcrossedArich is 1 for EVERY beam
  // particle (target interactions included) and 0 for every daughter, so here
  // it only says "no interaction seen, trajectory truncated -> assume crossed".
  if (!s.intBeforeAero && !s.reachAeroZ && s.g4Crossed == 1) {
    s.reachAeroZ = 1; s.inAeroXY = 1; s.aeroFromFlag = 1;
  }

  // --- category
  const bool intBeforeAeroExit = s.intType && s.intZ <= kZAeroDS;
  if (intBeforeAeroExit && s.intType == 2) s.category = kDecay;
  else if (intBeforeAeroExit) {
    switch (s.intRegion) {
      case kUpstream: s.category = kIntUpstream; break;
      case kTarget:   s.category = kIntTarget;   break;
      case kRadiator: s.category = kIntRadiator; break;
      default:        s.category = kIntSpectro;  break;   // spectrometer + ARICH pre-radiator
    }
    // an inelastic inside the radiator is only "radiator" if the beam really
    // entered the tile; otherwise it hit something else at that z
    if (s.category == kIntRadiator) {
      double x, y, p, tx, ty;
      if (CrossPlane(tr, kZAeroUS, x, y, p, tx, ty)) {
        s.xAero = x; s.yAero = y; s.pAero = p; s.txAero = tx; s.tyAero = ty; s.reachAeroZ = 1;
        s.inAeroXY = InTile(x, y, arichX0, arichY0);
        if (!s.inAeroXY) s.category = kOutOfAcc;
      }
    }
  }
  else if (!s.reachAeroZ) s.category = kLost;
  else if (!s.inAeroXY)   s.category = kOutOfAcc;
  else                    s.category = kSignal;
  s.isSignal = (s.category == kSignal);

  // --- daughters reaching the radiator (for upstream interactions)
  s.nDauG4Crossed = hasCrossFlag ? 0 : -1;
  if (s.intBeforeAero) {
    for (const auto& d : b.daughters) {
      if (hasCrossFlag && d.fcrossedArich) ++s.nDauG4Crossed;
      if (!IsChargedLong(d.fpdgCode)) continue;
      double x, y, p, tx, ty;
      if (CrossPlane(d.ftrajectory, kZAeroUS, x, y, p, tx, ty) && InTile(x, y, arichX0, arichY0))
        ++s.nDauChargedAero;
    }
  }
  return s;
}

// The CAF carries the G4 fcrossedArich flag (user's emphaticsoft addition).
inline bool HasCrossFlag(TTree* t)
{
  return t->GetBranch("rec.truth.beam.fcrossedArich") != nullptr ||
         t->GetBranch("truth.beam.fcrossedArich") != nullptr;
}

} // namespace tsd

#endif

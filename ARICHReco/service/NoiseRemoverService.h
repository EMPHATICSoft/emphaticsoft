///////////////////////////////////////////////////////////////////////////
/// \brief  ringNN as an art service: per-hit ring classification + ring fit
///         (xc, yc, R) for one ARICH event, from the TorchScript trace
///         exported by EMPATHIC_TORCH_ML (ring_clf.pt).
///
/// Usage, from any module:
///     art::ServiceHandle<emph::NoiseRemoverService> nn;
///     emph::NoiseRemoverResult r = nn->Classify(cluster, track);   // track may be nullptr
///     if (r.valid) { r.xc, r.yc, r.R; r.pring[i] for hit (r.x[i], r.y[i]) }
///
/// The input features reproduce Loader_torch.hit_features (8 features):
///   0,1  x/50, y/50            hit pixel centre (ArichUtils::EchanToXY), mm
///   2    dark rate             residual-map "floor"[HiLo, DCh], clipped to [0, 0.95]
///   3    n_neigh / 4           other hits within 9 mm
///   4-6  dx/50, dy/50, r/50    hit - track crossing on the mPMT plane (0 if no track)
///   7    track used            1 / 0
/// The crossing uses GetDataML's formula: posARICH + (zPMT - z) p/pz - AerogelUS pos.
/// The model must be trained with the same residual map (checkpoint meta "residual_map")
/// and without the time feature.
//////////////////////////////////////////////////////////////////////////

#ifndef RINGNNSERVICE_H
#define RINGNNSERVICE_H

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "art/Framework/Services/Registry/ServiceDeclarationMacros.h"

namespace art   { class ActivityRegistry; class Run; }
namespace fhicl { class ParameterSet; }
namespace rb    { class ARICHCluster; class Track; }
namespace tml   { class NeuralNet; }
namespace arichreco { class ARICH_UTILS; }

namespace emph
{
  struct NoiseRemoverResult {
    bool  valid     = false;   // finite ring and wsum > MinWsum
    float xc = 0.f, yc = 0.f, R = 0.f;   // ring centre and radius, mm (EchanToXY frame)
    float wsum      = 0.f;     // sum of ring probabilities the model fitted with
    bool  usedTrack = false;   // a track crossing was given to the model
    float trkX = 0.f, trkY = 0.f;        // that crossing (incl. TrackShiftX/Y), mm
    int   nOverflow = 0;       // hits dropped beyond MaxHits
    std::vector<float> x, y;   // the hits the model saw, mm
    std::vector<float> pring;  // p(ring) per hit, same order as x, y
    std::vector<std::pair<int,int>> digits;   // their (board, channel)
  };

  class NoiseRemoverService
  {
  public:
    NoiseRemoverService(const fhicl::ParameterSet& pset, art::ActivityRegistry& reg);
    ~NoiseRemoverService();

    void preBeginRun(const art::Run& run);

    // All digits of the cluster; trk = nullptr runs without a track.
    NoiseRemoverResult Classify(const rb::ARICHCluster& cl, const rb::Track* trk = nullptr) const;
    NoiseRemoverResult ClassifyDig(const std::vector<std::pair<int,int>>& digits, const rb::Track* trk = nullptr) const;

    // Lowest level: hits already in mm with their dark-rate feature; cross = {x, y} or nullptr.
    NoiseRemoverResult ClassifyXY(const std::vector<float>& x, const std::vector<float>& y,
                            const std::vector<float>& dark, const double* cross) const;

    // Track crossing on the mPMT plane in the hit frame (TrackShiftX/Y included);
    // false if the track has no usable ARICH position/momentum.
    bool TrackCrossing(const rb::Track& trk, double& x, double& y) const;

    // Dark-rate feature for one channel (0 if no map).
    float DarkRate(int hilo, int dch) const;

    unsigned int MaxHits() const { return fMaxHits; }

  private:
    std::string Resolve(const std::string& name) const;
    void LoadDarkMap(const std::string& path);

    std::string  fModelFile;
    std::string  fDarkMapFile;
    std::string  fDarkMapHist;
    unsigned int fMaxHits;
    double       fMinWsum;
    double       fTrackShiftX, fTrackShiftY;

    std::unique_ptr<tml::NeuralNet>         fModel;
    std::unique_ptr<arichreco::ARICH_UTILS> fUtils;
    std::vector<float> fDark;          // [9 * 64], HiLo-major

    double fdxArich = 0., fdyArich = 0., fZPMT = 0.;
  };
}

DECLARE_ART_SERVICE(emph::NoiseRemoverService, SHARED)

#endif

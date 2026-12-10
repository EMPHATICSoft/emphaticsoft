///////////////////////////////////////////////////////////////////////////
/// \brief  ringNN art service, see NoiseRemoverService.h
//////////////////////////////////////////////////////////////////////////

#include "ARICHReco/service/NoiseRemoverService.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "TFile.h"
#include "TH2.h"

#include "art/Framework/Principal/Run.h"
#include "art/Framework/Services/Registry/ActivityRegistry.h"
#include "art/Framework/Services/Registry/ServiceHandle.h"
#include "cetlib/filesystem.h"
#include "cetlib/search_path.h"
#include "cetlib_except/exception.h"
#include "fhiclcpp/ParameterSet.h"
#include "messagefacility/MessageLogger/MessageLogger.h"

#include "ARICHRecoUtils/ArichUtils.h"
#include "ChannelMap/service/ChannelMapService.h"
#include "Geometry/service/GeometryService.h"
#include "RecoBase/ARICHCluster.h"
#include "RecoBase/Track.h"
#include "TorchML/NeuralNet.h"

namespace
{
  // must match EMPATHIC_TORCH_ML/Loader_torch.py
  constexpr float kXYScale  = 50.f;   // XY_SCALE
  constexpr float kNeighMM  = 9.f;    // NEIGH_MM
  constexpr int   kNFeat    = 8;      // use_time = False
  constexpr float kDarkClip = 0.95f;  // ResidualInjector: floor clipped to [0, 0.95]
}

namespace emph
{
  //------------------------------------------------------------
  NoiseRemoverService::NoiseRemoverService(const fhicl::ParameterSet& pset, art::ActivityRegistry& reg)
    : fModelFile  (pset.get<std::string>("ModelFile")),
      fDarkMapFile(pset.get<std::string>("DarkMapFile", "")),
      fDarkMapHist(pset.get<std::string>("DarkMapHist", "floor")),
      fMaxHits    (pset.get<unsigned int>("MaxHits", 128)),
      fMinWsum    (pset.get<double>("MinWsum", 2.0)),
      fTrackShiftX(pset.get<double>("TrackShiftX", 0.)),
      fTrackShiftY(pset.get<double>("TrackShiftY", 0.)),
      fDark(9 * 64, 0.f)
  {
    // constructed first, so the geometry is updated before our preBeginRun
    art::ServiceHandle<emph::geo::GeometryService> geo;
    (void)geo;

    const std::string model = Resolve(fModelFile);
    if (model.empty())
      throw cet::exception("NoiseRemoverService") << "model file '" << fModelFile << "' not found";

    fModel = std::make_unique<tml::NeuralNet>();
    fModel->loadModel(model);

    if (fDarkMapFile.empty()) {
      mf::LogWarning("NoiseRemoverService") << "no DarkMapFile: dark-rate feature set to 0, "
                                      << "which the model was not trained with";
    } else {
      const std::string dark = Resolve(fDarkMapFile);
      if (dark.empty())
        throw cet::exception("NoiseRemoverService") << "dark map '" << fDarkMapFile << "' not found";
      LoadDarkMap(dark);
    }
    fUtils = std::make_unique<arichreco::ARICH_UTILS>();

    mf::LogInfo("NoiseRemoverService") << "model " << model << ", MaxHits " << fMaxHits
                                 << ", MinWsum " << fMinWsum << ", track shift ("
                                 << fTrackShiftX << ", " << fTrackShiftY << ") mm";
    reg.sPreBeginRun.watch(this, &NoiseRemoverService::preBeginRun);
  }

  NoiseRemoverService::~NoiseRemoverService() = default;

  //------------------------------------------------------------
  // absolute/existing path, then FW_SEARCH_PATH, then $CETPKG_SOURCE/<name>
  std::string NoiseRemoverService::Resolve(const std::string& name) const
  {
    if (cet::file_exists(name)) return name;
    std::string found;
    try {
      cet::search_path sp("FW_SEARCH_PATH");
      if (sp.find_file(name, found)) return found;
    } catch (...) {}
    if (const char* src = std::getenv("CETPKG_SOURCE")) {
      const std::string p = std::string(src) + "/" + name;
      if (cet::file_exists(p)) return p;
    }
    return "";
  }

  void NoiseRemoverService::LoadDarkMap(const std::string& path)
  {
    std::unique_ptr<TFile> f(TFile::Open(path.c_str(), "READ"));
    if (!f || f->IsZombie())
      throw cet::exception("NoiseRemoverService") << "cannot open dark map " << path;
    auto* h = dynamic_cast<TH2*>(f->Get(fDarkMapHist.c_str()));
    if (!h)
      throw cet::exception("NoiseRemoverService") << path << " has no TH2 '" << fDarkMapHist << "'";
    if (h->GetNbinsX() < 9 || h->GetNbinsY() < 64)
      throw cet::exception("NoiseRemoverService") << fDarkMapHist << " is not a [HiLo 9, DCh 64] map";
    double sum = 0.;
    for (int hl = 0; hl < 9; ++hl)
      for (int ch = 0; ch < 64; ++ch) {
        const float v = std::clamp((float)h->GetBinContent(hl + 1, ch + 1), 0.f, kDarkClip);
        fDark[hl * 64 + ch] = v;
        sum += v;
      }
    mf::LogInfo("NoiseRemoverService") << "dark-rate feature from " << path << ":" << fDarkMapHist
                                 << ", " << sum << " hits/event summed";
  }

  float NoiseRemoverService::DarkRate(int hilo, int dch) const
  {
    if (hilo < 0 || hilo > 8 || dch < 0 || dch > 63) return 0.f;
    return fDark[hilo * 64 + dch];
  }

  //------------------------------------------------------------
  void NoiseRemoverService::preBeginRun(const art::Run&)
  {
    art::ServiceHandle<emph::geo::GeometryService> geo;
    fdxArich = geo->Geo()->GetAerogelUS()->Pos()[0];
    fdyArich = geo->Geo()->GetAerogelUS()->Pos()[1];
    fZPMT    = geo->Geo()->GetmPMTPlanePos()[2];
  }

  bool NoiseRemoverService::TrackCrossing(const rb::Track& trk, double& x, double& y) const
  {
    const double pz = trk.momARICH.Z();
    if (!(std::isfinite(pz) && pz != 0.)) return false;
    x = trk.posARICH.X() + (fZPMT - trk.posARICH.Z()) * trk.momARICH.X() / pz - fdxArich + fTrackShiftX;
    y = trk.posARICH.Y() + (fZPMT - trk.posARICH.Z()) * trk.momARICH.Y() / pz - fdyArich + fTrackShiftY;
    return std::isfinite(x) && std::isfinite(y);
  }

  //------------------------------------------------------------
  NoiseRemoverResult NoiseRemoverService::Classify(const rb::ARICHCluster& cl, const rb::Track* trk) const
  {
    return ClassifyDig(cl.Digits(), trk);
  }

  NoiseRemoverResult NoiseRemoverService::ClassifyDig(const std::vector<std::pair<int,int>>& digits,
                                       const rb::Track* trk) const
  {
    art::ServiceHandle<emph::cmap::ChannelMapService> cmap;
    std::vector<float> x, y, dark;
    std::vector<std::pair<int,int>> used;
    int overflow = 0;
    for (const auto& d : digits) {
      double hx, hy;
      if (!fUtils->EchanToXY(d, hx, hy)) continue;          // unmapped, same as GetDataML
      if (x.size() >= fMaxHits) { ++overflow; continue; }   // training capped events at MaxHits
      emph::cmap::EChannel ec(emph::cmap::TRB3, d.first, d.second);
      emph::cmap::DChannel dc = cmap->DetChan(ec);          // HiLo()/Channel() are non-const
      x.push_back((float)hx);
      y.push_back((float)hy);
      dark.push_back(DarkRate(dc.HiLo(), dc.Channel()));
      used.push_back(d);
    }
    double c[2];
    const bool have = trk && TrackCrossing(*trk, c[0], c[1]);
    NoiseRemoverResult r = ClassifyXY(x, y, dark, have ? c : nullptr);
    r.digits = std::move(used);
    r.nOverflow = overflow;
    return r;
  }

  NoiseRemoverResult NoiseRemoverService::ClassifyXY(const std::vector<float>& x, const std::vector<float>& y,
                                         const std::vector<float>& dark, const double* cross) const
  {
    NoiseRemoverResult r;
    r.x = x; r.y = y;
    const int n = (int)x.size();
    r.pring.assign(n, 0.f);
    if (n == 0 || y.size() != x.size() || dark.size() != x.size()) return r;

    at::Tensor feats = at::zeros({1, n, kNFeat}, at::kFloat);
    auto F = feats.accessor<float, 3>();
    for (int i = 0; i < n; ++i) {
      F[0][i][0] = x[i] / kXYScale;
      F[0][i][1] = y[i] / kXYScale;
      F[0][i][2] = dark[i];
      int nn = 0;
      for (int j = 0; j < n; ++j)
        if (j != i && std::hypot(x[i] - x[j], y[i] - y[j]) < kNeighMM) ++nn;
      F[0][i][3] = nn / 4.f;
      if (cross) {
        const float dx = x[i] - (float)cross[0], dy = y[i] - (float)cross[1];
        F[0][i][4] = dx / kXYScale;
        F[0][i][5] = dy / kXYScale;
        F[0][i][6] = std::hypot(dx, dy) / kXYScale;
        F[0][i][7] = 1.f;
      }
    }
    at::Tensor mask = at::ones({1, n}, at::kBool);
    if (cross) { r.usedTrack = true; r.trkX = (float)cross[0]; r.trkY = (float)cross[1]; }
    const std::vector<at::Tensor> out = fModel->multipredict({feats, mask});
    if (out.size() < 3)
      throw cet::exception("NoiseRemoverService") << "model returned " << out.size()
                                            << " outputs, expected (logits, ring, wsum)";
    const at::Tensor p    = at::sigmoid(out[0].to(at::kCPU).to(at::kFloat)).reshape({-1});
    const at::Tensor ring = out[1].to(at::kCPU).to(at::kFloat).reshape({-1});
    for (int i = 0; i < n; ++i) r.pring[i] = p[i].item<float>();
    r.xc   = ring[0].item<float>();
    r.yc   = ring[1].item<float>();
    r.R    = ring[2].item<float>();
    r.wsum = out[2].to(at::kCPU).to(at::kFloat).reshape({-1})[0].item<float>();
    r.valid = std::isfinite(r.xc) && std::isfinite(r.yc) && std::isfinite(r.R) && r.R > 0.f
              && r.wsum > fMinWsum;
    return r;
  }
}

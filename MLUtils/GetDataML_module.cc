////////////////////////////////////////////////////////////////////////
/// \brief   Analyzer module that dumps ARICH event displays, momenta and
///          pdg codes into a torch tensor file that python can read back
///          directly with torch.load()
/// \author  $Author: mdallolio $
///
/// Output (one pickled dict of tensors, N = number of saved events):
///
///   images  [N, H, W]  event display, bin content = intensity
///   momenta [N, 3]     px, py, pz of the sim track crossing the aerogels
///   pos     [N, 3]     x, y, z  of the same track
///   pdg     [N]        pdg code of the same track           (int64)
///   evtid   [N, 3]     run, subrun, event                   (int64)
///
/// Per-hit arrays for the hit-level (signal vs noise) classifier. Same hits as
/// `images`, but unbinned: exact pixel-centre mm instead of a 26x26 frame whose
/// rows/cols 8 and 17 are structurally empty (the mPMT gaps), and one row per
/// hit instead of one per pixel, so multi-hit channels survive. Padded to
/// MaxHits; only the first nhit entries of each row are real.
///
///   hit_x    [N, MaxHits]  f32  pixel centre x, mm, mPMT-plane frame
///   hit_y    [N, MaxHits]  f32  pixel centre y, mm, same frame as `pos`
///   hit_t    [N, MaxHits]  f32  leading-edge time, ns, rel. to FPGA reference
///   hit_board[N, MaxHits]  i16  TRB3 board      (-1 in the padding)
///   hit_chan [N, MaxHits]  i16  TRB3 channel    (-1 in the padding)
///   hit_noise[N, MaxHits]  u8   1 = injected noise. ALWAYS 0 for now: the
///                               digitizer knows (MakeDigit's isNoise) but does
///                               not persist it, so labels come from python-side
///                               injection until that is wired through. The key
///                               is written anyway so the schema is final.
///   nhit     [N]           i64  real hits in the row
///   cross    [N, 3]        f32  TRUE crossed anode: pixel-centre x, y (mm, same frame
///                               as hit_x/hit_y) + 1 if found. Same rule as ARICHDigitizer's
///                               residual map: the first wavelength==0 sim::ARICHHit (a
///                               charged non-electron entering an anode) before 1 us. NaN, NaN,
///                               0 when no anode was crossed (track in a gap / off the plane).
///                               Ringnn's loader injects the residual map relative to it.
///   track_valid [N]        u8   0 = no usable reco track; momenta/pos/radii
///                               are NaN for that event, by design
///
/// python:
///   d  = torch.load("arich_ml.pt")        # weights_only=False on torch>=2.6
///   ds = torch.utils.data.TensorDataset(d["images"].unsqueeze(1).float(),
///                                       d["momenta"], d["pdg"])
////////////////////////////////////////////////////////////////////////

// C/C++ includes
#include <cmath>
#include <iostream>
#include <fstream>
#include <string>
#include <thread>
#include <vector>
#include "stdlib.h"
#include <map>
#include <numeric> 
#include <limits>
// ROOT includes
#include "TFile.h"
#include "TH1F.h"
#include "TH2D.h"
#include "TVector3.h"
#include "TTree.h"


// Framework includes
#include "art/Framework/Core/EDAnalyzer.h" 

#include "art/Framework/Core/ModuleMacros.h"
#include "art/Framework/Principal/Event.h"
#include "art/Framework/Principal/Run.h"
#include "art/Framework/Principal/Handle.h"
#include "art_root_io/TFileService.h"
#include "art/Framework/Services/Registry/ServiceHandle.h"
#include "canvas/Persistency/Common/Ptr.h"
#include "canvas/Persistency/Common/PtrVector.h"
#include "cetlib_except/exception.h"
#include "messagefacility/MessageLogger/MessageLogger.h"
#include "Geometry/service/GeometryService.h"
#include "DetGeoMap/service/DetGeoMapService.h"

// EMPHATICSoft includes
#include "ChannelMap/service/ChannelMapService.h"
#include "Geometry/service/GeometryService.h"
#include "RawData/TRB3RawDigit.h"
#include "Simulation/Track.h"
#include "Simulation/ARICHHit.h"
#include "RecoBase/Track.h"
#include "RecoBase/ARICHCluster.h"

// ARICHRECO
#include "ARICHRecoUtils/ArichUtils.h"

//TORCH
#include <torch/torch.h>

const float mproton = 0.93827;
const float mpion = 0.13957;
const float mkaon = 0.49368;

namespace torch {
  namespace jit {
    TORCH_API std::vector<char> pickle_save(const c10::IValue& ivalue);    }
}


namespace emph {  

  class GetDataML : public art::EDAnalyzer {
  public:
    explicit GetDataML(fhicl::ParameterSet const& pset); // Required! explicit tag tells the compiler this is not a copy constructor
    ~GetDataML();

    void beginRun(art::Run const& run); 
    // Optional, read/write access to event
    void analyze(const art::Event& evt);
    // Optional use if you have histograms, ntuples, etc you want around for every event
    void beginJob();
    void endJob();

  private:

    // fixed binning -> every event display is the same [H,W], so the whole
    // sample stacks into one [N,H,W] tensor
    static torch::Tensor HistToTensor(const TH2D& h);
    std::string ChunkName() const;
    void        WriteChunk();

    // Photon-weighted vote over the G4 ancestors of the simulated Cherenkov
    // photons: the ancestor owning the most photons is the particle that made
    // the ring, and the fraction it owns is the ring purity.
    bool DominantRingAncestor(const std::vector<sim::ARICHHit>& hits,
                              int& trkId, double& purity, int& nPhot) const;

    // Append one event's worth of padded per-hit rows. Uses ArichUtils'
    // EchanToXY (exact double bin centres), NOT DigsToHist/EchanToBin, whose
    // `int pxlx = ...GetBinCenter(...)` truncation costs a mean -0.69 mm inward
    // radial shift at R=45mm -- harmless when the value is only fed back to
    // TH2D::Fill, not harmless as a hit coordinate.
    bool FillHitArrays(const rb::ARICHCluster& cl);
    bool TrueCrossing(const std::vector<sim::ARICHHit>& hits, float& x, float& y) const;

    arichreco::ARICH_UTILS* ArichUtils;
    TTree* 	fARICHTree;    
 
    int         fEvtNum;
    std::string fARICHLabel;  
    std::string fSimTrackLabel;    
     std::string fRecoTrackLabel;
    std::string fARICHSimHitLabel;   // producer of sim::ARICHHit (the true Cherenkov photons)
    double      fMinRingPurity;      // reject events whose photons have no single dominant ancestor


    bool fFillTree;
    
    art::ServiceHandle<emph::cmap::ChannelMapService> cmap;
    emph::cmap::FEBoardType boardType = cmap::TRB3;    
    art::ServiceHandle<emph::geo::GeometryService> geom;

    std::vector<double> momenta;
    std::vector<double> pos;
    int pdg;

     double fdxArich;
    double fdyArich;
    double fAbsZAero1;
    double fAbsZPMTPlane;
    double fNeff;
    double fLeff;

    TH2D histo; 
    bool fHistInit;   // histo has been assigned at least once

    // --- torch dataset ---
    std::string  fTorchFile;
    torch::Dtype fImgDtype;
    unsigned int fEventsPerFile;   // 0 = everything in a single file

    std::vector<torch::Tensor> fImages;
    std::vector<torch::Tensor> fMomenta;
    std::vector<torch::Tensor> fPos;
    std::vector<torch::Tensor> fEvtIds;
    std::vector<int64_t>       fPdgs;
    std::vector<float>         fRadii;	
    std::vector<float>         fPurity;  // photon fraction owned by the labelled radiator

    // --- per-hit arrays (see the header docstring) ---
    unsigned int               fMaxHits;     // padding width
    std::vector<torch::Tensor> fHitX, fHitY, fHitT;
    std::vector<torch::Tensor> fHitBoard, fHitChan;
    std::vector<torch::Tensor> fHitNoise;
    std::vector<int64_t>       fNHits;
    std::vector<uint8_t>       fTrackValid;
    std::vector<torch::Tensor> fCross;       // [3]: true crossed-anode x, y, found

    unsigned int fChunk;
    unsigned int fNSaved;
    unsigned int fNClipped;
    // why events were rejected -- reported in endJob
    unsigned int fNNoSimHits;
    unsigned int fNLowPurity;
    unsigned int fNNoSimTrack;
    unsigned int fNNoRecoTrack;      // kept, track_valid=0
    unsigned int fNBadCrossing;      // reco track present but crossing non-finite
    unsigned int fNBelowThresh;      // no Cherenkov ring at this (p, mass)
    unsigned int fNHitOverflow;      // events with more hits than MaxHits
    unsigned int fNHitUnmapped;      // HITS (not events) the channel map could not place
    unsigned int fNDigTimeMismatch;  // clusters whose Digits()/Times() lengths disagree

	
};

  //.......................................................................
  
  emph::GetDataML::GetDataML(fhicl::ParameterSet const& pset)
    : EDAnalyzer(pset)
 { 

    fARICHLabel =  std::string(pset.get<std::string >("LabelHits"));
    fSimTrackLabel = std::string(pset.get<std::string >("SimTrackLabel"));
    fRecoTrackLabel = std::string(pset.get<std::string >("RecoTrackLabel"));
    // sim::ARICHHit is produced by the same G4 module as sim::Track
    fARICHSimHitLabel = pset.get<std::string>("ARICHSimHitLabel", fSimTrackLabel);
    fMinRingPurity    = pset.get<double>("MinRingPurity", 0.8);
    fFillTree   = bool(pset.get<bool>("FillTree"));

    fTorchFile     = pset.get<std::string >("TorchFile", "arich_training.pt");
    fEventsPerFile = pset.get<unsigned int>("EventsPerFile", 0);
    // Padding width for the per-hit arrays. A pickled dict has to stack
    // rectangularly, so jagged is not an option. Budget: a ring is ~10-20
    // photons, in-peak noise ~12 hits/event, and the clustered-light events
    // data produces (and MC does not) add another 17-26 -- so 96 leaves headroom
    // on the busiest events while costing ~2 kB/event, the same order as the
    // 26x26 image already written. Overflow is counted, not silently dropped.
    fMaxHits       = pset.get<unsigned int>("MaxHits", 96);
    if (fMaxHits == 0) throw cet::exception("GetDataML") << "MaxHits must be > 0\n";

    // float32 keeps the bin content as is; uint8/int16 divide the memory
    // (and the file) by 4/2 when the intensities are small integer counts
    const std::string dtype = pset.get<std::string>("ImageDtype", "float32");
    if      (dtype == "float32") fImgDtype = torch::kFloat32;
    else if (dtype == "uint8")   fImgDtype = torch::kUInt8;
    else if (dtype == "int16")   fImgDtype = torch::kInt16;
    else throw cet::exception("GetDataML") << "unknown ImageDtype '" << dtype
					   << "', use float32, uint8 or int16\n";

    //ARICH RECO UTILS STUFF
    fEvtNum = 0;
    fHistInit = false;
    fChunk = 0;
    fNSaved = 0;
    fNClipped = 0;
    fNNoSimHits = 0;
    fNLowPurity = 0;
    fNNoSimTrack = 0;
    fNNoRecoTrack = 0;
    fNBadCrossing = 0;
    fNBelowThresh = 0;
    fNHitOverflow = 0;
    fNHitUnmapped = 0;
    fNDigTimeMismatch = 0;
  }	
  //......................................................................
 
  emph::GetDataML::~GetDataML()
  {
    //======================================================================
    // Clean up any memory allocated by your module
    //======================================================================
  }

  //......................................................................

  void emph::GetDataML::beginJob()
  {    
    if (fFillTree){
    art::ServiceHandle<art::TFileService const> tfs;
    fARICHTree = tfs->make<TTree>("ARICHRECO","event");
    fARICHTree->Branch("Momenta", &momenta);
    fARICHTree->Branch("Position", &pos);
    fARICHTree->Branch("histo", &histo);
    fARICHTree->Branch("pdg", &pdg);    
   }
    ArichUtils = new arichreco::ARICH_UTILS();
}
//......................................................................
void emph::GetDataML::beginRun(art::Run const& run)
{

  fdxArich      = geom->Geo()->GetAerogelUS()->Pos()[0];
  fdyArich      = geom->Geo()->GetAerogelUS()->Pos()[1];
  fAbsZAero1    = geom->Geo()->GetAerogelUS()->Pos()[2];
  fAbsZPMTPlane = geom->Geo()->GetmPMTPlanePos()[2];

  double fMPMTz = geom->Geo()->GetmPMTPlanePos()[2];

  double fdz = (fMPMTz - fAbsZAero1);

  double n1 = geom->Geo()->GetAerogelUS()->RefractiveIdx();
  double n2 = geom->Geo()->GetAerogelDS()->RefractiveIdx();
  double t1 = geom->Geo()->GetAerogelUS()->Thickness() * 2.; // mm
  double t2 = geom->Geo()->GetAerogelDS()->Thickness() * 2.; // mm
  double zmid1 = 0.5 * t1;
  double zmid2 = t1 + 0.5 * t2;
  double w1 = t1 * (1. - 1. / (n1 * n1));
  double w2 = t2 * (1. - 1. / (n2 * n2));
  fNeff = (w1 * n1 + w2 * n2) / (w1 + w2);
  double meanEmissionDepth = (w1 * zmid1 + w2 * zmid2) / (w1 + w2);

  double mPMTHalfThick = geom->Geo()->GetmPMTPlaneThickness();
  double fDAir = fdz - 0.5 * t1 - t2 - mPMTHalfThick;

  fLeff = (t1 + t2 - meanEmissionDepth) + fNeff * fDAir;

}   

 
//......................................................................
// x -> columns, y -> rows, bin content -> intensity, overflows dropped
torch::Tensor emph::GetDataML::HistToTensor(const TH2D& h)
{
  const int nx = h.GetNbinsX();
  const int ny = h.GetNbinsY();

  auto t = torch::zeros({ny, nx}, torch::kFloat32);
  auto a = t.accessor<float,2>();
  for (int iy = 1; iy <= ny; ++iy)
    for (int ix = 1; ix <= nx; ++ix)
      a[iy-1][ix-1] = static_cast<float>(h.GetBinContent(ix, iy));

  return t;
}

//......................................................................
std::string emph::GetDataML::ChunkName() const
{
  if (fEventsPerFile == 0) return fTorchFile;

  std::string base = fTorchFile;
  const size_t dot = base.rfind(".pt");
  if (dot != std::string::npos && dot == base.size() - 3) base = base.substr(0, dot);

  return base + "_" + std::to_string(fChunk) + ".pt";
}

//......................................................................
void emph::GetDataML::WriteChunk()
{
  if (fImages.empty()) return;

  c10::Dict<std::string, torch::Tensor> data;
  data.insert("images",  torch::stack(fImages));                    // [N,H,W]
  data.insert("momenta", torch::stack(fMomenta));                   // [N,3]
  data.insert("pos",     torch::stack(fPos));                       // [N,3]
  data.insert("evtid",   torch::stack(fEvtIds));                    // [N,3]
  data.insert("pdg",     torch::tensor(fPdgs, torch::kInt64));      // [N]
  data.insert("radii",     torch::tensor(fRadii));      // [N]
  // ring purity of the truth label -- lets you tighten the cut in python
  // without re-running the job
  data.insert("purity",    torch::tensor(fPurity));     // [N]
  // per-hit arrays -- see the header docstring
  data.insert("hit_x",     torch::stack(fHitX));                       // [N,MaxHits]
  data.insert("hit_y",     torch::stack(fHitY));                       // [N,MaxHits]
  data.insert("hit_t",     torch::stack(fHitT));                       // [N,MaxHits]
  data.insert("hit_board", torch::stack(fHitBoard));                   // [N,MaxHits]
  data.insert("hit_chan",  torch::stack(fHitChan));                    // [N,MaxHits]
  data.insert("hit_noise", torch::stack(fHitNoise));                   // [N,MaxHits]
  data.insert("nhit",      torch::tensor(fNHits, torch::kInt64));      // [N]
  data.insert("track_valid", torch::tensor(fTrackValid, torch::kUInt8)); // [N]
  data.insert("cross",     torch::stack(fCross));                      // [N,3]
  // jit::pickle_save (not torch::save) is what python's torch.load() understands
  const std::vector<char> bytes = torch::jit::pickle_save(c10::IValue(data));

  const std::string fname = ChunkName();
  std::ofstream fout(fname, std::ios::out | std::ios::binary);
  if (!fout) throw cet::exception("GetDataML") << "cannot open " << fname << " for writing\n";
  fout.write(bytes.data(), bytes.size());
  fout.close();

  std::cout << "GetDataML: wrote " << fImages.size() << " events of "
	    << fImages.front().size(0) << "x" << fImages.front().size(1)
	    << " to " << fname << std::endl;
  mf::LogInfo("GetDataML") << "wrote " << fImages.size() << " events to " << fname;

  ++fChunk;
  fImages.clear();
  fMomenta.clear();
  fPos.clear();
  fEvtIds.clear();
  fPdgs.clear();
  fRadii.clear();
  fPurity.clear();
  fHitX.clear(); fHitY.clear(); fHitT.clear();
  fHitBoard.clear(); fHitChan.clear(); fHitNoise.clear();
  fNHits.clear();
  fTrackValid.clear();
  fCross.clear();
}

//......................................................................
void emph::GetDataML::endJob()
{
  WriteChunk();

  std::cout << "GetDataML: " << fNSaved << " events in the torch dataset" << std::endl;
  std::cout << "GetDataML: rejected -- no sim ARICH photons: " << fNNoSimHits
	    << ", ring purity < " << fMinRingPurity << ": " << fNLowPurity
	    << ", radiator not in sim::Track list: " << fNNoSimTrack
	    << ", cluster Digits()/Times() mismatch: " << fNDigTimeMismatch << std::endl;
  std::cout << "GetDataML: kept with track_valid=0 -- no reco track: " << fNNoRecoTrack
	    << ", non-finite ARICH crossing: " << fNBadCrossing << std::endl;
  std::cout << "GetDataML: " << fNBelowThresh << " events below Cherenkov threshold "
	    << "(radii written as NaN), " << fNHitUnmapped << " hits unmapped by the "
	    << "channel map" << std::endl;
  if (fNHitOverflow > 0)
    mf::LogWarning("GetDataML") << fNHitOverflow << " events had more hits than MaxHits="
				<< fMaxHits << "; the extra hits were dropped -- raise MaxHits";
  if (fNClipped > 0)
    mf::LogWarning("GetDataML") << fNClipped << " event displays were clipped by the "
				<< "chosen ImageDtype, use float32 or int16 instead";
}

//......................................................................
// One event -> one padded row per per-hit array. Returns false if the cluster
// cannot be trusted to pair up, in which case nothing is appended and the
// caller must skip the event (otherwise the per-hit arrays would go out of step
// with images/momenta/pos, which is far worse than losing the event).
bool emph::GetDataML::FillHitArrays(const rb::ARICHCluster& cl)
{
  const std::vector<std::pair<int,int>> digs = cl.Digits();
  const std::vector<float>             tms  = cl.Times();

  // rb::ARICHCluster fills fHits and fTimes through two independent Add()
  // overloads with no invariant tying their lengths, so refuse to guess a
  // pairing rather than mis-assign times to channels.
  if (digs.size() != tms.size()) { ++fNDigTimeMismatch; return false; }

  std::vector<float>   hx(fMaxHits, 0.f), hy(fMaxHits, 0.f), ht(fMaxHits, 0.f);
  std::vector<int16_t> hb(fMaxHits, -1),  hc(fMaxHits, -1);
  std::vector<uint8_t> hn(fMaxHits, 0);   // see docstring: always 0 for now

  int n = 0;
  for (size_t i = 0; i < digs.size(); ++i) {
    if (n >= (int)fMaxHits) { ++fNHitOverflow; break; }   // once per event
    double x = 0., y = 0.;
    if (!ArichUtils->EchanToXY(digs[i], x, y)) { ++fNHitUnmapped; continue; }
    hx[n] = (float)x;
    hy[n] = (float)y;
    ht[n] = tms[i];
    hb[n] = (int16_t)digs[i].first;
    hc[n] = (int16_t)digs[i].second;
    ++n;
  }

  fHitX.push_back(torch::tensor(hx, torch::kFloat32));
  fHitY.push_back(torch::tensor(hy, torch::kFloat32));
  fHitT.push_back(torch::tensor(ht, torch::kFloat32));
  fHitBoard.push_back(torch::tensor(hb, torch::kInt16));
  fHitChan.push_back(torch::tensor(hc, torch::kInt16));
  fHitNoise.push_back(torch::tensor(hn, torch::kUInt8));
  fNHits.push_back((int64_t)n);

  return true;
}

//......................................................................
// The anode a charged (non-electron) particle entered, exactly as ARICHDigitizer picks it for the
// residual map: first wavelength==0 sim::ARICHHit before 1 us (G4 writes those only for
// |pdg| != 11). Placed with the same EchanToXY as the hits, so it is in the hit_x/hit_y frame.
bool emph::GetDataML::TrueCrossing(const std::vector<sim::ARICHHit>& hits, float& x, float& y) const
{
  const double kNaN = std::numeric_limits<double>::quiet_NaN();
  x = y = (float)kNaN;
  for (auto h : hits) {            // copy: sim::ARICHHit's getters are not const
    if (h.GetWavelength() != 0. || h.GetTime()*1e9 > 1000) continue;
    emph::cmap::DChannel dc;
    dc.SetDetId(emph::geo::ARICH); dc.SetHiLo(h.GetHiLo()); dc.SetChannel(h.GetChannel());
    emph::cmap::EChannel ec = cmap->ElectChan(dc);   // non-const: Board()/Channel() are not const
    double cx = 0., cy = 0.;
    if (!ArichUtils->EchanToXY(std::make_pair(ec.Board(), ec.Channel()), cx, cy)) continue;
    x = (float)cx; y = (float)cy;
    return true;
  }
  return false;
}

//......................................................................
// The simulated Cherenkov photons know who made them: ARICHHitAction stores
// AddToAncestorTrack(aTrack->GetParentID()) on every sim::ARICHHit, where
// aTrack is the optical photon -- so the ancestor is the charged particle that
// radiated it. Vote over all photons in the event; the winner is the ring
// maker and its share is the ring purity.
bool emph::GetDataML::DominantRingAncestor(const std::vector<sim::ARICHHit>& hits,
                                           int& trkId, double& purity, int& nPhot) const
{
  trkId = -1; purity = 0.; nPhot = 0;
  if (hits.empty()) return false;

  std::map<int,int> votes;
  for (const auto& h : hits) ++votes[h.GetAncestorTrackNum()];

  int best = 0;
  for (const auto& v : votes) {
    if (v.second > best) { best = v.second; trkId = v.first; }
  }
  nPhot  = (int)hits.size();
  purity = (double)best / (double)nPhot;
  return trkId >= 0;
}

//......................................................................
void emph::GetDataML::analyze(const art::Event& evt)
 { 

      art::Handle<std::vector<rb::ARICHCluster>> arich_clusters;	

      evt.getByLabel(fARICHLabel,arich_clusters);


      art::Handle<std::vector<sim::Track>> sim_tracks;
      evt.getByLabel(fSimTrackLabel,sim_tracks);

      // true Cherenkov photons -- these carry the identity of the radiator
      art::Handle<std::vector<sim::ARICHHit>> arich_sim_hits;
      evt.getByLabel(fARICHSimHitLabel,arich_sim_hits);
      if (!sim_tracks.isValid() || !arich_sim_hits.isValid()) return;
	
      art::Handle<std::vector<rb::Track>> TracksH;
      evt.getByLabel(fRecoTrackLabel,TracksH);
	
	++fEvtNum;

	// do not carry the previous event display over to this event
	if (fHistInit) histo.Reset();

	bool have_hist = false;
	
	int max_cluster=-1;
        int max_size = 0;
        for(int u = 0; u < (int)arich_clusters->size(); u++){
          int size = arich_clusters->at(u).NDigits();
          if(size > max_size){
             max_size = size;
             max_cluster = u;
           }
        }

	if(max_cluster < 0) return;
	std::vector<std::pair<int,int>> digs = arich_clusters->at(max_cluster).Digits();  	
	TH2D* event_hist = ArichUtils->DigsToHist(digs);	
	histo = *event_hist;
	fHistInit = true;
	have_hist = true;
	delete event_hist;	

	// ---- identify the particle that actually produced the ring ----
	// NOTE on what this replaced: sim::Track is recorded ONCE per track, in
	// TrackListAction::PreTrackingAction, at the track's CREATION vertex --
	// its SteppingAction is empty and the header says "no volume info". So
	//     if (track.GetZ() < 1915 || track.GetZ() > 1955) continue;
	// selected tracks BORN inside the aerogel z-slice, not tracks crossing
	// it. The radiating particle is created back at the target and was
	// therefore excluded; what passed were in-radiator deltas / interaction
	// products above G4EnergyThresholdStore (0.25 GeV), which are rare -- so
	// most events found zero such tracks and were dropped, and the ones kept
	// were labelled with the pdg of a particle born in the radiator.
	//
	// The photons themselves carry the right answer, so vote over them.
	int    ringTrkId  = -1;
	double ringPurity = 0.;
	int    ringNPhot  = 0;
	if (!DominantRingAncestor(*arich_sim_hits, ringTrkId, ringPurity, ringNPhot)) {
	  ++fNNoSimHits; return;                 // no simulated Cherenkov light at all
	}
	if (ringPurity < fMinRingPurity) {
	  ++fNLowPurity; return;                 // overlapping rings: label would be ambiguous
	}

	// resolve the winning G4 track id to its sim::Track (pdg + kinematics)
	const sim::Track* ring_track = nullptr;
	for (const auto& t : *sim_tracks) {
	  if (t.GetTrackID() == ringTrkId) { ring_track = &t; break; }
	}
	if (!ring_track) { ++fNNoSimTrack; return; }  // radiator below G4EnergyThresholdStore

	// The reco track is OPTIONAL now. trkValid is 11-17% in data against ~48%
	// in MC, so returning here would select the dataset on track availability:
	// train on the ~15% of data the model will rarely meet, and throw away the
	// no-track events, which are the best label-free validation sample there is
	// (no ring => every in-peak hit is noise, with certainty).
	//
	// Events without a usable track are kept with track_valid=0 and every
	// track-derived field written as NaN. Existing consumers are unaffected:
	// Loader_torch.py already drops non-finite pos/momenta rows via its
	// finite_mask, so the image/PID population comes out exactly as before,
	// while a hit-level consumer can opt in by reading track_valid instead.
	const rb::Track* reco_track = (TracksH.isValid() && (int)TracksH->size() >= 2)
	                              ? &TracksH->at(1) : nullptr;
	{
	   // Cleared HERE, not at the bottom of analyze(): several early returns
	   // below (unhandled pdg, and previously the NaN-crossing guard) skip the
	   // trailing clears, which left these TTree vectors growing by 3 entries
	   // per rejected event for the rest of the job.
	   momenta.clear();
	   pos.clear();

	   const sim::Track& the_track = *ring_track;
	   momenta.push_back(the_track.GetPx()/1e3);  
	   momenta.push_back(the_track.GetPy()/1e3);  
	   momenta.push_back(the_track.GetPz()/1e3);

	   pos.push_back(the_track.GetX());
	   pos.push_back(the_track.GetY());
	   pos.push_back(the_track.GetZ());
	   pdg = the_track.GetPId();	

	const double kNaN = std::numeric_limits<double>::quiet_NaN();

	float  track_crossing_x = (float)kNaN;
	float  track_crossing_y = (float)kNaN;
	double trkMom      = kNaN;
	bool   track_valid = false;

	if (reco_track) {
	  const double posx = reco_track->posARICH.X();
	  const double posy = reco_track->posARICH.Y();
	  const double posz = reco_track->posARICH.Z();

	  const double px = reco_track->momARICH.X();
	  const double py = reco_track->momARICH.Y();
	  const double pz = reco_track->momARICH.Z();

	  track_crossing_x = posx + (fAbsZPMTPlane - posz) * px/pz - fdxArich;
	  track_crossing_y = posy + (fAbsZPMTPlane - posz) * py/pz - fdyArich;
	  trkMom = std::sqrt(px*px + py*py + pz*pz);

	  // std::isfinite, not the unqualified isnan() this used to call: it also
	  // catches the inf that pz==0 produces above.
	  track_valid = std::isfinite(track_crossing_x) && std::isfinite(track_crossing_y)
	                && std::isfinite(trkMom) && trkMom > 0.;
	  if (!track_valid) {
	    ++fNBadCrossing;
	    track_crossing_x = (float)kNaN;
	    track_crossing_y = (float)kNaN;
	    trkMom = kNaN;
	  }
	} else {
	  ++fNNoRecoTrack;
	}
	   if (have_hist) {

	     torch::Tensor img = HistToTensor(histo);

	     if (fImgDtype != torch::kFloat32) {
	       const double maxval = (fImgDtype == torch::kUInt8) ? 255. : 32767.;
	       if (img.max().item<float>() > maxval) {
		 ++fNClipped;
		 img = img.clamp(0., maxval);
	       }
	       img = img.to(fImgDtype);
	     }

	    double mass =0;
	    if(abs(pdg) == 211)mass= mpion;
	    else if(abs(pdg) == 321)mass= mkaon;
	    else if(abs(pdg) == 2212)mass= mproton;
	    else return;	

	    // The radius target is built from the RECO momentum, so it is NaN
	    // without a track; likewise below Cherenkov threshold, where
	    // sin2theta_air goes negative and there is no ring to have a radius at
	    // all (std::asin(std::sqrt(negative)) used to yield a silent NaN here).
	    // Emitted as NaN on purpose rather than as a number, so it cannot be
	    // mistaken for a real target -- Loader_torch.py's radius_mask already
	    // excludes below-threshold events from the radius loss.
	    double Rout = kNaN, rMAX = kNaN;
	    if (track_valid) {
	      const double beta = trkMom / std::sqrt(trkMom * trkMom + mass * mass);
	      const double sin2theta_air = fNeff * fNeff - 1. / (beta * beta);
	      if (sin2theta_air > 0.) Rout = fLeff * std::tan(std::asin(std::sqrt(sin2theta_air)));
	      else                    ++fNBelowThresh;
	      rMAX = fLeff * std::tan(std::asin(std::sqrt(fNeff * fNeff - 1.)));
	    }

	     // Per-hit rows FIRST: a refusal here must not leave the per-hit arrays
	     // one row short of images/momenta/pos for the rest of the chunk.
	     if (!FillHitArrays(arich_clusters->at(max_cluster))) return;

	     fImages.push_back(img);

	     fMomenta.push_back(torch::tensor(std::vector<float>{(float)the_track.GetPx(),
								(float)the_track.GetPy(),
								(float)the_track.GetPz()},
					      torch::kFloat32));
	     
	     fPos.push_back(torch::tensor(std::vector<float>{(float)track_crossing_x,
							     (float)track_crossing_y,
							     (float)fAbsZPMTPlane},
					  torch::kFloat32));

	     fEvtIds.push_back(torch::tensor(std::vector<int64_t>{(int64_t)evt.run(),
								 (int64_t)evt.subRun(),
								 (int64_t)evt.event()},
					     torch::kInt64));

	     fPdgs.push_back((int64_t)pdg);
	     fRadii.push_back((float)(Rout/rMAX));
	     fPurity.push_back((float)ringPurity);
	     fTrackValid.push_back(track_valid ? (uint8_t)1 : (uint8_t)0);
	     {
	       float cx, cy;
	       const bool found = TrueCrossing(*arich_sim_hits, cx, cy);
	       fCross.push_back(torch::tensor(std::vector<float>{cx, cy, found ? 1.f : 0.f}, torch::kFloat32));
	     }
	     ++fNSaved;

	     if (fEventsPerFile > 0 && fImages.size() >= fEventsPerFile) WriteChunk();
	   }
  	  	  
 	   if (fFillTree) fARICHTree->Fill();
       }
	momenta.clear();
	pos.clear(); 
 } // end analyze

}
DEFINE_ART_MODULE(emph::GetDataML)

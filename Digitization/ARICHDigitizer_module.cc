////////////////////////////////////////////////////////////////////////
/// \brief   Producer module to convert Geant4 sim::ARICHHit to raw digits -> produces vector of TRB3RawDigit
///
///          Pipeline (see produce()):
///            1. One fake "reference time" TRB3 digit is emitted per FPGA board
///               (boards 4-15). Real hit times are measured relative to these.
///            2. Each simulated photon hit is filtered by quantum efficiency
///               (PMT::ifDet) and by an arrival-time cut, then converted into a
///               leading-edge + trailing-edge pair of TRB3RawDigits.
///            3. Detector imperfections: dead channels are dropped, a low-efficiency
///               region is suppressed, a random HitDropout removes photo-hits.
///            4. With IncludeNoise: cross-talk on the neighbours of real hits, and the
///               data-driven residual map (ResidualMapFile, see LoadResidualMap()):
///               floor, crossing-relative light, window hot spot and thinning of
///               simulated photon hits where the MC is above data.
///
///          Conventions / things to know for future maintainers:
///            - Times are handled in "coarse counter" units of 5 ns, as doubles.
///              A coarse counter is 11 bits wide and wraps every 2048 counts
///              (~10.24 us); the TDC "epoch" word increments on each wrap (see
///              CheckPair()). The sub-coarse remainder is NOT thrown away: it is
///              encoded in the TDC fine-time word, exactly as the hardware does,
///              so that TRB3RawDigit::GetFinalTime() reconstructs it (see the
///              kTrb3Fine* constants and MakeDigit()).
///            - MakeDigit()'s last argument (isNoise): false = a real/physics
///              hit, true = an injected noise hit. It only changes the trigger
///              delay applied to the hit time.
///            - Hit time comes from MCTruth; a Gaussian smearing is added in
///              MakeDigit() to mimic the detector/electronics jitter. It is kept
///              in ns as a double - doing it in integer coarse counts quantises
///              the jitter onto multiples of 5 ns and destroys the distribution.
///
/// \author   mdallolio
////////////////////////////////////////////////////////////////////////


// C/C++ includes
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

// ROOT includes
#include "TFile.h"
#include "TH2D.h"
#include "TTree.h"
#include "TRandom3.h"
#include "TH1D.h"
#include "TVector3.h"
#include "TString.h"
// Framework includes
#include "art/Framework/Core/EDProducer.h"
#include "art/Framework/Core/ModuleMacros.h"
#include "art/Framework/Principal/Event.h"
#include "art/Framework/Principal/Handle.h"
#include "art_root_io/TFileService.h"
#include "art/Framework/Services/Registry/ServiceHandle.h"
#include "messagefacility/MessageLogger/MessageLogger.h"
#include "cetlib/filesystem.h"

// EMPHATICSoft includes
#include "Geometry/DetectorDefs.h"
#include "Simulation/ARICHHit.h"
#include "RawData/TRB3RawDigit.h"
#include "ChannelMap/service/ChannelMapService.h"
#include "Geometry/service/GeometryService.h"
#include "Utilities/PMT.h"

///package to illustrate how to write modules
///
/// A class for communication with the viewer via shared memory segment
///
namespace emph{

	// --- TRB3 fine-time calibration -------------------------------------
	// These MUST match TRB3RawDigit::GetFinalTime() (RawData/TRB3RawDigit.cxx),
	// which reconstructs
	//     t = epoch*10240026 ps + coarse*5000 ps
	//         - ((fine - LOW)/(HIGH - LOW))*5000 ps
	// i.e. the fine word carries the sub-coarse part with a NEGATIVE sign.
	// 17/473 are the default constants, used for every board except T0 (18)
	// and the RPC (19); ARICH is boards 4-15, so these are the right ones.
	static const double kTrb3FineLow  =  17.0;
	static const double kTrb3FineHigh = 473.0;
	// Fine word of the per-board reference digit. Fixing it at the high end puts
	// the reference exactly on a coarse-counter edge ((fine-LOW)/(HIGH-LOW) = 1),
	// which is what lets MakeDigit() encode each hit's remainder relative to it.
	static const int    kTrb3FineRef  = (int)kTrb3FineHigh;

	class ARICHDigitizer : public art::EDProducer
	{
	  public:
  	    explicit ARICHDigitizer(fhicl::ParameterSet const& pset);
  	    ~ARICHDigitizer();
    
  	    void produce(art::Event& evt);
	    uint32_t GetFpgaHeaderWord(int fpga_board_id);
	    uint32_t GetTDCMeasurementWord(int channel_id, bool Leading_hit, int coarse_counter, int fine_time);		
	    std::pair<int,uint32_t> CheckPair(std::pair<int,uint32_t> course_epoch);
	    rawdata::TRB3RawDigit MakeDigit(int board, int channel, bool isLeading, double t, int start_coarse_counter, bool isNoise, double jitter_ns);
	    void FillNeighborMap();

	    // Recover the 4-digit block number from a (HiLo, channel) pair. This is the
	    // exact inverse of sim::ARICHHit::GetHiLo()/GetChannel() (doc EMPHATIC-1407 V3)
	    // and lets us go channel -> block -> anode (x,y) position.
	    int  BlockFromHiLoChannel(int hilo, int channel);
	    void LoadResidualMap();
	    double DrawGamma(double k); // mean 1, shape k (Marsaglia-Tsang)
	    // Append the leading+trailing pair for one hit (physics or noise) to the output
	    // vector. One lead jitter is drawn per hit and the trailing edge is placed at
	    // lead + ToT, so the pulse width is not smeared by two independent jitters.
	    void PushPair(std::vector<rawdata::TRB3RawDigit>& out, const cmap::EChannel echan,
	                  double t, int start_coarse_counter, bool isNoise);

	   //Helper to chek dead channels
	   bool isDead(cmap::EChannel echan);

 // Optional use if you have histograms, ntuples, etc you want around for every event
	   void beginJob();
 
           void beginRun(art::Run &run);
           void endRun(art::Run &run);
  //    void endSubRun(art::SubRun const&);
  //    void endJob();
    
	 private:
  	     std::string fG4Label;
	     art::ServiceHandle<geo::GeometryService> fGeo;	
	     bool fIncludeNoise;	 //fhicl flag: master switch for cross-talk + residual-map injection
	     bool fFillTree;        //fhicl flag: fill the per-event diagnostic TTree (wavelengths before/after QE)
	     double fTriggerDelayNs; //run-dependent peak position wrt reference, in ns (set in beginRun)

	     // --- digitization / noise configuration (fhicl) ---
	     double fLeadJitterNs;     //leading-edge jitter sigma, ns
	     double fToTMeanNs;        //time-over-threshold mean, ns (data r2408 in-time: 30.3)
	     double fToTSigmaNs;       //time-over-threshold sigma, ns (data r2408 in-time: 3.26)
	     double fHitDropout;       //random fraction of photo-hits removed (efficiency stand-in)
	     double fXTalkProb;        //per-neighbour cross-talk probability (hand-tuned; no data source yet)

	     // --- data-driven residual map (fhicl ResidualMapFile, built by make_residual_map.py) ---
	     // Everything the simulation still misses vs data, as per-channel hit probabilities:
	     //   floor            events with ARICH activity (contains the data's in-time noise)
	     //   xrel_same/other  vs distance D from the anode a charged particle entered (wavelength==0 hit),
	     //                    for channels in the same / another MaPMT
	     //   xdrop_same/other where the MC is ABOVE data (window light 13-30 mm in the crossed MaPMT, ring band
	     //                    + tail once the floor is added), simulated photon hits are thinned instead
	     //   window spot      fixed region of one MaPMT (data: centre tube HiLo 4), only when that tube is
	     //                    crossed, A_p * f(D) with a per-event gamma intensity shared by its channels
	     std::string fResidualMapFile;
	     struct ResChan { cmap::EChannel echan; int hilo; double x, y; double floor; double spotAmp; };
	     std::vector<ResChan> fRes;        //all ARICH channels with their anode position (mm)
	     TH1D* fXrelSame  = nullptr;       //owned
	     TH1D* fXrelOther = nullptr;       //owned
	     TH1D* fSpotDist  = nullptr;       //owned, f(D) of the spot
	     TH1D* fXdropSame  = nullptr;      //owned: P(drop a simulated photon hit) vs D, crossed MaPMT
	     TH1D* fXdropOther = nullptr;      //owned: same, other MaPMTs
	     TH1D* fXrelGap    = nullptr;      //owned: crossing between MaPMTs (G4 plane marker), all channels vs D
	     int   fNCrossCheckBad = 0;        //anode-crossing points further than 6 mm from their anode (frame check)
	     std::map<cmap::EChannel,size_t> fResIndex; //echan -> index in fRes
	     int    fSpotHiLo   = -1;
	     double fSpotGammaK = 1.;
	     //   per-MaPMT terms (optional, maps from 2026-12-11; add_mapmt_terms.py):
	     //   mapmt_xrel_same [HiLo x D] extra light in the CROSSED MaPMT on top of xrel_same, with a per-event
	     //                   gamma intensity of shape mapmt_gamma_k (data: HiLo 3 lights up ~3-5x more than the
	     //                   centre tube HiLo 4 the map was built on); mapmt_eff [HiLo] photon efficiency scale
	     //                   (data: HiLo 6 collects ~0.3 of the MC ring light)
	     TH1D*  fMapmtXrel[9] = {nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr}; //owned
	     double fMapmtK[9]   = {1.,1.,1.,1.,1.,1.,1.,1.,1.};
	     double fMapmtEff[9] = {1.,1.,1.,1.,1.,1.,1.,1.,1.};
	     void   ClearMapmt();
	     double HistAt(const TH1D* h, double x) const; //bin content, under/overflow -> first/last bin

	     std::map<cmap::EChannel,std::vector<cmap::EChannel>> channel_neighbor;

	     TTree *fTest;
	     std::vector<double> wls;
	     std::vector<double> wls_qe;
	     int nhits_sim;
 	     int nhits_noise;
	     TRandom3 *rand_gen; 	
	};
  
//.......................................................................
ARICHDigitizer::ARICHDigitizer(fhicl::ParameterSet const& pset)
  : EDProducer(pset),
    fG4Label (pset.get<std::string>("G4Label")),
    fIncludeNoise(pset.get<bool>("IncludeNoise")),
    fFillTree(pset.get<bool>("FillTree")),
    fLeadJitterNs(pset.get<double>("LeadJitterNs",4.0)),
    fToTMeanNs  (pset.get<double>("ToTMeanNs",30.3)),
    fToTSigmaNs (pset.get<double>("ToTSigmaNs",3.26)),
    fHitDropout (pset.get<double>("HitDropout",0.26)),
    fXTalkProb  (pset.get<double>("XTalkProb",0.07)),
    fResidualMapFile(pset.get<std::string>("ResidualMapFile",""))
{
 rand_gen = new TRandom3(0);
 this->produces<std::vector<rawdata::TRB3RawDigit> >("ARICH");
}

//......................................................................

ARICHDigitizer::~ARICHDigitizer()
{
  //======================================================================
  // Clean up any memory allocated by your module
  //======================================================================
  delete rand_gen;
}
//.....................................................................

void ARICHDigitizer::beginJob()
{
  if(fFillTree){
   art::ServiceHandle<art::TFileService const> tfs;
   fTest = tfs->make<TTree>("events","events");
   fTest->Branch("wavelengths",&wls);
   fTest->Branch("wavelengths_after_qe",&wls_qe);
   fTest->Branch("nhits_sim",&nhits_sim);
   fTest->Branch("nhits_noise", &nhits_noise);
 }
}
//.....................................................................
void ARICHDigitizer::beginRun(art::Run &run){

  // Peak position wrt the reference time. Kept in ns: the old form,
  // int(-559./5), truncated to -111 coarse counts = -555 ns, silently moving
  // the peak by 4 ns for these runs and allowing tuning only in 5 ns steps.
  if(run.run() < 2000) fTriggerDelayNs = -559.;
  else                 fTriggerDelayNs = -269.;

  if(!fIncludeNoise) return; // cross-talk/residual injection disabled -> nothing else to set up

  // Neighbour map (for cross-talk). Was previously only built inside the
  // commented-out RunInfoFile block; it only needs the channel map.
  FillNeighborMap();
  LoadResidualMap();
}

//.....................................................................
void ARICHDigitizer::endRun(art::Run &run){
  // the residual-map histograms were cloned and detached from their file, so we own them
  fRes.clear();
  delete fXrelSame; fXrelSame = nullptr; delete fXrelOther; fXrelOther = nullptr;
  delete fXdropSame; fXdropSame = nullptr; delete fXdropOther; fXdropOther = nullptr;
  delete fXrelGap; fXrelGap = nullptr;
  delete fSpotDist; fSpotDist = nullptr; fResIndex.clear();
  ClearMapmt();
  channel_neighbor.clear();
}

//.....................................................................
// Build a single TRB3RawDigit (one edge) for the given board/channel.
//   isLeading : true = leading edge, false = trailing edge of the TDC pulse.
//   t         : MCTruth hit time in coarse-counter units (5 ns), fractional part
//               included - do NOT truncate it at the call site.
//   start_coarse_counter : per-event reference coarse counter (see produce()).
//   isNoise   : false = physics hit (apply the run-dependent trigger delay),
//               true  = injected noise hit (no trigger delay).
//   jitter_ns : offset added to this edge, in ns. PushPair() draws one lead jitter
//               per hit and passes lead_jitter + ToT for the trailing edge.
rawdata::TRB3RawDigit ARICHDigitizer::MakeDigit(int board, int channel, bool isLeading, double t, int start_coarse_counter, bool isNoise, double jitter_ns){

    uint32_t fpga_header_word = GetFpgaHeaderWord(board);

    uint32_t tdc_epoch_word = 0x0; //CheckPair() may bump this to 1 for hits crossing the epoch boundary

    //Physics hits sit at a fixed (run-dependent) delay from the reference time;
    //injected noise hits are placed without that offset.
    double trigger_delay_coarse;
    if(!isNoise) trigger_delay_coarse = fTriggerDelayNs/5.;
    else trigger_delay_coarse = fTriggerDelayNs/5.;


    // Full time in coarse-counter units, fractional part retained.
    const double t_full = start_coarse_counter + trigger_delay_coarse - t + jitter_ns/5.;

    int          t_coarse = (int)std::floor(t_full);
    const double frac     = t_full - t_coarse;   // sub-coarse remainder, [0,1)


    std::pair<int,uint32_t> course_epoch = std::make_pair(t_coarse, tdc_epoch_word);

    std::pair<int,uint32_t> checked_pair = CheckPair(course_epoch);

    int fine_time = (int)std::lround(kTrb3FineLow + (1. - frac)*(kTrb3FineHigh - kTrb3FineLow));
    if(fine_time < 0)   fine_time = 0;
    if(fine_time > 511) fine_time = 511;
    uint32_t tdc_measurement_word = GetTDCMeasurementWord(channel, isLeading, checked_pair.first,fine_time);


    uint32_t tdc_header_word = 0x0;
    uint64_t fragmentTimestamp = 0x0;

    rawdata::TRB3RawDigit dig(fpga_header_word, tdc_header_word, checked_pair.second, tdc_measurement_word,fragmentTimestamp);

    return dig;	
}

//.....................................................................
void ARICHDigitizer::FillNeighborMap()
{
    art::ServiceHandle<cmap::ChannelMapService> cmap;
    auto echanMap = cmap->EMap();
    std::vector<int> diffrences = {1,7,8,9};
    std::vector<int> diffrences_boundaryR = {-1,-8,8,-9};
    std::vector<int> diffrences_boundaryL = {1,-7,-8,8};


   for (auto it=echanMap.begin(); it != echanMap.end(); ++it) {
	auto dchan = it->second;
	 if (dchan.DetId() != geo::ARICH)continue;
//	std::cout << dchan.HiLo() << " " << dchan.Channel() << std::endl;
	for (auto it1 =echanMap.begin(); it1 != echanMap.end(); ++it1) {	

	auto dchan_n = it1->second;
	 if (dchan_n.DetId() != geo::ARICH)continue;
	
	if(dchan.HiLo() != dchan_n.HiLo())continue;
	if(dchan.Channel() == dchan_n.Channel())continue;


	int channel = dchan.Channel();
	int channel_n = dchan_n.Channel();
	
	int diff = channel - channel_n;
	
	if(channel%8 == 0){
		
		if(std::find(diffrences_boundaryR.begin(), diffrences_boundaryR.end(), diff) != diffrences_boundaryR.end()) {
		channel_neighbor[it->first].push_back(it1->first);
		}
	}
	else if(channel%8 == 7){
	 if(std::find(diffrences_boundaryL.begin(), diffrences_boundaryL.end(), diff) != diffrences_boundaryL.end()) {
                 channel_neighbor[it->first].push_back(it1->first);
		}
	}
	else
	 if(std::find(diffrences.begin(), diffrences.end(), abs(diff)) != diffrences.end()) {
                 channel_neighbor[it->first].push_back(it1->first);
		}
       	}
     }

}

//.....................................................................
// Inverse of sim::ARICHHit::GetHiLo()/GetChannel(). The block number is the
// 4-digit id [y0, x0, ay, ax] (MAPMT row/col, anode row/col). From the forward
// maps:  HiLo = 3*y0 + (2 - x0)   and   channel = (7 - ax) + 8*ay
// so:    y0 = HiLo/3, x0 = 2 - (HiLo%3), ay = channel/8, ax = 7 - (channel%8).
int ARICHDigitizer::BlockFromHiLoChannel(int hilo, int channel)
{
    int y0 = hilo / 3;
    int x0 = 2 - (hilo % 3);
    int ay = channel / 8;
    int ax = 7 - (channel % 8);
    return y0*1000 + x0*100 + ay*10 + ax;
}

//.....................................................................
// Residual map (make_residual_map.py). Objects, all optional:
//   TH2D floor        [HiLo 0..8 x DChannel 0..63]  per-event hit probability, every event
//   TH1D xrel_same    vs D [mm]: channels in the crossed MaPMT
//   TH1D xrel_other   vs D [mm]: channels in the other MaPMTs
//   TH1D xdrop_same/xdrop_other vs D: probability to drop a simulated photon hit (MC above data)
//   TH2D window_spot  [HiLo x DChannel] spot amplitude A_p;  TH1D spot_dist f(D);
//   TH1D spot_params  bin1 = HiLo that must be crossed, bin2 = gamma shape k
// D = distance between the channel's anode and the anode the charged particle entered.
// Spot: g ~ Gamma(k)/k per event (mean 1), s = min(A_p f(D), 0.95), lambda = k*((1-s)^(-1/k) - 1),
// P = 1 - exp(-lambda g)  (so <P> = s). The stored values are already divided by (1 - MC occupancy).
void ARICHDigitizer::LoadResidualMap()
{
    fRes.clear(); fResIndex.clear(); fSpotHiLo = -1;
    delete fXrelSame; fXrelSame = nullptr; delete fXrelOther; fXrelOther = nullptr; delete fSpotDist; fSpotDist = nullptr;
    delete fXdropSame; fXdropSame = nullptr; delete fXdropOther; fXdropOther = nullptr;
    delete fXrelGap; fXrelGap = nullptr;
    ClearMapmt();
    if(fResidualMapFile.empty()) return;
    std::string path = fResidualMapFile;
    if(!cet::file_exists(path)){
      const char* srcDir = getenv("CETPKG_SOURCE");
      if(srcDir) path = srcDir + std::string("/Digitization/") + fResidualMapFile;
    }
    TFile* f = TFile::Open(path.c_str(), "READ");
    if(!f || f->IsZombie()){
      mf::LogWarning("ARICHDigitizer") << "Could not open residual map " << path << "; residual injection disabled.";
      return;
    }
    auto own = [](TH1D* h, const char* n) -> TH1D* {
      if(!h) return nullptr;
      TH1D* c = (TH1D*)h->Clone(n);
      c->SetDirectory(nullptr);
      return c;
    };
    TH2D* hfloor = dynamic_cast<TH2D*>(f->Get("floor"));
    TH2D* hspot  = dynamic_cast<TH2D*>(f->Get("window_spot"));
    TH1D* par    = dynamic_cast<TH1D*>(f->Get("spot_params"));
    fXrelSame  = own(dynamic_cast<TH1D*>(f->Get("xrel_same")),  "res_xrel_same");
    fXrelOther = own(dynamic_cast<TH1D*>(f->Get("xrel_other")), "res_xrel_other");
    fSpotDist  = own(dynamic_cast<TH1D*>(f->Get("spot_dist")),  "res_spot_dist");
    fXdropSame  = own(dynamic_cast<TH1D*>(f->Get("xdrop_same")),  "res_xdrop_same");
    fXdropOther = own(dynamic_cast<TH1D*>(f->Get("xdrop_other")), "res_xdrop_other");
    fXrelGap    = own(dynamic_cast<TH1D*>(f->Get("xrel_gap")),    "res_xrel_gap");   // optional (maps from 2026-12-10)
    // per-MaPMT terms (optional)
    std::string mapmtMsg;
    if(TH2D* hx = dynamic_cast<TH2D*>(f->Get("mapmt_xrel_same"))){
      for(int hl = 0; hl < 9 && hl < hx->GetNbinsX(); ++hl){
        TH1D* row = hx->ProjectionY(Form("res_mapmt_xrel_%d", hl), hl + 1, hl + 1);
        row->SetDirectory(nullptr);
        if(row->GetMaximum() > 0.){ fMapmtXrel[hl] = row; mapmtMsg += Form(" xrel HiLo %d", hl); }
        else delete row;
      }
    }
    if(TH1D* hk = dynamic_cast<TH1D*>(f->Get("mapmt_gamma_k")))
      for(int hl = 0; hl < 9 && hl < hk->GetNbinsX(); ++hl){ const double k = hk->GetBinContent(hl + 1); if(k > 0.) fMapmtK[hl] = k; }
    if(TH1D* he = dynamic_cast<TH1D*>(f->Get("mapmt_eff")))
      for(int hl = 0; hl < 9 && hl < he->GetNbinsX(); ++hl){
        const double e = he->GetBinContent(hl + 1);
        if(e >= 0. && e <= 1.) fMapmtEff[hl] = e;
        if(fMapmtEff[hl] < 1.) mapmtMsg += Form(" eff HiLo %d = %.2f", hl, fMapmtEff[hl]);
      }
    if(hspot && par && fSpotDist){
      fSpotHiLo   = (int)std::lround(par->GetBinContent(1));
      fSpotGammaK = par->GetBinContent(2);
      if(!(fSpotGammaK > 0.)) fSpotGammaK = 1.;
    }
    art::ServiceHandle<cmap::ChannelMapService> cmap;
    arich_util::PMT pmt0 = fGeo->Geo()->GetPMT(0); // GetPosfromBlockNumber only uses geometric constants
    double sumFloor = 0.; int nSpot = 0;
    for(int hl = 0; hl < 9; ++hl) for(int ch = 0; ch < 64; ++ch){
      std::vector<float> pos = pmt0.GetPosfromBlockNumber(BlockFromHiLoChannel(hl, ch));
      if(pos.size() < 2) continue;
      cmap::DChannel dc; dc.SetDetId(geo::ARICH); dc.SetHiLo(hl); dc.SetChannel(ch);
      const double fl = hfloor ? std::min(std::max(hfloor->GetBinContent(hl + 1, ch + 1), 0.), 0.95) : 0.;
      const double sa = (fSpotHiLo >= 0 && hspot) ? std::max(hspot->GetBinContent(hl + 1, ch + 1), 0.) : 0.;
      fRes.push_back({cmap->ElectChan(dc), hl, pos[0], pos[1], fl, sa});
      fResIndex[fRes.back().echan] = fRes.size() - 1;
      sumFloor += fl; if(sa > 0.) ++nSpot;
    }
    f->Close();
    mf::LogInfo("ARICHDigitizer") << "Residual map loaded from " << path << ": floor " << sumFloor
      << " hits/event, xrel same/other/gap " << (fXrelSame ? "yes" : "no") << "/" << (fXrelOther ? "yes" : "no")
      << "/" << (fXrelGap ? "yes" : "no")
      << ", spot " << nSpot << " channels in HiLo " << fSpotHiLo << " (gamma k " << fSpotGammaK << ")"
      << ", per-MaPMT:" << (mapmtMsg.empty() ? std::string(" none") : mapmtMsg);
}

void ARICHDigitizer::ClearMapmt()
{
    for(int hl = 0; hl < 9; ++hl){ delete fMapmtXrel[hl]; fMapmtXrel[hl] = nullptr; fMapmtK[hl] = 1.; fMapmtEff[hl] = 1.; }
}

double ARICHDigitizer::HistAt(const TH1D* h, double x) const
{
    if(!h) return 0.;
    const int b = std::min(std::max(h->GetXaxis()->FindFixBin(x), 1), h->GetNbinsX());
    return h->GetBinContent(b);
}

double ARICHDigitizer::DrawGamma(double k0)
{
    // Gamma(shape k0, scale 1/k0): mean 1, variance 1/k0. Marsaglia-Tsang needs shape >= 1;
    // for k0 < 1 draw Gamma(k0+1) and multiply by U^(1/k0).
    const double k = (k0 < 1.) ? k0 + 1. : k0;
    const double d = k - 1./3., c = 1./std::sqrt(9.*d);
    double x, v, u;
    do {
      do { x = rand_gen->Gaus(0.,1.); v = 1. + c*x; } while(v <= 0.);
      v = v*v*v; u = rand_gen->Uniform(0,1);
    } while(!(u < 1. - 0.0331*x*x*x*x || std::log(u) < 0.5*x*x + d*(1. - v + std::log(v))));
    double gam = d*v;
    if(k0 < 1.) gam *= std::pow(rand_gen->Uniform(0,1), 1./k0);
    return gam/k0;
}

//.....................................................................
// Convenience: emit the leading + trailing edge for a single hit.
void ARICHDigitizer::PushPair(std::vector<rawdata::TRB3RawDigit>& out,
                              cmap::EChannel echan, double t,
                              int start_coarse_counter, bool isNoise)
{
    // ToT from the data in-time distribution (r2408: 30.3 +- 3.3 ns). The old scheme
    // (lead Gaus(0,4), trail Gaus(20,3) drawn independently) gave 20 +- 5 ns.
    const double lead_j = rand_gen->Gaus(0., fLeadJitterNs);
    double tot = rand_gen->Gaus(fToTMeanNs, fToTSigmaNs);
    if(tot < 5.) tot = 5.;   //keep trail after lead
    out.push_back(MakeDigit(echan.Board(), echan.Channel(), true,  t, start_coarse_counter, isNoise, lead_j));
    out.push_back(MakeDigit(echan.Board(), echan.Channel(), false, t, start_coarse_counter, isNoise, lead_j + tot));
}

//......................................................................

// Build the FPGA header word for a given board. ARICH uses boards 4-15, grouped
// in threes onto three TDC endpoints (0x2xx, 0x3xx, 0x4xx). The lower 4 bits is the
// position within the group. The mapping is kept as an explicit table for clarity
// and so it is easy to audit against the hardware/DAQ configuration.
uint32_t ARICHDigitizer::GetFpgaHeaderWord(int fpga_board_id)
 {
    uint32_t board = 0x000;
    if(fpga_board_id < 4 || fpga_board_id > 15){
	mf::LogWarning("ARICHDigitizer") << "Board " << fpga_board_id << " is not ARICH";
	return board;
	}
    
     else if(fpga_board_id == 4) board = (fpga_board_id << 16) | 0x200;
     else if(fpga_board_id == 5) board = (fpga_board_id << 16) | 0x201;
     else if(fpga_board_id == 6) board = (fpga_board_id << 16) | 0x202; 
     else if(fpga_board_id == 7) board = (fpga_board_id << 16) | 0x203;
     else if(fpga_board_id == 8) board = (fpga_board_id << 16) | 0x300;
     else if(fpga_board_id == 9) board = (fpga_board_id << 16) | 0x301;
     else if(fpga_board_id == 10) board = (fpga_board_id << 16) | 0x302;
     else if(fpga_board_id == 11) board = (fpga_board_id << 16) | 0x303;
     else if(fpga_board_id == 12) board = (fpga_board_id << 16) | 0x400;
     else if(fpga_board_id == 13) board = (fpga_board_id << 16) | 0x401;
     else if(fpga_board_id == 14) board = (fpga_board_id << 16) | 0x402;
     else if(fpga_board_id == 15) board = (fpga_board_id << 16) | 0x403;

     return board;

 }
//......................................................................

uint32_t ARICHDigitizer::GetTDCMeasurementWord(int channel_id, bool Leading_hit, int coarse_counter,int fine_time){

    // TRB3 TDC measurement word bit layout (32 bits):
    //   bits 22-27 : channel_id   (0-63)
    //   bit  21    : (reserved / measurement-word marker, left 0 here)
    //   bits 12-20 : fine_time     (9 bits, 0-511)
    //   bit  11    : Leading_hit   (1 = leading edge, 0 = trailing edge)
    //   bits 0-10  : coarse_counter(11 bits, 0-2047)
    // NOTE: the edge bit (11) and fine_time (12-20) are adjacent and do NOT
    // overlap; coarse_counter must stay within 11 bits (CheckPair() guarantees
    // 0-2047) or it would spill into the edge bit.
    uint32_t tdc_measurement_word = 0x000;

     if(channel_id < 0x0 || channel_id > 0x3F){
	mf::LogWarning("ARICHDigitizer") << "Channel " << channel_id << " outside range 0-63";}
    else{
	   	 tdc_measurement_word = (channel_id << 22) | (Leading_hit << 11) | (fine_time << 12) | coarse_counter;
         }
     return tdc_measurement_word;
}


//......................................................................

// Resolve a (coarse_counter, epoch) pair so the coarse counter is in range.
//   .first  = coarse counter (must end up in 0-2047)
//   .second = epoch word
// A negative coarse counter means the hit falls in the *previous* epoch, so we
// wrap it back into [0,2047] (2048 - |x|) and drop the epoch to 0. A
// non-negative coarse counter stays in the current epoch (1).
// LIMITATION: this only handles a single epoch boundary crossing. Coarse values
// below -2048 (or above 2047) are not handled and would need a multi-epoch
// counter here.
std::pair<int,uint32_t> ARICHDigitizer::CheckPair(std::pair<int,uint32_t> course_epoch){

	if (course_epoch.first < 0){
                course_epoch.second = 0x0;
                course_epoch.first = 2048 - abs(course_epoch.first);}
        else course_epoch.second = 0x1;

	return course_epoch;
}
//......................................................................
//Checks if the board and channels ids match those of know dead channels
bool ARICHDigitizer::isDead(emph::cmap::EChannel echan){
     return (echan.Board() == 14 && echan.Channel() == 28) || (echan.Board() == 7 && echan.Channel() == 2);
};
//......................................................................

void ARICHDigitizer::produce(art::Event& evt)
  { 

    art::Handle< std::vector<sim::ARICHHit> > arichHits;
    art::ServiceHandle<cmap::ChannelMapService> cmap;

   try {
    evt.getByLabel(fG4Label,arichHits);
   }
   catch(...) {
    mf::LogWarning("ARICHDigitizer") << "No ARICHHits found!";
  }

    std::unique_ptr<std::vector<rawdata::TRB3RawDigit> > ArichRawD(new std::vector<rawdata::TRB3RawDigit>);

    // If the collection is missing/invalid, getByLabel above leaves the handle
    // unusable. Dereferencing it below would be undefined behaviour, so bail out
    // early and still put an (empty) product into the event so downstream
    // modules don't choke on a missing product.
    if (!arichHits.isValid()) {
      evt.put(std::move(ArichRawD),"ARICH");
      return;
    }

    //epoch counter is 10 microsec long (or 2048 coarses), we can set it to 1 (to allow ref time to be ~100 coarse counts delayed)
    int start_coarse_counter = (int)rand_gen->Uniform(0,2048);  


   std::map<int,double> RefTime; 

    //Get fake reference time one for each FPGA bord
    //we can set it to zero and shift everything else
    for(int fpga_number = 4; fpga_number< 16; fpga_number++){
	
       uint32_t fpga_header_word = GetFpgaHeaderWord(fpga_number);
       uint32_t tdc_header_word = 0x0;

       // Reference fine time is FIXED at the top of the range, so the reference
       // sits exactly on a coarse-counter edge and MakeDigit() can express each
       // hit's sub-coarse remainder relative to it. It used to be a flat
       // Uniform(0,511), which put an uncorrelated ~+-2.8 ns offset on the
       // reference of every board, on top of the same smear on every hit.
       int fine_time_ref = kTrb3FineRef;
       uint32_t tdc_measurement_word = GetTDCMeasurementWord(0, true, start_coarse_counter, fine_time_ref); //for channel 0, leading or traling doesn't matter so just set true
       
       uint32_t tdc_epoch_word  =0x1; //setting it to one will allow neg true hits values (in previuos epoch)
       uint64_t fragmentTimestamp = 0x0; 

       rawdata::TRB3RawDigit reference_dig(fpga_header_word, tdc_header_word,tdc_epoch_word,tdc_measurement_word,fragmentTimestamp);
       
       if (RefTime.find(reference_dig.GetBoardId())==RefTime.end()) {
          RefTime[reference_dig.GetBoardId()] = reference_dig.GetFinalTime();}

	 ArichRawD->push_back(reference_dig);
    } 
          

      cmap::EChannel echan;
      cmap::DChannel dchan;
      echan.SetBoardType(cmap::TRB3);
      dchan.SetDetId(geo::ARICH);
 
      nhits_sim =0;
      nhits_noise=0;

      // Real data almost always has at most one hit per sensor per event; we track
      // which electronics channels are already used to enforce that.
      std::vector<cmap::EChannel> used_echan;

      // Real (physics) hits placed this event, as (channel, coarse-time). Used below
      // to seed cross-talk on neighbouring channels.
      std::vector<std::pair<cmap::EChannel,double>> realHits;

      bool   crossed   = false;   //a charged (non-electron) particle crossed the photodetector plane
      bool   crossGap  = false;   //... between MaPMTs (no anode entered): gap profile, no same-tube terms
      int    crossHiLo = -1;      //MaPMT of the crossed anode (-1 for a gap crossing)
      double crossTime = 0.;      //its time (coarse units): crossing-related light is prompt
      double crossX = 0., crossY = 0.; //TRUE crossing point (mm, ARICH frame = GetPosfromBlockNumber's)


      // Pre-pass: where a charged (non-electron) particle crossed the photodetector plane. The residual map's
      // crossing profiles, spot and thinning are functions of the distance from this POINT (since 2026-12-10;
      // before, from the crossed anode's centre, which could not tell which neighbour is nearest).
      //   1. first wavelength==0 ARICHHit (particle entering an anode; the first = the beam particle): its
      //      G4 position (global, entry into the anode) minus the ARICH centre;
      //   2. otherwise the first plane-crossing marker (wavelength < 0, block -1; ARICHHitAction): crossing
      //      in a gap between MaPMTs -> xrel_gap for every channel, other-MaPMT thinning, no spot.
      if(!fRes.empty()){
        const TVector3 ac = fGeo->Geo()->GetARICHCenrterPos();
        for(size_t i = 0; i < arichHits->size(); i++){
          sim::ARICHHit ah = (*arichHits)[i];
          if(ah.GetWavelength() != 0. || ah.GetTime()*1e9 > 1000) continue;
          const int hl = ah.GetHiLo();
          std::vector<float> cp = fGeo->Geo()->GetPMT(0).GetPosfromBlockNumber(BlockFromHiLoChannel(hl, ah.GetChannel()));
          if(cp.size() < 2) continue;
          crossed = true; crossHiLo = hl; crossTime = ah.GetTime()*1e9/5.;
          crossX = ah.GetPosx() - ac.X(); crossY = ah.GetPosy() - ac.Y();
          // frame check: the entry point must lie on its own anode (6 mm pixels); fall back to the centre if not
          if(std::hypot(crossX - cp[0], crossY - cp[1]) > 6.){
            if(fNCrossCheckBad++ < 5)
              mf::LogWarning("ARICHDigitizer") << "anode-crossing point (" << crossX << ", " << crossY
                << ") is " << std::hypot(crossX - cp[0], crossY - cp[1]) << " mm from its anode centre ("
                << cp[0] << ", " << cp[1] << "): frame mismatch? using the anode centre";
            crossX = cp[0]; crossY = cp[1];
          }
          break;
        }
        if(!crossed){
          for(size_t i = 0; i < arichHits->size(); i++){
            sim::ARICHHit ah = (*arichHits)[i];
            if(!(ah.GetWavelength() < 0.) || ah.GetTime()*1e9 > 1000) continue;
            crossed = true; crossGap = true; crossHiLo = -1; crossTime = ah.GetTime()*1e9/5.;
            crossX = ah.GetPosx() - ac.X(); crossY = ah.GetPosy() - ac.Y();
            // off the 3x3 array (|x|,|y| > 78 mm + margin): no tube to light, treat as not crossed
            if(std::fabs(crossX) > 80. || std::fabs(crossY) > 80.) { crossed = false; crossGap = false; }
            break;
          }
        }
      }
      const bool spotOn = crossed && crossHiLo == fSpotHiLo && fSpotDist;

      for(size_t i = 0; i < arichHits->size(); i++){
	
	 sim::ARICHHit arichhit = (*arichHits)[i];
	 if(arichhit.GetWavelength() < 0.) continue;   // G4 plane-crossing marker (block -1): crossing info only
	 int blockID = arichhit.GetBlockNumber();
	 const arich_util::PMT& mpmt= fGeo->Geo()->FindPMTByBlockNumber(blockID);
	 double wavelength =  arichhit.GetWavelength()/1e6;  // in mm 	

	 if(fFillTree)wls.push_back(wavelength*1e6);

	 //filter hits that are later than 1 microsec (expected ~ 11 ns)
	 if(arichhit.GetTime() *1e9 > 1000)continue;

	 //check wavelenght and QE
	 //wavelenght == 0 is used for charged particles transversing the anodes 
	 //so far these wl == 0 are always on, can be change to use rand_gen with probability P
	  
	 if(wavelength != 0. && !mpmt.ifDet(wavelength))continue; //check if PMT can detected that photon			
	 
	 if(fFillTree)wls_qe.push_back(wavelength*1e6);
	
	 //Get echannel information from detector channels  
	 int HiLo = arichhit.GetHiLo();  
	 int channel = arichhit.GetChannel();
         dchan.SetHiLo(HiLo);
	 dchan.SetChannel(channel);
 	 echan = cmap->ElectChan(dchan);

	 //Get time information, in coarse-counter units. Keep the fractional part:
	 //the old (int) cast quantised every photon onto the same 5 ns coarse bin,
	 //erasing the true arrival-time spread across the ring.
	 double time =  (arichhit.GetTime() * 1e9)/5.;
	 //real data only has one hit per channel per event (almost all the time)
	 //check if a channel has already been used,
	 //	 if not -> great
	 //	 if yes -> small probability to reuse it 
	 //std::cout << "real hit time " << time << std::endl;
	 // The channel is claimed (used_echan) only when a digit is actually made, i.e. AFTER the
	 // dead/low-eff/dropout/thinning vetoes below. Claiming it first (as before 2026-12-10) made the
	 // dropout per CHANNEL: a pixel with many photoelectrons (crossed anode + window light around it)
	 // fired with only 1-HitDropout = 0.74, and a dropped channel also blocked the residual map from
	 // filling it. Data fires those pixels at ~0.99 (r2408/r2514, 0-4 mm from the track); now a pixel
	 // with n photons fires with 1-HitDropout^n. Single-photon (ring) pixels are unchanged.
	 if(find(used_echan.begin(), used_echan.end(), echan) != used_echan.end())continue;

	 //dead channels
         if(isDead(echan))continue;

	 //Low efficiency region, allow for some digits to be make
	 if(echan.Board() == 5 &&  echan.Channel() <= 16 && rand_gen->Uniform(0,1) > 0.003)continue; //data low eff region

	// random photo-detection dropout (stand-in for per-pixel efficiency corrections).
	// Was 0.55, tuned on data decoded with the column-pair-swapped channel map; with the
	// fixed map (2026-12-07) data ring yield is 1.65x the 0.55 MC -> 1-0.45*1.65 = 0.26.
	// Photons only: the charged particle crossing the anode (wavelength == 0) is always on.
	if(wavelength != 0. && rand_gen->Uniform(0,1) < fHitDropout)continue;

	// per-MaPMT photon efficiency (residual map mapmt_eff; data: HiLo 6 ~0.3 of the MC ring light).
	// Photons only; cross-talk follows automatically since only surviving hits seed it.
	if(wavelength != 0. && HiLo >= 0 && HiLo < 9 && fMapmtEff[HiLo] < 1. && rand_gen->Uniform(0,1) > fMapmtEff[HiLo])continue;

	// residual-map thinning of photon hits where the MC is above data (relative to the crossed anode);
	// spot channels are left to the spot model, as when the map was measured
	if(crossed && wavelength != 0. && (fXdropSame || fXdropOther)){
	  auto ri = fResIndex.find(echan);
	  if(ri != fResIndex.end()){
	    const ResChan& rc = fRes[ri->second];
	    if(!(spotOn && rc.spotAmp > 0.)){
	      const double D  = std::hypot(rc.x - crossX, rc.y - crossY);
	      const double pd = HistAt(rc.hilo == crossHiLo ? fXdropSame : fXdropOther, D);
	      if(pd > 0. && rand_gen->Uniform(0,1) < pd) continue;
	    }
	  }
	}

	used_echan.push_back(echan);   //one digit per channel per event (claimed here, see above)
	nhits_sim++;
	//Make the TRB3 raw digit
	PushPair(*ArichRawD, echan, time, start_coarse_counter, false);

	realHits.emplace_back(echan, time); //remember this hit so we can add cross-talk to its neighbours

   } //end loop over simulated hits
 
   // ============================ IN-PEAK NOISE ============================
   // Gated by IncludeNoise so the digitizer can be run "clean" for studies.
   //   (a) cross-talk         - induced on neighbours of real hits, coincident with them.
   //   (b) data-driven residual (ResidualMapFile) - everything else data has and the MC lacks,
   //       including the data's in-time noise (there is no separate dark-count model).
   if(fIncludeNoise){

     // (a) CROSS-TALK -------------------------------------------------------
     // A real hit can induce a hit on a neighbouring anode of the SAME mPMT
     // (FillNeighborMap already restricts neighbours to identical HiLo). The paper 
	 // [https://arxiv.org/pdf/1506.04302] value for these MAPMTs is ~7% total into 
	 // the neighbours, so fXTalkProb is the total probability and we split it evenly
	 // over the neighbours. Treated as correlated (not Poisson). The induced hit is 
	 // placed coincident with its parent: MakeDigit applies the same trigger delay to
	 // noise and physics hits, so t = parent's t (do NOT subtract fTriggerDelayNs again,
	 // that puts the hit one delay early, at ~-545 ns, outside the signal window).
	   
     for(const auto& rh : realHits){
       auto nb = channel_neighbor.find(rh.first);
       if(nb == channel_neighbor.end() || nb->second.empty()) continue;
       double prob = fXTalkProb; 
       for(const cmap::EChannel& nch : nb->second){
	 if(find(used_echan.begin(), used_echan.end(), nch) != used_echan.end())continue;
         if(isDead(nch))continue;
         if(rand_gen->Uniform(0,1) >= prob) continue;
         double t = rh.second; 
	 //std::cout << "time noise xtalk " << t << std::endl;
         PushPair(*ArichRawD, nch, t, start_coarse_counter, true);
	nhits_noise++;
       }
     }

     // (b) DATA-DRIVEN RESIDUAL --------------------------------------------
     // Per channel, independent chances from the floor, the crossing-relative profile and the window
     // spot (shared per-event gamma factor); at most one hit per channel. Crossing-related hits are
     // coincident with the crossing, floor hits are spread like dark counts. Not fed to cross-talk:
     // the map is the measured data-MC excess, which already contains it.
     if(!fRes.empty()){
       const double g = spotOn ? DrawGamma(fSpotGammaK) : 0.;
       // per-MaPMT extra light in the crossed MaPMT (anode crossings only, not gaps), own gamma intensity
       const TH1D* mx = (crossed && !crossGap && crossHiLo >= 0 && crossHiLo < 9) ? fMapmtXrel[crossHiLo] : nullptr;
       const double kx = mx ? fMapmtK[crossHiLo] : 1.;
       const double gx = mx ? DrawGamma(kx) : 0.;
       for(const auto& rc : fRes){
         const cmap::EChannel& nch = rc.echan;
         if(find(used_echan.begin(), used_echan.end(), nch) != used_echan.end())continue;
         if(isDead(nch))continue;
         bool fire = false; double t = 0.;
         if(crossed){
           const double D = std::hypot(rc.x - crossX, rc.y - crossY);
           if(spotOn && rc.spotAmp > 0.){
             const double sv  = std::min(rc.spotAmp*HistAt(fSpotDist, D), 0.95);
             const double lam = fSpotGammaK*(std::pow(1. - sv, -1./fSpotGammaK) - 1.);
             if(rand_gen->Uniform(0,1) < 1. - std::exp(-lam*g)){ fire = true; t = crossTime; }
           }
           if(!fire && !(spotOn && rc.spotAmp > 0.)){   // spot channels: spot model only
             const double px = HistAt(crossGap ? (fXrelGap ? fXrelGap : fXrelOther)
                                               : (rc.hilo == crossHiLo ? fXrelSame : fXrelOther), D);
             if(px > 0. && rand_gen->Uniform(0,1) < px){ fire = true; t = crossTime; }
           }
           if(!fire && mx && rc.hilo == crossHiLo && !(spotOn && rc.spotAmp > 0.)){
             const double sv  = std::min(HistAt(mx, D), 0.95);
             if(sv > 0.){
               const double lam = kx*(std::pow(1. - sv, -1./kx) - 1.);
               if(rand_gen->Uniform(0,1) < 1. - std::exp(-lam*gx)){ fire = true; t = crossTime; }
             }
           }
         }
         // floor: beam-correlated diffuse light + hot channels (data events with no particle in the ARICH
         // have ~no in-time hits), so only in events with simulated ARICH activity
         if(!fire && (crossed || nhits_sim > 0) && rc.floor > 0. && rand_gen->Uniform(0,1) < rc.floor){ fire = true; t = rand_gen->Gaus(1.5,0.5); }
         if(!fire) continue;
         used_echan.push_back(nch);
         PushPair(*ArichRawD, nch, t, start_coarse_counter, true);
         nhits_noise++;
       }
     }
   }

    evt.put(std::move(ArichRawD),"ARICH");
   
    if(fFillTree){fTest->Fill(); wls.clear();wls_qe.clear();}
     
   } //end ARICHDigitizer::produce()

} // end namespace emph

DEFINE_ART_MODULE(emph::ARICHDigitizer)

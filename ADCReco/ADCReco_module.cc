////////////////////////////////////////////////////////////////////////
/// \brief   Producer module to create ADC objects from raw data and 
///          store them in the art output file
/// \author  $Author: jmirabit $
////////////////////////////////////////////////////////////////////////
// C/C++ includes
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <map>
#include <string>
#include <thread>
#include <vector>

// ROOT includes
#include "TFile.h"
#include "TH1F.h"
#include "TH2F.h"
#include "TProfile.h"
#include "TTree.h"

// Framework includes
#include "art/Framework/Core/EDProducer.h"
#include "art/Framework/Core/ModuleMacros.h"
#include "art/Framework/Principal/Event.h"
#include "art/Framework/Principal/Handle.h"
#include "art_root_io/TFileService.h"
#include "art/Framework/Services/Registry/ServiceHandle.h"
#include "canvas/Persistency/Common/Ptr.h"
#include "canvas/Persistency/Common/PtrVector.h"
#include "messagefacility/MessageLogger/MessageLogger.h"

// EMPHATICSoft includes
#include "ChannelMap/service/ChannelMapService.h"
#include "Geometry/DetectorDefs.h"
#include "RawData/WaveForm.h"
#include "RecoBase/ADC.h"
#include "SignalTime/SignalTime.h"
#include "ADCUtils/ADCUtils.h"


using namespace emph;

namespace emph {
  
  ///
  class ADCReco : public art::EDProducer {
  public:
    explicit ADCReco(fhicl::ParameterSet const& pset); // Required! explicit tag tells the compiler this is not a copy constructor
    ~ADCReco();
    
    // Optional, read/write access to event
    void produce(art::Event& evt);
    
    // Optional use if you have histograms, ntuples, etc you want around for every event
    void beginJob();
    //void endRun(art::Run const&);
    //      void endSubRun(art::SubRun const&);
    void endJob();
    
  private:
    void GetADC(art::Handle< std::vector<emph::rawdata::WaveForm> > &,std::unique_ptr<std::vector<rb::ADC>> & ADCs, const int&, const int&, const int&,
                const emph::geo::DetectorType&, const bool& anchor = false, const int& anchorChan = -1);
    int  FindAnchorTime(art::Handle< std::vector<emph::rawdata::WaveForm> > &, const int& slopeMin,
                        const int& anchorChan);

    void DumpWaveform(const emph::rawdata::WaveForm&, const emph::adcu::ADCUtils&,
                      const emph::geo::DetectorType&);
    bool IsDumped(const emph::geo::DetectorType&) const;

    art::ServiceHandle<emph::cmap::ChannelMapService> cmap;
    emph::st::SignalTime stmap;

    unsigned int fRun;
    unsigned int fSubrun;
    unsigned int fNEvents;
    int event;
    int Trigger_low, Trigger_high;
    int GasCkov_low, GasCkov_high;
    int BACkov_low, BACkov_high;
    int LGCalo_low, LGCalo_high;
    int T0_low, T0_high;
    
    // Minimum |dADC/dtick| for the charge window to be timed off the waveform
    // instead of the SignalTime map.  0 = map only (the historical behaviour).
    int Trigger_slopemin, GasCkov_slopemin, BACkov_slopemin, LGCalo_slopemin, T0_slopemin;

    // BACkov: all six PMTs sit on one V1720 board and see the same particle at
    // the same time, but only large pulses pass slopemin.  With BACkov_anchor
    // on, a channel with no edge of its own integrates at the hit time of the
    // reference channel (BACkov_anchorchan, detector channel, default the
    // high-index PMT which always has a large pulse), or of the other
    // self-timed channels, instead of falling back to the SignalTime map.
    bool BACkov_anchor;
    int  BACkov_anchorchan;

    // --- raw-waveform diagnostics ---
    static constexpr int kMaxWvfm = 48;   ///< V1720 channels in the crate (6 boards x 8)
    static constexpr int kMaxSamp = 128;  ///< max samples we store (readout is 108)

    bool                     fDumpWaveforms;  ///< master switch for everything below
    std::vector<std::string> fDumpDetectors;  ///< detector names to dump ("all" = every one)
    int                      fNWvfmEvents;    ///< also save single-event histos for this many events
    bool                     fWvfmTreeOn;     ///< fill V1720WvfmTree

    TTree* fWvfmTree;
    int    fWRun, fWSubrun, fWEvent, fWNWvfm;
    int    fWDet[kMaxWvfm], fWBoard[kMaxWvfm], fWChan[kMaxWvfm];
    int    fWIndex[kMaxWvfm], fWDetChan[kMaxWvfm], fWNSamp[kMaxWvfm];
    int    fWExpTime[kMaxWvfm], fWHitTime[kMaxWvfm], fWSelfTimed[kMaxWvfm];
    int    fWPeakADC[kMaxWvfm], fWPeakTDC[kMaxWvfm];
    float  fWBaseline[kMaxWvfm], fWTime[kMaxWvfm], fWCharge[kMaxWvfm];
    float  fWWvfm[kMaxWvfm][kMaxSamp];
    std::map<int,TProfile*> fAvgWvfm;        ///< mean shape, keyed by V1720 index

  };

  //.......................................................................
  
  ADCReco::ADCReco(fhicl::ParameterSet const& pset)
    : EDProducer(pset),
    Trigger_low (pset.get<int>("Trigger_low",0)),
    Trigger_high (pset.get<int>("Trigger_high",0)),
    GasCkov_low (pset.get<int>("GasCkov_low",0)),
    GasCkov_high (pset.get<int>("GasCkov_high",0)),
    BACkov_low (pset.get<int>("BACkov_low",0)),
    BACkov_high (pset.get<int>("BACkov_high",0)),
    LGCalo_low (pset.get<int>("LGCalo_low",0)),
    LGCalo_high (pset.get<int>("LGCalo_high",0)),
    T0_low (pset.get<int>("T0_low",0)),
    T0_high (pset.get<int>("T0_high",0)),
    Trigger_slopemin (pset.get<int>("Trigger_slopemin",0)),
    GasCkov_slopemin (pset.get<int>("GasCkov_slopemin",0)),
    BACkov_slopemin (pset.get<int>("BACkov_slopemin",0)),
    LGCalo_slopemin (pset.get<int>("LGCalo_slopemin",0)),
    T0_slopemin (pset.get<int>("T0_slopemin",0)),
    BACkov_anchor (pset.get<bool>("BACkov_anchor",false)),
    BACkov_anchorchan (pset.get<int>("BACkov_anchorchan",5)),
    fDumpWaveforms (pset.get<bool>("DumpWaveforms",false)),
    fDumpDetectors (pset.get<std::vector<std::string>>("DumpDetectors",
                                                       std::vector<std::string>{"all"})),
    fNWvfmEvents   (pset.get<int> ("NWvfmEvents",20)),
    fWvfmTreeOn    (pset.get<bool>("WvfmTree",true)),
    fWvfmTree(0)
  {

    this->produces< std::vector<rb::ADC>>(emph::geo::DetInfo::Name(emph::geo::Trigger));
    this->produces< std::vector<rb::ADC>>(emph::geo::DetInfo::Name(emph::geo::GasCkov));
    this->produces< std::vector<rb::ADC>>(emph::geo::DetInfo::Name(emph::geo::BACkov));
    this->produces< std::vector<rb::ADC>>(emph::geo::DetInfo::Name(emph::geo::LGCalo));
    this->produces< std::vector<rb::ADC>>(emph::geo::DetInfo::Name(emph::geo::T0));

  }

  //......................................................................
  
  ADCReco::~ADCReco()
  {
    //======================================================================
    // Clean up any memory allocated by your module
    //======================================================================
  }

  //......................................................................

  void ADCReco::beginJob()
  {
    fNEvents=0;

    if (fDumpWaveforms && fWvfmTreeOn) {
      art::ServiceHandle<art::TFileService> tfs;
      fWvfmTree = tfs->make<TTree>("V1720WvfmTree","V1720 raw waveforms and charge windows");
      fWvfmTree->Branch("run",      &fWRun,      "run/I");
      fWvfmTree->Branch("subrun",   &fWSubrun,   "subrun/I");
      fWvfmTree->Branch("event",    &fWEvent,    "event/I");
      fWvfmTree->Branch("nwvfm",    &fWNWvfm,    "nwvfm/I");
      fWvfmTree->Branch("det",      fWDet,       "det[nwvfm]/I");
      fWvfmTree->Branch("board",    fWBoard,     "board[nwvfm]/I");
      fWvfmTree->Branch("chan",     fWChan,      "chan[nwvfm]/I");
      fWvfmTree->Branch("v1720index",fWIndex,    "v1720index[nwvfm]/I");
      fWvfmTree->Branch("detchan",  fWDetChan,   "detchan[nwvfm]/I");
      fWvfmTree->Branch("nsamp",    fWNSamp,     "nsamp[nwvfm]/I");
      fWvfmTree->Branch("exptime",  fWExpTime,   "exptime[nwvfm]/I");
      fWvfmTree->Branch("hittime",  fWHitTime,   "hittime[nwvfm]/I");
      // selftimed: 1 = own edge, 2 = anchored to the detector's hit time, 0 = map window
      fWvfmTree->Branch("selftimed",fWSelfTimed, "selftimed[nwvfm]/I");
      fWvfmTree->Branch("peakadc",  fWPeakADC,   "peakadc[nwvfm]/I");
      fWvfmTree->Branch("peaktdc",  fWPeakTDC,   "peaktdc[nwvfm]/I");
      fWvfmTree->Branch("baseline", fWBaseline,  "baseline[nwvfm]/F");
      fWvfmTree->Branch("time",     fWTime,      "time[nwvfm]/F");
      fWvfmTree->Branch("charge",   fWCharge,    "charge[nwvfm]/F");
      fWvfmTree->Branch("wvfm",     fWWvfm,      Form("wvfm[nwvfm][%d]/F",kMaxSamp));
    }
  } 
  //......................................................................
  
  void ADCReco::endJob()
  {
  }
  
  //......................................................................
  bool ADCReco::IsDumped(const emph::geo::DetectorType& det) const
  {
    if (!fDumpWaveforms) return false;
    const std::string name = emph::geo::DetInfo::Name(det);
    for (size_t i=0; i<fDumpDetectors.size(); ++i)
      if (fDumpDetectors[i] == "all" || fDumpDetectors[i] == name) return true;
    return false;
  }

  //......................................................................
  // One waveform into the diagnostic tree, alongside the window ADCUtils used
  // for it.  A charge that comes out at the pedestal is either a channel with
  // no pulse or a window sitting off the pulse, and only the samples tell the
  // two apart.
  void ADCReco::DumpWaveform(const emph::rawdata::WaveForm& wvfm,
                             const emph::adcu::ADCUtils& au,
                             const emph::geo::DetectorType& det)
  {
    if (fWNWvfm >= kMaxWvfm) return;
    const int i = fWNWvfm;

    emph::cmap::EChannel echan;
    echan.SetBoardType(emph::cmap::V1720);
    echan.SetBoard(wvfm.Board());
    echan.SetChannel(wvfm.Channel());
    emph::cmap::DChannel dchan = cmap->DetChan(echan);

    int nsamp = int(wvfm.NADC());
    if (nsamp > kMaxSamp) nsamp = kMaxSamp;

    fWDet[i]       = int(det);
    fWBoard[i]     = wvfm.Board();
    fWChan[i]      = wvfm.Channel();
    fWIndex[i]     = au.V1720Index();
    fWDetChan[i]   = dchan.Channel();
    fWNSamp[i]     = nsamp;
    fWExpTime[i]   = int(au.ExpectedTime());
    fWHitTime[i]   = au.HitTime();
    fWSelfTimed[i] = au.IsSelfTimed() ? 1 : (au.IsAnchored() ? 2 : 0);
    fWPeakADC[i]   = wvfm.PeakADC();
    fWPeakTDC[i]   = wvfm.PeakTDC();
    fWBaseline[i]  = au.Baseline();
    fWTime[i]      = au.Time();
    fWCharge[i]    = au.Charge();

    for (int j=0; j<kMaxSamp; ++j) fWWvfm[i][j] = 0.;

    art::ServiceHandle<art::TFileService> tfs;
    char hname[128];

    TProfile*& pf = fAvgWvfm[fWIndex[i]];
    if (!pf) {
      sprintf(hname,"AvgWvfm_%s_%d",emph::geo::DetInfo::Name(det).c_str(),fWDetChan[i]);
      pf = tfs->make<TProfile>(hname,
                               Form("Mean waveform, %s channel %d (V1720 index %d);sample (4 ns each);ADC",
                                    emph::geo::DetInfo::Name(det).c_str(),fWDetChan[i],fWIndex[i]),
                               108,0,108);
    }

    for (int j=0; j<nsamp; ++j) {
      float adc = float(wvfm.ADC(j));
      fWWvfm[i][j] = adc;
      pf->Fill(j,adc);
    }

    // single-event waveforms, for eyeballing the first few events
    if (fNWvfmEvents > 0 && fNEvents <= (unsigned int)fNWvfmEvents) {
      sprintf(hname,"Wvfm_r%u_s%u_e%d_%s_ch%d",fRun,fSubrun,fWEvent,
              emph::geo::DetInfo::Name(det).c_str(),fWDetChan[i]);
      TH1F* h = tfs->make<TH1F>(hname,
                                Form("Run %u subrun %u event %d, %s channel %d;sample (4 ns each);ADC",
                                     fRun,fSubrun,fWEvent,emph::geo::DetInfo::Name(det).c_str(),fWDetChan[i]),
                                nsamp,0,nsamp);
      for (int j=0; j<nsamp; ++j) h->SetBinContent(j+1,fWWvfm[i][j]);
    }

    ++fWNWvfm;
  }

  //......................................................................
  // Common hit sample of a multi-PMT detector: the reference channel's own
  // edge if it has one, else the median of the channels that do, else -1
  // (nothing crossed: every channel keeps the map window and its pedestal).
  int ADCReco::FindAnchorTime(art::Handle< std::vector<emph::rawdata::WaveForm> > & wvfmH,
                              const int& slopeMin, const int& anchorChan)
  {
    const emph::adcu::ADCUtils au;   // only CalcTimeSample is used: raw samples, no map
    emph::cmap::EChannel echan;
    echan.SetBoardType(emph::cmap::V1720);

    std::vector<int> times;
    for (size_t idx=0; idx < wvfmH->size(); ++idx) {
      const rawdata::WaveForm& wvfm = (*wvfmH)[idx];
      const int ts = au.CalcTimeSample(wvfm, slopeMin);
      if (ts < 0) continue;
      echan.SetBoard(wvfm.Board());
      echan.SetChannel(wvfm.Channel());
      if (cmap->DetChan(echan).Channel() == anchorChan) return ts;
      times.push_back(ts);
    }
    if (times.empty()) return -1;
    std::sort(times.begin(), times.end());
    return times[(times.size()-1)/2];
  }

  //......................................................................
  void ADCReco::GetADC(art::Handle< std::vector<emph::rawdata::WaveForm> > & wvfmH, std::unique_ptr<std::vector<rb::ADC>> & ADCs, const int& tlow, const int& thigh, const int& slopeMin, const emph::geo::DetectorType& det, const bool& anchor, const int& anchorChan)
  {
    const bool dump = this->IsDumped(det);

    const int anchorTime = (anchor && slopeMin > 0 && !wvfmH->empty())
                           ? this->FindAnchorTime(wvfmH, slopeMin, anchorChan) : -1;

    emph::cmap::FEBoardType boardType = emph::cmap::V1720;
    emph::cmap::EChannel echan;
    echan.SetBoardType(boardType);
    event = fNEvents;
    if (!wvfmH->empty()) {
	  for (size_t idx=0; idx < wvfmH->size(); ++idx) {
	    const rawdata::WaveForm wvfm = (*wvfmH)[idx];
        const emph::adcu::ADCUtils ADCUtil(wvfm,stmap,tlow,thigh,slopeMin,anchorTime);

        //Set baseline,charge, and time
        int board = wvfm.Board();
        int chan = wvfm.Channel();
        float bl = ADCUtil.Baseline();
        float t = ADCUtil.Time();
        float q = ADCUtil.Charge();

        //Create object and store BACkov Charge and PID results
        rb::ADC ADC;
        ADC.SetBoard(board);
        ADC.SetChan(chan);
        ADC.SetBaseline(bl);
        ADC.SetTime(t);
        ADC.SetCharge(q);

        ADCs->push_back(ADC);

        if (dump) this->DumpWaveform(wvfm,ADCUtil,det);
	  }  
    }
  }
 
  //......................................................................
  void ADCReco::produce(art::Event& evt)
  { 
    ++fNEvents;
    fRun = evt.run();
    fSubrun = evt.subRun();
    if(!stmap.IsTimeMapLoaded()) stmap.LoadMap(fRun);

    std::vector<std::string> detNames;
    detNames.push_back(emph::geo::DetInfo::Name(emph::geo::Trigger));
    detNames.push_back(emph::geo::DetInfo::Name(emph::geo::GasCkov));
    detNames.push_back(emph::geo::DetInfo::Name(emph::geo::BACkov));
    detNames.push_back(emph::geo::DetInfo::Name(emph::geo::LGCalo));
    detNames.push_back(emph::geo::DetInfo::Name(emph::geo::T0));

    std::unique_ptr<std::vector<rb::ADC>> ADCv_Trig(new std::vector<rb::ADC>);
    std::unique_ptr<std::vector<rb::ADC>> ADCv_GC(new std::vector<rb::ADC>);
    std::unique_ptr<std::vector<rb::ADC>> ADCv_BAC(new std::vector<rb::ADC>);
    std::unique_ptr<std::vector<rb::ADC>> ADCv_LGC(new std::vector<rb::ADC>);
    std::unique_ptr<std::vector<rb::ADC>> ADCv_T0(new std::vector<rb::ADC>);

    fWRun = fRun; fWSubrun = fSubrun; fWEvent = (int)evt.event();
    fWNWvfm = 0;

    for (int i=0; i<emph::geo::NDetectors; ++i) {
        std::string labelStr = "raw:" + emph::geo::DetInfo::Name(emph::geo::DetectorType(i));
        art::Handle< std::vector<emph::rawdata::WaveForm> > wfHandle;
        try {
            evt.getByLabel(labelStr, wfHandle);

            if (!wfHandle->empty()) {
                if (i == emph::geo::Trigger) GetADC(wfHandle, ADCv_Trig, Trigger_low, Trigger_high, Trigger_slopemin, emph::geo::Trigger);
                if (i == emph::geo::GasCkov) GetADC(wfHandle, ADCv_GC, GasCkov_low, GasCkov_high, GasCkov_slopemin, emph::geo::GasCkov);
                if (i == emph::geo::BACkov)  GetADC(wfHandle, ADCv_BAC, BACkov_low, BACkov_high, BACkov_slopemin, emph::geo::BACkov,
                                                     BACkov_anchor, BACkov_anchorchan);
                if (i == emph::geo::LGCalo)  GetADC(wfHandle, ADCv_LGC, LGCalo_low, LGCalo_high, LGCalo_slopemin, emph::geo::LGCalo);
                if (i == emph::geo::T0)      GetADC(wfHandle, ADCv_T0, T0_low, T0_high, T0_slopemin, emph::geo::T0);
            }
        }
        catch(...) {
        }
    }

    if (fWvfmTree && fWNWvfm > 0) fWvfmTree->Fill();

    //evt.put(std::move(ADCv_Trig));
    evt.put(std::move(ADCv_Trig), detNames[0]);
    evt.put(std::move(ADCv_GC),   detNames[1]);
    evt.put(std::move(ADCv_BAC),  detNames[2]);
    evt.put(std::move(ADCv_LGC),  detNames[3]);
    evt.put(std::move(ADCv_T0),   detNames[4]);

  }

  } // end namespace emph

DEFINE_ART_MODULE(emph::ADCReco)

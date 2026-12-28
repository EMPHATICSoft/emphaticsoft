///////////////////////////////////////////////////////////////////////
//  \brief   A producer module for creating incident beam particles.  
//           The particle type, momentum, momentum and spacial distributions
//           are controlled through the fhicl configuration.
//  \author  jpaley@fnal.gov
//
//////////////////////////////////////////////////////////////////////

#include <climits>
#include "art/Framework/Core/FileBlock.h"
#include "art/Framework/Core/ProductRegistryHelper.h"
#include "art/Framework/Principal/EventPrincipal.h"
#include "art/Framework/Principal/RunPrincipal.h"
#include "art/Framework/Principal/SubRunPrincipal.h"
#include "art_root_io/TFileService.h"
#include "art_root_io/TFileDirectory.h"
#include "fhiclcpp/types/Atom.h"
#include "art/Framework/Core/EDProducer.h"
#include "art/Framework/Principal/Event.h"
#include "fhiclcpp/ParameterSet.h"
#include "art/Framework/Principal/Handle.h"
#include "art/Framework/Services/Registry/ServiceHandle.h"
#include "messagefacility/MessageLogger/MessageLogger.h"
#include "cetlib/search_path.h"
#include "cetlib/filesystem.h"
#include "cetlib_except/exception.h"
#include "art/Framework/Core/ModuleMacros.h"

#include "Simulation/Particle.h"
#include "SimulationBase/MCParticle.h"
#include "RunHistory/service/RunHistoryService.h"

#include "TFile.h"
#include "TRandom3.h"
#include "TDatabasePDG.h"
#include "TParticlePDG.h"
#include "TPDGCode.h"
#include "TH1D.h" 
#include "TH2D.h"
#include "TH3D.h" 
#include "TLorentzVector.h"

#include <string>
#include <vector>
#include <map> 
#include <memory> 
#include <cmath>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cstdlib>

namespace emph {

  class BeamGen : public art::EDProducer {
  public:

    explicit BeamGen(fhicl::ParameterSet const& ps);
    virtual ~BeamGen();

    void produce (art::Event& evt);
    void beginRun(art::Run& run);
    void configure(fhicl::ParameterSet const& ps);

  private:

    void        GetXYHist();
    void        GetPXYHist();
    void        GetSlicedHists(int runNum);
    void        GetPID();
    void        ReadComposition();
    void        SetComposition();
    int         PickMixPID();

    bool        fUseRunHistory;
    int         fPID;
    uint64_t    fEvtCount;
    double      fZstart;
    double      fMass;
    double      fXmax;
    double      fXmin;
    double      fYmax;
    double      fYmin;
    double      fXmean;
    double      fXsigma;
    double      fYmean;
    double      fYsigma;
    double      fPmean;
    double      fPsigma;
    double      fPMin;
    double      fPMax;
    double      fPXmax;
    double      fPXmin;
    double      fPYmax;
    double      fPYmin;
    double      fPXmean;
    double      fPXsigma;
    double      fPYmean;
    double      fPYsigma;
    
    std::string fPZDist;  
    std::string fXYDistSource;
    std::string fXYHistFile;
    std::string fXYHistName;
    std::string fPXYDistSource;
    std::string fPXYHistFile;
    std::string fPXYHistName;
    std::string fParticleType;

    // particleType "mix": optional momentum-dependent composition table
    std::string fCompositionFile;      // empty -> legacy 1/3 p / pi+ / K+ mix
    double      fKaonFracOfPK;         // K+ share of the table's p+K column
    bool        fCompositionAllowClamp;// allow |PMean| outside the table range
    std::vector<double> fCompP, fCompE, fCompPi, fCompPK; // table rows
    double      fFracE, fFracPi, fFracP, fFracK;          // at current |PMean|

    TH2D*       fXYHist;
    TH2D*       fPXYHist;

    // Member variables for the slicing method
    std::string fPhaseSpaceSource; // "Default" and "Sliced" logic
    std::string fXHist1DFile;      
    std::string fXHist1DName;
    std::string fSlicedHistsFile;
    std::string fSlicedHistsNamePattern; // Naming pattern in ROOT file

    TH1D* fXHist1D;
    std::map<int, TH3D*> fSlicedHists;
    double fZref; // cm; template reference plane (S0 space point). Sliced mode projects from here to Zstart
    std::unique_ptr<TRandom3> fRand;
    
  };
  
  /***************************************************************************/
  
  BeamGen::BeamGen(fhicl::ParameterSet const& ps)
    : art::EDProducer(ps)
  {
    fEvtCount     = 0;
   
    produces<std::vector<simb::MCParticle> >();
    
    fRand = std::make_unique<TRandom3>(0);
    gRandom = fRand.get();
    
    configure(ps);
    GetXYHist();
    GetPXYHist();
    GetPID();
    
  }
  
  /***************************************************************************/
  BeamGen::~BeamGen()
  {

  }

  /***************************************************************************/
  void BeamGen::configure(fhicl::ParameterSet const& ps)
  {
    fUseRunHistory = ps.get<bool>("UseRunHistory","true");
    fZstart        = ps.get<double>("Zstart", -200.); //cm 
    fZref          = ps.get<double>("Zref", 0.); //cm; only used in Sliced mode
    fPZDist        = ps.get<std::string>("pzDist","Gauss");
    fXYDistSource  = ps.get<std::string>("xyDistSource","Gauss");
    fXYHistFile    = ps.get<std::string>("xyHistFile","");
    fXYHistName    = ps.get<std::string>("xyHistName","BeamXYDist");
    fPXYDistSource = ps.get<std::string>("pxyDistSource","Gauss");
    fPXYHistFile   = ps.get<std::string>("pxyHistFile","");
    fPXYHistName   = ps.get<std::string>("pxyHistName","BeamPXYDist"); 

    fPhaseSpaceSource       = ps.get<std::string>("phaseSpaceSource", "Default");
    fXHist1DFile            = ps.get<std::string>("xHist1DFile", "");
    fXHist1DName            = ps.get<std::string>("xHist1DName", "hX_for_slicing");
    fSlicedHistsFile        = ps.get<std::string>("slicedHistsFile", "");
    fSlicedHistsNamePattern = ps.get<std::string>("slicedHistsNamePattern", "h3D_slice_%i");


    // NOTE: These are in units of GeV/c
    fPmean         = ps.get<double>("PMean",0.); 
    fPsigma        = ps.get<double>("Psigma",0.);
    
    // NOTE: These are all in units of cm 
    fXmax          = ps.get<double>("Xmax",-999999.); 
    fXmin          = ps.get<double>("Xmin",999999.); 
    fYmax          = ps.get<double>("Ymax",-999999.);
    fYmin          = ps.get<double>("Ymin",999999.); 
    fXmean         = ps.get<double>("Xmean",999999.);
    fXsigma        = ps.get<double>("Xsigma",0.); 
    fYmean         = ps.get<double>("Ymean",999999.);
    fYsigma        = ps.get<double>("Ysigma",0.); 

    // NOTE: These are all slopes, eg, "px" = px/pz
    fPXmax          = ps.get<double>("PXmax",-999999.);
    fPXmin          = ps.get<double>("PXmin",999999.); 
    fPYmax          = ps.get<double>("PYmax",-999999.);
    fPYmin          = ps.get<double>("PYmin",999999.);
    fPXmean         = ps.get<double>("PXmean",999999.);
    fPXsigma        = ps.get<double>("PXsigma",0.);
    fPYmean         = ps.get<double>("PYmean",999999.);
    fPYsigma        = ps.get<double>("PYsigma",0.);

    fParticleType = ps.get<std::string>("particleType","unknown");

    fCompositionFile       = ps.get<std::string>("compositionFile","");
    fKaonFracOfPK          = ps.get<double>("kaonFracOfPK",-1.);
    fCompositionAllowClamp = ps.get<bool>("compositionAllowClamp",false);
    fFracE = 0.; fFracPi = 1./3.; fFracP = 1./3.; fFracK = 1./3.; // legacy mix
    if (fParticleType == "mix" && !fCompositionFile.empty()) ReadComposition();
  }

  /***************************************************************************/

  void BeamGen::ReadComposition()
  {
    if (fKaonFracOfPK < 0. || fKaonFracOfPK > 1.)
      throw cet::exception("BeamGen") << "compositionFile is set, so kaonFracOfPK (K+ share of the "
                                      << "p+K column, 0-1) must be set explicitly.\n";

    std::string path = fCompositionFile;
    if (!cet::file_exists(path)) {
      const char* srcDir = getenv("CETPKG_SOURCE");
      if (srcDir) path = srcDir + std::string("/G4EMPH/") + fCompositionFile;
    }
    std::ifstream in(path);
    if (!in) throw cet::exception("BeamGen") << "Cannot open composition file " << fCompositionFile << "\n";

    std::string line;
    while (std::getline(in, line)) {
      auto hash = line.find('#');
      if (hash != std::string::npos) line.erase(hash);
      std::istringstream ss(line);
      double p, e, pi, pk;
      if (!(ss >> p >> e >> pi >> pk)) continue; // blank / comment line
      if (!fCompP.empty() && p <= fCompP.back())
        throw cet::exception("BeamGen") << "Composition file rows must be in increasing momentum ("
                                        << p << " after " << fCompP.back() << ")\n";
      fCompP.push_back(p); fCompE.push_back(e); fCompPi.push_back(pi); fCompPK.push_back(pk);
    }
    if (fCompP.empty()) throw cet::exception("BeamGen") << "No rows read from " << path << "\n";
    mf::LogInfo("BeamGen") << "Read " << fCompP.size() << " composition rows from " << path;
  }

  /***************************************************************************/

  void BeamGen::SetComposition()
  {
    if (fParticleType != "mix" || fCompP.empty()) return;

    if (fPmean < 0.)
      throw cet::exception("BeamGen") << "compositionFile describes a positive beam; PMean = " << fPmean << "\n";

    double p = std::fabs(fPmean);
    if (p < fCompP.front() || p > fCompP.back()) {
      if (!fCompositionAllowClamp)
        throw cet::exception("BeamGen") << "PMean " << p << " GeV/c is outside the composition table ["
                                        << fCompP.front() << ", " << fCompP.back()
                                        << "]; set compositionAllowClamp: true to use the nearest row.\n";
      mf::LogWarning("BeamGen") << "PMean " << p << " outside composition table; clamping to nearest row.";
      p = std::min(std::max(p, fCompP.front()), fCompP.back());
    }

    size_t i = 0;
    while (i+2 < fCompP.size() && p > fCompP[i+1]) ++i;
    double t = (fCompP.size() == 1) ? 0. : (p - fCompP[i]) / (fCompP[i+1] - fCompP[i]);
    auto lerp = [&](const std::vector<double>& v) {
      return (fCompP.size() == 1) ? v[0] : v[i] + t*(v[i+1] - v[i]); };
    double e = lerp(fCompE), pi = lerp(fCompPi), pk = lerp(fCompPK);
    double sum = e + pi + pk;
    if (sum <= 0.) throw cet::exception("BeamGen") << "Composition fractions sum to zero at " << p << " GeV/c\n";

    fFracE  = e/sum;
    fFracPi = pi/sum;
    fFracK  = fKaonFracOfPK * pk/sum;
    fFracP  = (1. - fKaonFracOfPK) * pk/sum;
    mf::LogInfo("BeamGen") << "Beam composition at " << p << " GeV/c: e+ " << fFracE
                           << ", pi+ " << fFracPi << ", p " << fFracP << ", K+ " << fFracK;
  }

  /***************************************************************************/

  int BeamGen::PickMixPID()
  {
    double val = fRand->Uniform();
    int pid;
    if      (val < fFracE)                   pid = kPositron;
    else if (val < fFracE + fFracPi)         pid = kPiPlus;
    else if (val < fFracE + fFracPi + fFracP) pid = kProton;
    else                                     pid = kKPlus;
    if (fPmean < 0.) pid *= -1; // charge-conjugate for a negative beam (legacy mix only)
    return pid;
  }

  /***************************************************************************/

  void BeamGen::beginRun(art::Run& run)
  {
	  const int runNum = run.id().run();


    if (fUseRunHistory) {
      art::ServiceHandle<runhist::RunHistoryService> rhs;
      if (fabs(rhs->RunHist()->BeamMom()) > 0) {
        fPmean = rhs->RunHist()->BeamMom();
     // ensure that 120 GeV/c particles are always protons.
      // Not in Sliced mode: the template already carries the measured beam.
      if (fPhaseSpaceSource != "Sliced" && fabs(fPmean-120.)<5) {
        mf::LogInfo("BeamGen") << "Found " << fPmean << " GeV/c from the runs database.  Overriding beam settings to use Gaussian profiles.";
        fPsigma = 0.01*fPmean;
        fXYHist = 0;
        fPXYHist = 0;
        fXYDistSource = "";
        fPXYDistSource = "";
        fPID = kProton;
        fMass = TDatabasePDG::Instance()->GetParticle(fPID)->Mass();
      }
    }
  }
	  SetComposition(); // after RunHistory may have changed fPmean
	  GetSlicedHists(runNum);

  }

  /***************************************************************************/

// Implementation of slicing method

  void BeamGen::GetSlicedHists(int runNum)
  {
    if (fPhaseSpaceSource != "Sliced") {
      fXHist1D = nullptr;
      fSlicedHists.clear();
      return;
    }

    const std::string runDir = "Run_" + std::to_string(runNum);
    mf::LogInfo("BeamGen") << "Using Sliced phase space generation from directory: " << runDir;

	  // 1D X distribution histogram
    if (fXHist1DFile.empty()) {
      std::cerr << "Missing 1D X-histogram file name for Sliced generation!" << std::endl;
      std::abort();
    }

    std::string fname_1d;
    fname_1d = fXHist1DFile;

    std::unique_ptr<TFile> input_file_1d{TFile::Open(fname_1d.c_str())};
    if (!input_file_1d) {
      std::cerr << "Could not open " << fname_1d << std::endl;
      std::abort();
    }

	  TDirectory* dir1d = input_file_1d->GetDirectory(runDir.c_str());
	  if (!dir1d) {
	    std::cerr << "Could not find directory \"" << runDir
	              << "\" in " << fname_1d << std::endl;
	    std::abort();
	  }

	  TH1D* xhist_tmp = nullptr;
	  dir1d->GetObject(fXHist1DName.c_str(), xhist_tmp);
	  if (!xhist_tmp) {
	    std::cerr << "Could not find 1D X-histogram \"" << fXHist1DName
	              << "\" in directory \"" << runDir << "\" (file: " << fname_1d << ")"
	              << std::endl;
	    std::abort();
	  }

	  fXHist1D = xhist_tmp;
	  fXHist1D->SetDirectory(0);

	  mf::LogInfo("BeamGen") << "Loaded 1D X-histogram: " << runDir << "/" << fXHist1DName;

    // 3D sliced histograms
    if (fSlicedHistsFile.empty()) {
      std::cerr << "Missing 3D sliced histogram file name for Sliced generation!" << std::endl;
      std::abort();
    }

    std::string fname_3d;
    fname_3d = fSlicedHistsFile;

    std::unique_ptr<TFile> input_file_3d{TFile::Open(fname_3d.c_str())};
    if (!input_file_3d) {
      std::cerr << "Could not open " << fname_3d << std::endl;
      std::abort();
    }

	  TDirectory* dir3d = input_file_3d->GetDirectory(runDir.c_str());
	  if (!dir3d) {
	    std::cerr << "Could not find directory \"" << runDir
	              << "\" in " << fname_3d << std::endl;
	    std::abort();
	  }

    // Looping through all bins of the 1D histogram to load each corresponding 3D slice
    for (int i = 1; i <= fXHist1D->GetNbinsX(); ++i) {
      char hist_name[256];
      sprintf(hist_name, fSlicedHistsNamePattern.c_str(), i);

      TH3D* h3d = nullptr;
      dir3d->GetObject(hist_name, h3d);

      if (h3d) {
        h3d->SetDirectory(0);
        fSlicedHists[i] = h3d;
      }
    }
    mf::LogInfo("BeamGen") << "Loaded " << fSlicedHists.size() << " 3D histogram slices.";
  }

  /***************************************************************************/

  void BeamGen::GetXYHist()
  {
    fXYHist = 0;
    if (fXYDistSource == "XYHist" || fXYDistSource == "xyhist" ||
	fXYDistSource == "xyHist") {
      if (!fXYHistFile.empty()) {

	std::string fname;
	std::string file_path;
	file_path = getenv ("CETPKG_SOURCE");
	fname = file_path + fXYHistFile;

	std::unique_ptr<TFile> input_file{TFile::Open(fname.c_str())};
	if (!input_file) {
	  std::cerr << "Could not open " << fXYHistFile << std::endl;
	  std::abort();
	}	
	fXYHist = (TH2D*)input_file->Get(fXYHistName.c_str());
	if (!fXYHist) {
	  std::cerr << "Could not find beam (x,y) histogram \"" << fXYHistName << "\"" << std::endl;
	  std::abort();
	} 
	fXYHist->SetDirectory(0);
      }
      else {
	std::cerr << "Missing (x,y) histogram file name in the fhicl config!"
		  << std::endl;
	std::abort();
      }
      
    }
    
  }

  /***************************************************************************/

  void BeamGen::GetPXYHist()
  {
    fPXYHist = 0;
    if (fPXYDistSource == "PXYHist" || fPXYDistSource == "pxyhist" ||
	fPXYDistSource == "pxyHist") {
      if (!fPXYHistFile.empty()) {

	std::string fname;
	std::string file_path;
	file_path = getenv ("CETPKG_SOURCE");
	fname = file_path + fPXYHistFile;

	std::unique_ptr<TFile> input_file{TFile::Open(fname.c_str())};

	if (!input_file) {
	  std::cerr << "Could not open " << fPXYHistFile << std::endl;
	  std::abort();
	}	
	fPXYHist = (TH2D*)input_file->Get(fPXYHistName.c_str());
	if (!fPXYHist) {
	  std::cerr << "Could not find beam (px/pz,py/pz) histogram \"" << fPXYHistName << "\"" << std::endl;
	  std::abort();
	}
	fPXYHist->SetDirectory(0);
      }
      else {
	std::cerr << "Missing (px/pz,py/pz) histogram file name in the fhicl config!"
		  << std::endl;
	std::abort();
      }
    }

  }
  /***************************************************************************/
  void BeamGen::GetPID() 
  {
    fPID = INT_MAX;
    if (fParticleType == "proton") {
      fPID = kProton;
    }
    else if (fParticleType == "pion") {
      fPID = kPiPlus;
    }
    else if (fParticleType == "kaon") {
      fPID = kKPlus;
    }
    else if (fParticleType == "electron") {
      fPID = kElectron;
    }
     else if (fParticleType == "geantino") {
      fPID = 0;
    }
     else if (fParticleType == "muon") {
      fPID = kMuonPlus;
    }
     else if (fParticleType == "mix"){
	fPID = -1; //just a place holder 
    }
   if (fPID == INT_MAX) {
      std::cerr << "ParticleType must be set to \"geantino\", \"proton\", \"kaon\", "
		<< "\"pion\", \"electron\", \"muon\" or \"mix\"!" << std::endl;
      std::abort();
    }
    if (fPID == -1) { // mix: species and mass are chosen per event in produce()
      std::cout << "PID = mix" << std::endl;
      return;
    }
    if (fPmean < 0.)
      fPID *= -1.;

    fMass = TDatabasePDG::Instance()->GetParticle(fPID)->Mass();
    std::cout << "PID = " << fPID << ", mass = " << fMass << std::endl;
  }

  /***************************************************************************/

  void BeamGen::produce(art::Event& evt)
  {
    if ((++fEvtCount)%1000 == 0)
    std::cout << "Event " << fEvtCount << std::endl;

    TLorentzVector pos;
    pos[2] = fZstart; // cm; ConvertMCTruthToG4 applies CLHEP::cm 
    pos[3] = 0.; // set time to zero

    // now get beam particle momentum
    double pmag = 0;
    if(fPZDist == "Gauss")pmag = TMath::Abs(fRand->Gaus(fPmean,fPsigma));
    else if(fPZDist == "flat" || fPZDist == "uniform") pmag = TMath::Abs(fRand->Uniform(fPmean - fPsigma,fPmean+fPsigma));
    else std::cout << Form("Unrecognized distribution %s, available Gauss or flat/uniform", fPZDist.c_str()) << std::endl; 
    

    double pb[3];
    double x = 0., y = 0., pxpz = 0., pypz = 0.;

    // Sliced logic switch
    if (fPhaseSpaceSource == "Sliced") {

      int x_bin = 0;

      while(true) {
        x = fXHist1D->GetRandom();
        x_bin = fXHist1D->FindBin(x);

        auto it = fSlicedHists.find(x_bin);
        if (it != fSlicedHists.end() && it->second->Integral() > 0) {
          it->second->GetRandom3(y, pypz, pxpz);
          break;
        }       
      }

      // template is measured at Zref (S0); project back to Zstart so the
      // particle arrives at S0 where it was measured
      x += (fZstart - fZref) * pxpz;
      y += (fZstart - fZref) * pypz;

      pos[0] = x;
      pos[1] = y;

    }
    else { // ORIGINAL LOGIC for "Default" mode

      // now get beam particle position      
      if (fXYHist) { // get random position from histogram
        fXYHist->GetRandom2(pos[0],pos[1]);
      }
      else { // get random position from flat or Gaussian distribution
        if (fXYDistSource == "FlatXY" || fXYDistSource == "flatXY" ||
          fXYDistSource == "flatxy") {
          pos[0] = (fXmin + fRand->Uniform()*(fXmax - fXmin));
          pos[1] = (fYmin + fRand->Uniform()*(fYmax - fYmin));
        }
        else { // default is Gauss
          pos[0] = fRand->Gaus(fXmean,fXsigma);
          pos[1] = fRand->Gaus(fYmean,fYsigma);
        }
      }

      if (fPXYHist) {
        fPXYHist->GetRandom2(pxpz,pypz);
      }
      else { // get random position from flat or Gaussian distribution
        if (fPXYDistSource == "FlatPXY" || fPXYDistSource == "flatPXY" ||
          fPXYDistSource == "flatpxy") {
          pxpz = fPXmin + fRand->Uniform()*(fPXmax - fPXmin);
          pypz = fPYmin + fRand->Uniform()*(fPYmax - fPYmin);
        }
        else { // default is Gauss
          pxpz = fRand->Gaus(fPXmean,fPXsigma);
          pypz = fRand->Gaus(fPYmean,fPYsigma);
        }
      }
    } // --- END of logic switch ---


    pb[2] = pmag/TMath::Sqrt(1. + pxpz*pxpz + pypz*pypz);
    pb[0] = pxpz*pb[2];
    pb[1] = pypz*pb[2];

    int CPID = fPID;
    double mass = fMass;
    if (fPID == -1) { // mix: composition from compositionFile, else legacy 1/3 p/pi+/K+
      CPID = PickMixPID();
      mass = TDatabasePDG::Instance()->GetParticle(CPID)->Mass();
    }

    //std::cout << "Using dist " << fPZDist << " particle " << CPID << " "<< mass << " beam mag " << pmag << std::endl;
    double energy = TMath::Sqrt(pmag*pmag + mass*mass);
    TLorentzVector mom(pb[0],pb[1],pb[2],energy);

    std::unique_ptr<std::vector<simb::MCParticle> > beam(new std::vector<simb::MCParticle>);

    simb::MCParticle mcp(-1,CPID, "");
 
    /*
    mf::LogInfo("BeamGen") << pos[0] << "," << pos[1] << "," << pos[2] 
          << "\t" << mom[0] << "," << mom[1] << "," 
          << mom[2] << std::endl;
    */
    mcp.AddTrajectoryPoint(pos, mom);
    beam->push_back(mcp);

    // now add beam to the event
    evt.put(std::move(beam));
  }

  DEFINE_ART_MODULE(BeamGen) 

} // end namespace emph

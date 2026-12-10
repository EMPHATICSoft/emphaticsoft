////////////////////////////////////////////////////////////////////////
/// \file  ARICHHitAction.cxx
/// \brief Use Geant4's user "hooks" to maintain a list of ARICHHits.  Simulation of creation (not propagation) of Ceenkov photon in glass) 
///  
///  
/// \author  lebrun@fnal.gov
////////////////////////////////////////////////////////////////////////
#include <iostream>
#include <iomanip>
#include <climits>
#include <cfloat>
#include <cmath>
#include <limits>

#include <cstdlib>
#include "G4EMPH/ARICHHitAction.h"
#include "G4EMPH/ParticleListAction.h"
#include "Simulation/ARICHHit.h"

#include <vector>
#include <map>

// G4 includes
#include "Geant4/G4Event.hh"
#include "Geant4/G4Track.hh"
#include "Geant4/G4Step.hh"
#include "Geant4/G4DynamicParticle.hh"
#include "Geant4/G4StepPoint.hh"
#include "Geant4/G4EnergyLossForExtrapolator.hh"
#include "Geant4/G4SystemOfUnits.hh"
#include "Geant4/globals.hh"
#include "Geant4/G4Poisson.hh"
#include "Geant4/G4PhysicalConstants.hh"
#include "Geant4/G4OpticalPhoton.hh"
#include "Geant4/G4ProcessManager.hh"
#include "Geant4/G4Box.hh"
#include "Geant4/G4TouchableHistory.hh"
#include "Geant4/Randomize.hh"

// ART includes
#include "messagefacility/MessageLogger/MessageLogger.h"
#include "cetlib_except/exception.h"

#include "G4Base/UserActionFactory.h"
USERACTIONREG3(emph, ARICHHitAction, emph::ARICHHitAction)

namespace emph
{
  // the ONE default for PhotocathodeTIRAbsorption (override with
  // G4AlgPSet.PhotocathodeTIRAbsorption in the fcl; Config() always runs)
  static constexpr double kDefaultPCAbsTIR = 0.2;

  //-------------------------------------------------------------
  // Constructor.
  ARICHHitAction::ARICHHitAction() :
    fBlockNum(INT_MAX), // 
    fPCAbsTIR(kDefaultPCAbsTIR),
    fZPlane(std::numeric_limits<double>::quiet_NaN()),
    fBoundary(nullptr),
    ngamma_gen_aero0(0),
    ngamma_gen_aero1(0)
  {
    fRunManager = G4RunManager::GetRunManager();
  }

  //-------------------------------------------------------------
  // Destructor.
  ARICHHitAction::~ARICHHitAction()
  {
      fARICHfile.close();
  }

  //-------------------------------------------------------------
  void ARICHHitAction::Config(fhicl::ParameterSet const& pset )
  {
//    fEnergyCut                    = pset.get< double >("G4EnergyThreshold")*CLHEP::GeV;
      fARICHfile.open("ARICHfile.txt");
      // Probability that the photocathode absorbs a window photon at a total-
      // internal-reflection bounce on the window back face (frustrated TIR in
      // the thin cathode film; Geant4 11.0 has no coated-surface model for it).
      // Tune against the data: ~10-15 in-time hits confined to the crossed tube.
      fPCAbsTIR = pset.get<double>("PhotocathodeTIRAbsorption", kDefaultPCAbsTIR);
      mf::LogInfo("ARICHHitAction") << "PhotocathodeTIRAbsorption = " << fPCAbsTIR;
  }

  //-------------------------------------------------------------
  void ARICHHitAction::BeginOfEventAction(const G4Event*)
  {
    // Clear any previous particle information.
//    fARICHHits.clear();
    fARICHHits.clear();
    ngamma_gen_aero0=0;
    ngamma_gen_aero1=0;
    // photodetector plane = front face of the anode blocks (GetmPMTPlanePos is the first anode's centre,
    // GetmPMTPlaneThickness its half-length DZ); geometry units are mm (kG4Units), like G4
    if (std::isnan(fZPlane)) {
      fZPlane = fGeo->Geo()->GetmPMTPlanePos().Z() - fGeo->Geo()->GetmPMTPlaneThickness();
      mf::LogInfo("ARICHHitAction") << "photodetector plane for charged crossings at z = " << fZPlane << " mm";
    }
  }

  //-------------------------------------------------------------
  // Create our initial sim::ARICHHit vector and add it to the vector of vectors
  void ARICHHitAction::PreTrackingAction(const G4Track* ) //track)
  {
  }

  //-------------------------------------------------------------
  void ARICHHitAction::PostTrackingAction( const G4Track* aTrack) 
  {

	  const G4Step* step = aTrack->GetStep();
	  G4VPhysicalVolume* postvolume = step->GetPostStepPoint()->GetTouchableHandle()->GetVolume();
	  const G4ThreeVector& p = step->GetPreStepPoint()->GetPosition();

/*	  if(aTrack->GetParticleDefinition()->GetParticleName() =="opticalphoton" && postvolume){ 
	     std::string cVolName = aTrack->GetLogicalVolumeAtVertex()->GetName();
	     std::string processName = aTrack->GetCreatorProcess()->GetProcessName(); 

	     bool isCerenkov = processName.find("Cerenkov") != std::string::npos;
	     bool primaryparent = aTrack->GetParentID() == 1;

	     if( cVolName.find("aerogel_vol0") != std::string::npos && isCerenkov && primaryparent)ngamma_gen_aero0++;
	     else if(cVolName.find("aerogel_vol1") != std::string::npos && isCerenkov && primaryparent)ngamma_gen_aero1++;	
	  }
*/	  
	  if (aTrack->GetTrackStatus()==fStopAndKill && aTrack->GetParticleDefinition()->GetParticleName() =="opticalphoton" && postvolume){
		  std::string pVolName = postvolume->GetName();
		  std::string processName = aTrack->GetCreatorProcess()->GetProcessName(); 
		  std::string gVolName =  aTrack->GetLogicalVolumeAtVertex()->GetName();

        	  bool isCerenkov = processName.find("Cerenkov") != std::string::npos;
	          //bool primaryparent = aTrack->GetParentID() == 1;

		  bool gen_in_aerogel =  gVolName.find("aerogel_vol") != std::string::npos;

		  if(pVolName.find("PMT_phys") == std::string::npos)return;
		  if(!isCerenkov && !gen_in_aerogel)return;

		  ngamma_gen_aero0++;

		 /*std::cout << "TrackID " << aTrack->GetTrackID() << " particle " << aTrack->GetParticleDefinition()->GetParticleName()  << 
		 " parent ID " << aTrack->GetParentID() <<" made in " << aTrack->GetLogicalVolumeAtVertex()->GetName() 
		<< " creator process " << aTrack->GetCreatorProcess()->GetProcessName() << std::endl;
		*/
		
		  const emph::arich_util::PMT& mpmt = fGeo->Geo()->FindPMTByName(pVolName);

		  double e = step->GetPreStepPoint()->GetTotalEnergy();
		  //		  std::cout<<"e "<<e<<std::endl;
		  double l = h_Planck*c_light/e;//mm
		  //std::cout<<"wavelength "<<l<<" mm"<<std::endl;

			  sim::ARICHHit arichHit;
			  arichHit.SetBlockNumber(mpmt.PMTnum());
			  arichHit.AddToAncestorTrack(aTrack->GetParentID());
			  arichHit.SetTime(step->GetPreStepPoint()->GetGlobalTime()/CLHEP::second);
			  arichHit.SetWavelength(l*1e6);
			  arichHit.SetEnergyDepo(e);
			  arichHit.SetPosx(p.x());
			  arichHit.SetPosy(p.y()); 			   
			  fARICHHits.push_back(arichHit);
/*			  
			  if (fSaveTextFiles) {
			  fFOutStudy1 << " " << fRunManager->GetCurrentEvent()->GetEventID();
			  fFOutStudy1 << " " << aTrack->GetParentID();
			  fFOutStudy1 << " " << arichHit.GetBlockNumber();
			  fFOutStudy1 << " " << arichHit.GetTime() << std::endl;
}
*/
	  }
  }
  
  //-------------------------------------------------------------
  // With every step, add to the particle's trajectory.
  G4OpBoundaryProcessStatus ARICHHitAction::BoundaryStatus(const G4Track* trk)
  {
    if (!fBoundary) {
      G4ProcessVector* pv = trk->GetDefinition()->GetProcessManager()->GetProcessList();
      for (std::size_t i = 0; i < pv->size(); ++i)
        if ((*pv)[i]->GetProcessName() == "OpBoundary") { fBoundary = static_cast<G4OpBoundaryProcess*>((*pv)[i]); break; }
      if (!fBoundary) throw cet::exception("ARICHHitAction") << "no OpBoundary process registered for optical photons";
    }
    return fBoundary->GetStatus();
  }

  //-------------------------------------------------------------
  // Detection at the mPMT. The anode blocks have n=1 (the tube vacuum), so the
  // boundary process does the optics and this decides what is detected. A photon
  // killed here with an anode as post-step volume is turned into an ARICHHit by
  // PostTrackingAction, exactly as the old NoRINDEX kill was.
  //  - window -> anode, refracted (ring photons, near-normal): detected.
  //  - window -> anode, totally reflected (window Cherenkov light, ~48.5 deg):
  //    detected with probability fPCAbsTIR, otherwise it keeps bouncing.
  //  - anything else reaching an anode FRONT face: detected (old behaviour).
  //  - entering an anode through its SIDE: not detected (the tube wall is blind),
  //    left to propagate and die elsewhere.
  void ARICHHitAction::PhotocathodeStep(const G4Step* step)
  {
    const G4StepPoint* post = step->GetPostStepPoint();
    if (post->GetStepStatus() != fGeomBoundary) return;
    G4VPhysicalVolume* postPV = post->GetPhysicalVolume();
    G4VPhysicalVolume* prePV  = step->GetPreStepPoint()->GetPhysicalVolume();
    if (!postPV || !prePV) return;
    if (postPV->GetName().find("PMT_phys") == std::string::npos) return;

    G4Track* trk = step->GetTrack();
    if (prePV->GetName().find("mPMTwin_phys") != std::string::npos) {
      const G4OpBoundaryProcessStatus st = BoundaryStatus(trk);
      if (st == FresnelRefraction ||
          (st == TotalInternalReflection && G4UniformRand() < fPCAbsTIR))
        trk->SetTrackStatus(fStopAndKill);
      return;
    }
    if (prePV->GetName().find("PMT_phys") != std::string::npos) return;  // anode -> anode: already decided
    // front face = the anode's local -z face
    const G4Box* box = dynamic_cast<const G4Box*>(postPV->GetLogicalVolume()->GetSolid());
    if (box) {
      const G4ThreeVector loc = post->GetTouchableHandle()->GetHistory()->GetTopTransform().TransformPoint(post->GetPosition());
      if (loc.z() > -box->GetZHalfLength() + 1e-6*CLHEP::mm) return;   // side or back: blind
    }
    trk->SetTrackStatus(fStopAndKill);
  }

  //-------------------------------------------------------------
  void ARICHHitAction::SteppingAction(const G4Step* step)
  {	
	G4Track *aTrack = step->GetTrack(); 
	if (aTrack->GetDefinition() == G4OpticalPhoton::OpticalPhotonDefinition()) { PhotocathodeStep(step); return; }
	G4VPhysicalVolume* postvolume = step->GetPostStepPoint()->GetTouchableHandle()->GetVolume();	
	 const G4ThreeVector& p = step->GetPreStepPoint()->GetPosition();

	if(abs(aTrack->GetParticleDefinition()->GetPDGCharge()) != 1 || !postvolume)return;
	const int pdg = aTrack->GetParticleDefinition()->GetPDGEncoding();
	if (std::abs(pdg) == 11) return;

	// Charged (non-electron) particle crossing the photodetector plane, wherever it crosses it -- also in the
	// gaps between MaPMTs, where no anode is entered and no wavelength==0 hit is made below. Stored as a
	// MARKER hit: block -1, wavelength -1, global position at the plane. ARICHDigitizer uses it as the crossing
	// point when no anode was crossed (data light up the neighbouring tubes then); it never makes a digit.
	// Consumers that look blocks up must skip wavelength < 0.
	{
	  const G4ThreeVector& p0 = step->GetPreStepPoint()->GetPosition();
	  const G4ThreeVector& p1 = step->GetPostStepPoint()->GetPosition();
	  if (!std::isnan(fZPlane) && p0.z() < fZPlane && p1.z() >= fZPlane && p1.z() > p0.z()) {
	    const double f = (fZPlane - p0.z())/(p1.z() - p0.z());
	    sim::ARICHHit mark;
	    mark.SetBlockNumber(-1);
	    mark.AddToAncestorTrack(aTrack->GetTrackID());
	    mark.SetTime((step->GetPreStepPoint()->GetGlobalTime()
	                  + f*(step->GetPostStepPoint()->GetGlobalTime() - step->GetPreStepPoint()->GetGlobalTime()))/CLHEP::second);
	    mark.SetWavelength(-1.);
	    mark.SetEnergyDepo(0.);
	    mark.SetPosx(p0.x() + f*(p1.x() - p0.x()));
	    mark.SetPosy(p0.y() + f*(p1.y() - p0.y()));
	    fARICHHits.push_back(mark);
	  }
	}

	 std::string pVolName = postvolume->GetName();
	if(pVolName.find("PMT_phys") == std::string::npos)return;
	
	const emph::arich_util::PMT& mpmt = fGeo->Geo()->FindPMTByName(pVolName);      
	
  	double e = step->GetTotalEnergyDeposit();
  	double l = 0;

  	sim::ARICHHit arichHit;
  	arichHit.SetBlockNumber(mpmt.PMTnum());
  	arichHit.AddToAncestorTrack(aTrack->GetParentID());
  	arichHit.SetTime(step->GetPreStepPoint()->GetGlobalTime()/CLHEP::second);
  	arichHit.SetWavelength(l*1e6);
  	arichHit.SetEnergyDepo(e);
	arichHit.SetPosx(p.x());
        arichHit.SetPosy(p.y());
 	fARICHHits.push_back(arichHit);

	// std::cout << aTrack->GetParticleDefinition()->GetParticleName() << " parent id " <<  aTrack->GetParentID() << " e depo " << step->GetTotalEnergyDeposit() << " " << postvolume->GetName() << std::endl;		  


		  
  }// end of ARICHHitAction::SteppingAction


  //------------------------------------------------------------------------------
  // There's one last thing to do: All the particles have their
  // parent IDs set (in PostTrackingAction), but we haven't set the
  // daughters yet.  That's done in this method.
  void ARICHHitAction::EndOfEventAction(const G4Event*)
  {
	fARICHfile << "N gamma areo0 "<<  ngamma_gen_aero0 << " N gamma areo1 " << ngamma_gen_aero1 << std::endl;
  }
}//end namespace

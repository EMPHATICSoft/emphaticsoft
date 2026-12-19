#include "StandardRecord/StandardRecord.h"
#include "StandardRecord/SRVector3D.h"
#include "TCanvas.h"
#include "TH2.h"
#include "TTree.h"
#include "TFile.h"
#include "TMultiGraph.h"

void getPOT(caf::SRTruth& truth);
bool IsSig(caf::SRTruth& truth, std::vector<caf::SRTrackSegment> seg);
bool IsSigSimple(std::vector<caf::SRSimpleTruth> beamtruth, std::vector<caf::SRSimpleTruth> sectruth);
bool IsSel(std::vector<caf::SRVertex> vtx, bool sim);
  int pot = 0;
void AnaRobertData(std::string sim, std::string data)
{

  TChain *chain_evts = new TChain("recTree");

  std::ifstream simFile(sim);
  std::string filename;

  if (simFile.is_open()) {
    while (std::getline(simFile, filename)) {
      chain_evts->Add(filename.c_str());
    }
    simFile.close();
  }
  else {
    std::cerr << "Error opening sim file list" << std::endl;
  }


  const int nbins = 10;
  double edges[nbins + 1] = {0.0, 0.00075, 0.00150, 0.00225, 0.003, 0.0045, 0.006, 0.009, 0.012, 0.015, 0.018};


  double trueScatteringSig;
  ROOT::Math::XYZVector truep0sig(0,0,0);
  ROOT::Math::XYZVector truep1sig(0,0,0);
  ROOT::Math::XYZVector truep2sig(0,0,0);
  ROOT::Math::XYZVector truep3sig(0,0,0);

  ROOT::Math::XYZVector truep00sig(0,0,0);
  ROOT::Math::XYZVector truex00sig(0,0,0);
  ROOT::Math::XYZVector truex01sig(0,0,0);
  ROOT::Math::XYZVector truex10sig(0,0,0);
  ROOT::Math::XYZVector truex11sig(0,0,0);
  ROOT::Math::XYZVector truex20sig(0,0,0);
  ROOT::Math::XYZVector truex21sig(0,0,0);
  ROOT::Math::XYZVector truex22sig(0,0,0);
  ROOT::Math::XYZVector truex30sig(0,0,0);
  ROOT::Math::XYZVector truex31sig(0,0,0);
  ROOT::Math::XYZVector truex32sig(0,0,0);


  TH1F* hClusters = new TH1F("hClusters","hClusters",50,0,50);
  TH2F* hClustersVsPlane = new TH2F("hClustersVsPlane","hClustersVsPlane",21,0,21,50,0,50);
  TH1F* hClustersNotSel = new TH1F("hClustersNotSel","hClustersNotSel",50,0,50);
  TH2F* hClustersVsPlaneNotSel = new TH2F("hClustersVsPlaneNotSel","hClustersVsPlaneNotSel",21,0,21,50,0,50);
  TH1F* hTrackSegmentsPerRegion = new TH1F("hTrackSegmentsPerRegion","hTrackSegmentsPerRegion",3,1,4);
  TH1F* hSpacePointsPerRegionSigSel = new TH1F("hSpacePointsPerRegionSigSel","hSpacePointsPerRegionSigSel",8,0,8);
  TH1F* hSpacePointsPerRegionNotSel = new TH1F("hSpacePointsPerRegionNotSel","hSpacePointsPerRegionNotSel",8,0,8);
  TH2F* hBeamProfileXYNotSel4 = new TH2F("hBeamProfileXYNotSel4","hBeamProfileXYNotSel4",100,-50.,50.,100,-50.,50.);
  TH2F* hBeamProfileXYNotSel5 = new TH2F("hBeamProfileXYNotSel5","hBeamProfileXYNotSel5",100,-50.,50.,100,-50.,50.);
//  TH1F* hNSigTruth = new TH1F("hNSigTruth","hNSigTruth",24,0.,0.018);
//  TH1F* hNSigSelTruth = new TH1F("hNSigSelTruth","hNSigSelTruth",24,0.,0.018);
//  TH1F* hNSelReco = new TH1F("hNSelReco","hNSelReco",24,0.,0.018);
//  TH1F* hNSelSigReco = new TH1F("hNSelSigReco","hNSelSigReco",24,0.,0.018);
//  TH1F* hNSelRecoData = new TH1F("hNSelRecoData","hNSelRecoData",24,0.,0.018);
  TH1F* hNSigTruth = new TH1F("hNSigTruth","hNSigTruth",nbins, edges);
  TH1F* hNSigSelTruth = new TH1F("hNSigSelTruth","hNSigSelTruth",nbins, edges);
  TH1F* hNSelReco = new TH1F("hNSelReco","hNSelReco",nbins, edges);
  TH1F* hNSelSigReco = new TH1F("hNSelSigReco","hNSelSigReco",nbins, edges);
  TH1F* hNSelRecoData = new TH1F("hNSelRecoData","hNSelRecoData",nbins, edges);

  TH1F* hCrossSectionScat = new TH1F("hCrossSectionScat","hCrossSectionScat",nbins, edges);

  TH1F* hRecoScattering = new TH1F("hRecoScattering","hRecoScattering",24,0.,0.018);
  TH1F* hRecoBending = new TH1F("hRecoBending","hRecoBending",1500,0.,0.15);
  TH1F* hBendAngleRes = new TH1F("hBendAngleRes","hBendAngleRes",100,-0.05,0.05);
  TH2F* hBeamProfileXY = new TH2F("hBeamProfileXY","hBeamProfileXY",100,-50.,50.,100,-50.,50.);
  TH2F* hBeamProfileXYData = new TH2F("hBeamProfileXYData","hBeamProfileXYData",100,-50.,50.,100,-50.,50.);
  TH1F* hVertexX = new TH1F("hVertexX","hVertexX",100,-50.,50.);
  TH1F* hVertexY = new TH1F("hVertexY","hVertexY",100,-50.,50.);
  TH1F* hVertexZ = new TH1F("hVertexZ","hVertexZ",200,0.,2000.);
  TH1F* hP2Theta2 = new TH1F("hP2Theta2","hP2Theta2",60,0.,0.15);
  TH1F* hCrossSection = new TH1F("hCrossSection","hCrossSection",60,0.,0.15);
  TH1F* hCrossSectionTruth = new TH1F("hCrossSectionTruth","hCrossSectionTruth",nbins,edges);
  TH1F* hCrossSectionSimReco = new TH1F("hCrossSectionSimReco","hCrossSectionSimReco",nbins,edges);
  TH1F* hCrossSectionSelReco = new TH1F("hCrossSectionSelReco","hCrossSectionSelReco",nbins,edges);
  //TH1F* hCrossSectionTruthFinal = new TH1F("hCrossSectionTruthFinal","hCrossSectionTruthFinal",nbins,edges);
  TH1F* hTrk0dXdZ = new TH1F("hTrk0dXdZ","hTrk0dXdZ",100,-0.005,0.005);
  TH1F* hTrk0dYdZ = new TH1F("hTrk0dYdZ","hTrk0dYdZ",100,0.005,0.015);
  //TH1F* hTrk0dYdZ = new TH1F("hTrk0dYdZ","hTrk0dYdZ",100,-0.005,0.005);
  TH1F* hTrk1dXdZ = new TH1F("hTrk1dXdZ","hTrk1dXdZ",100,-0.005,0.005);
  TH1F* hTrk1dYdZ = new TH1F("hTrk1dYdZ","hTrk1dYdZ",100,0.0,0.01);
  TH2F* hTrk1dXdZvsX = new TH2F("hTrk1dXdZvsX","hTrk1dXdZvsX",100,-50.,50.,100,-0.005,0.005);
  TH2F* hTrk1dYdZvsY = new TH2F("hTrk1dYdZvsY","hTrk1dYdZvsY",100,-50.,50.,100,0.,0.01);
  TH2F* hScatteringAngleResVsTrueAngle = new TH2F("hScatteringAngleResVsTrueAngle","hScatteringAngleResVsTrueAngle",180,0.,0.018,100,-0.005,0.005);
  TProfile* tScatteringAngleResVsTrueAngle = new TProfile("tScatteringAngleResVsTrueAngle","tScatteringAngleResVsTrueAngle",180,0.,0.018,-0.005,0.005);
  TH2F* hRecoTS1XY = new TH2F("hRecoTS1XY","hRecoTS1XY",100,-50.,50.,100,-50.,50.);
  TH2F* hRecoTS2XY = new TH2F("hRecoTS2XY","hRecoTS2XY",100,-50.,50.,100,-50.,50.);
  TH2F* hRecoTS3XY = new TH2F("hRecoTS3XY","hRecoTS3XY",100,-50.,50.,100,-50.,50.);
  TH1F* hMomentumRes = new TH1F("hMomentumRes","hMomentumRes",1000,-2.,2.);
  TH1F* hRecoBeamAnglePxPz = new TH1F("hRecoBeamAnglePxPz","hRecoBeamAnglePxPz",100,-0.05,0.05);
  TH1F* hRecoBeamAnglePyPz = new TH1F("hRecoBeamAnglePyPz","hRecoBeamAnglePyPz",100,-0.05,0.05);
  TH1F* hRecoBeamAnglePxPzSig = new TH1F("hRecoBeamAnglePxPzSig","hRecoBeamAnglePxPzSig",100,-0.05,0.05);
  TH1F* hRecoBeamAnglePxPzSigSel = new TH1F("hRecoBeamAnglePxPzSigSel","hRecoBeamAnglePxPzSigSel",100,-0.05,0.05);

  TH1F* hRecoBeamAnglePxPzData = new TH1F("hRecoBeamAnglePxPzData","hRecoBeamAnglePxPzData",100,0.0,0.005);
  TH1F* hRecoBeamAnglePyPzData = new TH1F("hRecoBeamAnglePyPzData","hRecoBeamAnglePyPzData",100,0.005,0.015);

  TH1F* hRecoPz =  new TH1F("hRecoPz","hRecoPz",1000,0,400);
  TH1F* hRecoPtot =  new TH1F("hRecoPtot","hRecoPtot",1000,0,400);
  TH1F* hRecoPtotSim = new TH1F("hRecoPtotSim","hRecoPtotSim",1000,0,400);

  TH2F* hLowMom = new TH2F("hLowMom","hLowMom",1000,0,400,100,0,0.05);
  TH2F* hLowMomZoom = new TH2F("hLowMomZoom","hLowMomZoom",1000,0,400,100,0,0.015);
  TH2F* hLowMomX = new TH2F("hLowMomX","hLowMomX",1000,0,400,100,-0.005,0.005);
  TH2F* hLowMomY = new TH2F("hLowMomY","hLowMomY",1000,0,400,100,-0.005,0.015);

  TH1F* hPolarData = new TH1F("hPolarData","hPolarData",500,0.006,0.011);
  TH1F* hPolarSim = new TH1F("hPolarSim","hPolarSim",500,0.006,0.011);

  TH1F* hVertexData = new TH1F("hVertexData","hVertexData",4400,-200,2000.);
  TH1F* hVertexSim = new TH1F("hVertexSim","hVertexSim",4400,-200,2000.);

  TH1F* hScatteringAngleResolution2 = new TH1F("hScatteringAngleResolution2","hScatteringAngleResolution2",1000,-0.003,0.003);

  TH1F* hScatResXZ = new TH1F("hScatResXZ","hScatResXZ",100,-0.005,0.005);
  TH1F* hScatResYZ = new TH1F("hScatResYZ","hScatResYZ",100,-0.005,0.005);

  TH2F* hScatteringAngleMigrationMatrix = new TH2F("hScatteringAngleMigrationMatrix","hScatteringAngleMigrationMatrix",nbins,edges,nbins,edges);
  TH2F* hMigrationMatrixRelative = new TH2F("hMigrationMatrixRelative","hMigrationMatrixRelative",nbins, edges,nbins, edges);

  //TH2F* hClustSimData = new TH2F("hClustSimData","hClustSimData",50,0,50,50,0,50);
  TH1F* hClustSim = new TH1F("hClustSim","hClustSim",50,0,50);
  TH1F* hClustData = new TH1F("hClustData","hClustData",50,0,50);

hNSigSelTruth->Sumw2();
hNSigTruth->Sumw2();
hNSelSigReco->Sumw2();
hNSelReco->Sumw2();
hNSelRecoData->Sumw2();

  int nsig = 0;
  int nsigsel = 0;

  int ndatasel = 0;
  int dontcare = 0;

  int notsel = 0;
  int notselyessig = 0;
  int notselyessig_nodownstreamspacepoints = 0;
  int notselyessig_nodownstreamspacepointsreg2 = 0;
  int nsys_none_reg2and3 = 0;
  int notselyessig_toomany = 0;
  int notselyessig_toomany_reg2 = 0;
  int nsys_toomany_reg2and3 = 0;
  int notselyessig_electron = 0;
  int photonevent = 0;
  int electronevent = 0;
  int other = 0;
  int notEnough = 0;
  int justEnough = 0;
  int e_found=0;
  int toomanyclust = 0;

int extra=0;
int zeroHitsCount=0;
int multipleHitsCount=0;
int exactlyOneHitCount=0;
  std::map<std::pair<int, int>, int> clustMap;

  caf::StandardRecord* rec = 0;
  chain_evts->SetBranchAddress("rec", &rec);
  int nentries  = chain_evts->GetEntries();

  std::cout<<"Entries = "<< chain_evts->GetEntries()<<std::endl;

  //int pot = 0;

/*
  for(int i=0;i<nentries;i++){
    chain_evts->GetEntry(i);

// FOR DATA ONLY
//
//    bool useEvent = false;
//    if (rec->evtqual.hasssdhits && rec->evtqual.hast0trb3 && rec->evtqual.hast0caen) useEvent = true;
//    if (!useEvent) continue;
//
//    std::string digitStr = std::to_string(rec->hdr.evt);
//    if (digitStr.back() == '1' || digitStr.back() == '2' || digitStr.back() == '3'){
//      continue;
//    }
    pot++;
  }
*/  
//  std::cout<<"POT (sim) = "<<pot<<std::endl;

  for(int i=0;i<nentries;i++){
    //std::cout<<"Entry "<<i<<std::endl;
    chain_evts->GetEntry(i);

    clustMap.clear();

    // Select 70% of data entries not already used for alignment
//    std::string digitStr = std::to_string(rec->hdr.evt);

    // Spit out Run number for the first entry only
//    if(i == 0) std::cout << "Run #:" << rec->hdr.run << std::endl;

//    if (digitStr.back() == '1' || digitStr.back() == '2' || digitStr.back() == '3'){
//      continue;
//    }

// FOR DATA ONLY
//
//    bool useEvent = false;
//    if (rec->evtqual.hasssdhits && rec->evtqual.hast0trb3 && rec->evtqual.hast0caen) useEvent = true;
//    if (!useEvent) continue;
//
    int nclusters = int(rec->cluster.clust.size());
    hClusters->Fill(nclusters);

    for(int i=0; i<nclusters; i++){
      caf::SRSSDClust& c = rec->cluster.clust[i];
      ++clustMap[std::pair<int,int>(c.station,c.plane)];
    }
/*
    if (!clustMap.empty()){
      for (auto i : clustMap){
        int p = 0;
        if (i.first.first == 0 && i.first.second == 0) p=1; 
        if (i.first.first == 0 && i.first.second == 1) p=2; 
        if (i.first.first == 1 && i.first.second == 0) p=3;  
        if (i.first.first == 1 && i.first.second == 1) p=4; 
        if (i.first.first == 2 && i.first.second == 0) p=5;
        if (i.first.first == 2 && i.first.second == 1) p=6;
        if (i.first.first == 2 && i.first.second == 2) p=7;
        if (i.first.first == 3 && i.first.second == 0) p=8;
        if (i.first.first == 3 && i.first.second == 1) p=9;
        if (i.first.first == 3 && i.first.second == 2) p=10;
        if (i.first.first == 4 && i.first.second == 0) p=11;
        if (i.first.first == 4 && i.first.second == 1) p=12;
        if (i.first.first == 5 && i.first.second == 0) p=13;
        if (i.first.first == 5 && i.first.second == 1) p=14;
        if (i.first.first == 5 && i.first.second == 2) p=15;
        if (i.first.first == 6 && i.first.second == 0) p=16;
        if (i.first.first == 6 && i.first.second == 1) p=17;
        if (i.first.first == 6 && i.first.second == 2) p=18;
        if (i.first.first == 7 && i.first.second == 0) p=19;
        if (i.first.first == 7 && i.first.second == 1) p=20;

        hClustersVsPlane->Fill(p,i.second);

      }
    }
    else {
      for (int i=1; i<20; i++) hClustersVsPlane->Fill(i,0);
    }
*/
    ROOT::Math::XYZVector recopv = rec->vtxs.vtx[0].sectrk[0].mom;
    double recofit = recopv.R();
    double recotruth = rec->truth.beam.caf::SRParticle::P()/1000.; 
    //double momres = (recotruth-recofit)/recotruth;
    double momres = recotruth-recofit;

    double truebeampx  = rec->truth.beam.caf::SRParticle::Px()/1000.;
    double truebeampy  = rec->truth.beam.caf::SRParticle::Py()/1000.;
    double truebeampz  = rec->truth.beam.caf::SRParticle::Pz()/1000.;
    double truebeamangle_pxpz = truebeampx/truebeampz;
    double truebeamangle_pypz = truebeampy/truebeampz;
    ROOT::Math::XYZVector p0 = rec->vtxs.vtx[0].beamtrk.mom;
    hRecoBeamAnglePxPz->Fill(p0.X()/p0.Z());
//std::cout<<"reco py/pz = "<<p0.Y()/p0.Z()<<std::endl;
    hRecoBeamAnglePyPz->Fill(p0.Y()/p0.Z());
//    hTrueBeamAnglePxPz->Fill(truebeamangle_pxpz);
//    hTrueBeamAnglePyPz->Fill(truebeamangle_pypz);    

    // Get POT
    getPOT(rec->truth);

    int nvtx = int(rec->vtxs.vtx.size());
    int nsectrk = 0;
    int nbeamtrk = 0;
    if (IsSig(rec->truth,rec->sgmnts.seg)){
      nsig++;

      int nclust=0;
      for (auto c : rec->cluster.clust){
        nclust++;
      }
      hClustSim->Fill(nclust);

      for (size_t j=0; j<rec->truth.truehits.truehits.size(); ++j) {
        caf::SRTrueSSDHits& h = rec->truth.truehits.truehits[j];
        if (h.station == 0 && h.plane == 0 && h.pid == 2212) {
          truex00sig.SetXYZ(h.pos.X(),h.pos.Y(),h.pos.Z());
        }
        if (h.station == 1 && h.plane == 1 && h.pid == 2212) {
          truep0sig.SetXYZ(h.mom.X(),h.mom.Y(),h.mom.Z()); 
          truex11sig.SetXYZ(h.pos.X(),h.pos.Y(),h.pos.Z());
        }
        if (h.station == 2 && h.plane == 0 && h.pid == 2212) {
          truep1sig.SetXYZ(h.mom.X(),h.mom.Y(),h.mom.Z()); 
          truex20sig.SetXYZ(h.pos.X(),h.pos.Y(),h.pos.Z());
        }
	if (h.station == 3 && h.plane == 2 && h.pid == 2212) {
          truep2sig.SetXYZ(h.mom.X(),h.mom.Y(),h.mom.Z());
          truex32sig.SetXYZ(h.pos.X(),h.pos.Y(),h.pos.Z());
        }
        if (h.station == 6 && h.plane == 0 && h.pid == 2212) {
          truep3sig.SetXYZ(h.mom.X(),h.mom.Y(),h.mom.Z());
        }

      }
      double trueScatteringSig= TMath::ACos(truep0sig.Unit().Dot(truep1sig.Unit()));
      ROOT::Math::XYZVector truets1v((truex11sig.X() - truex00sig.X()), (truex11sig.Y() - truex00sig.Y()), (truex11sig.Z() - truex00sig.Z()));
      ROOT::Math::XYZVector truets2v((truex32sig.X() - truex20sig.X()), (truex32sig.Y() - truex20sig.Y()), (truex32sig.Z() - truex20sig.Z()));
      double trueScatteringSig2 = TMath::ACos(truets1v.Unit().Dot(truets2v.Unit()));


      hNSigTruth->Fill(trueScatteringSig);
      hRecoBeamAnglePxPzSig->Fill(p0.X()/p0.Z());

       ROOT::Math::XYZVector u1t = truets1v.Unit();
       ROOT::Math::XYZVector u2t = truets2v.Unit();
       double thetaXZt = std::atan2(u2t.X(), u2t.Z()) - std::atan2(u1t.X(), u1t.Z());
       double thetaXZ2t = thetaXZt = std::atan2(std::sin(thetaXZt), std::cos(thetaXZt));

       double thetaYZt = std::atan2(u2t.Y(), u2t.Z()) - std::atan2(u1t.Y(), u1t.Z());
       double thetaYZ2t = std::atan2(std::sin(thetaYZt), std::cos(thetaYZt));

      if (IsSel(rec->vtxs.vtx, true)){
        hMomentumRes->Fill(momres);
        hNSigSelTruth->Fill(trueScatteringSig);
        hRecoBeamAnglePxPzSigSel->Fill(p0.X()/p0.Z());

/*
        ROOT::Math::XYZVector u1 = ts1v.Unit();
        ROOT::Math::XYZVector u2 = ts2v.Unit();
        double thetaXZ = std::atan2(u2.X(), u2.Z()) - std::atan2(u1.X(), u1.Z());
        double thetaYZ = std::atan2(u2.Y(), u2.Z()) - std::atan2(u1.Y(), u1.Z());
        double thetaXZ2 = thetaXZ = std::atan2(std::sin(thetaXZ), std::cos(thetaXZ));
        double thetaYZ2 = std::atan2(std::sin(thetaYZ), std::cos(thetaYZ));

        hScatResXZ->Fill(thetaXZ2t - thetaXZ2);
        hScatResYZ->Fill(thetaYZ2t - thetaYZ2);
*/
      }

      else{
    hClustersNotSel->Fill(nclusters);
    if (!clustMap.empty()){
      for (auto i : clustMap){
        int p = 0;
        if (i.first.first == 0 && i.first.second == 0) p=1;
        if (i.first.first == 0 && i.first.second == 1) p=2;
        if (i.first.first == 1 && i.first.second == 0) p=3;
        if (i.first.first == 1 && i.first.second == 1) p=4;
        if (i.first.first == 2 && i.first.second == 0) p=5;
        if (i.first.first == 2 && i.first.second == 1) p=6;
        if (i.first.first == 2 && i.first.second == 2) p=7;
        if (i.first.first == 3 && i.first.second == 0) p=8;
        if (i.first.first == 3 && i.first.second == 1) p=9;
        if (i.first.first == 3 && i.first.second == 2) p=10;
        if (i.first.first == 4 && i.first.second == 0) p=11;
        if (i.first.first == 4 && i.first.second == 1) p=12;
        if (i.first.first == 5 && i.first.second == 0) p=13;
        if (i.first.first == 5 && i.first.second == 1) p=14;
        if (i.first.first == 5 && i.first.second == 2) p=15;
        if (i.first.first == 6 && i.first.second == 0) p=16;
        if (i.first.first == 6 && i.first.second == 1) p=17;
        if (i.first.first == 6 && i.first.second == 2) p=18;
        if (i.first.first == 7 && i.first.second == 0) p=19;
        if (i.first.first == 7 && i.first.second == 1) p=20;

        hClustersVsPlaneNotSel->Fill(p,i.second);

      }
    }
    else {
      for (int i=1; i<20; i++) hClustersVsPlaneNotSel->Fill(i,0);
    }
    }
/*
      else{
        std::cout<<"Looking at cluster distribution..."<<std::endl;
        if (!clustMap.empty()){
          for (auto i : clustMap){
            std::cout<<"...cluster at ("<<i.first.first<<","<<i.first.second<<"): "<<i.second<<std::endl;
            int st = i.first.first;
            int pl = i.first.second;
            if (i.second > 1){
              for(int i=0; i<nclusters; i++){
                caf::SRSSDClust& c = rec->cluster.clust[i];

                if (c.station == st && c.plane == pl){
                  std::cout<<"...minstrip = "<<c.minstrip<<" and maxstrip = "<<c.maxstrip<<std::endl;
                }
              }
            }
          }
          for (auto i : clustMap){
            if (i.second > 1){
              if (i.first.first > 4){
                dontcare++;
                break;
              }
            }
          }
	}
      }
*/
      if (IsSel(rec->vtxs.vtx, true)){
        nsigsel++;

        // Tracks
        caf::SRTrack& trk0 = rec->vtxs.vtx[0].beamtrk;
        caf::SRTrack& trk1 = rec->vtxs.vtx[0].sectrk[0];
        caf::SRBeamTrack &beamtrk = rec->vtxs.vtx[0].beamtrk;
        caf::SRSecondaryTrack &sectrk = rec->vtxs.vtx[0].sectrk[0];

        // Track segments
        caf::SRTrackSegment& ts1 = trk0.sgmnt[0];
        caf::SRTrackSegment& ts2 = trk1.sgmnt[0];
        caf::SRTrackSegment& ts3 = trk1.sgmnt[1];

        // Space points
        int nspacepoints = int(rec->spcpts.sp.size());
        std::vector<double> spx, spy, spz;
        for (size_t i=0; i<nspacepoints; i++){
          caf::SRSpacePoint& s = rec->spcpts.sp[i];
          spx.push_back(s.x[0]);
          spy.push_back(s.x[1]);
          spz.push_back(s.x[2]);
        }

        // Scattering angle
        ROOT::Math::XYZVector p0 = rec->vtxs.vtx[0].beamtrk.mom;
        ROOT::Math::XYZVector p1 = rec->vtxs.vtx[0].sectrk[0].mom;
        ROOT::Math::XYZVector p2 = rec->vtxs.vtx[0].sectrk[0].sgmnt[1].mom;
        double recoBend = TMath::ACos(p2.Unit().Dot(p1.Unit())); //p1.Dot(p2)/(p1.Mag()*p2.Mag()));
        hRecoBending->Fill(recoBend);

        //double recoScattering = TMath::ACos(sectrk.momTrgt.Unit().Dot(beamtrk.momTrgt.Unit()));
	ROOT::Math::XYZVector ts1v((ts1.pointB.X() - ts1.pointA.X()), (ts1.pointB.Y() - ts1.pointA.Y()), (ts1.pointB.Z() - ts1.pointA.Z()));
        ROOT::Math::XYZVector ts2v((ts2.pointB.X() - ts2.pointA.X()), (ts2.pointB.Y() - ts2.pointA.Y()), (ts2.pointB.Z() - ts2.pointA.Z()));	

        double acos = ts2v.Unit().Dot(ts1v.Unit());
        acos = TMath::Min(TMath::Max(acos, -1.), 1.);
        double recoScatteringSigSel = TMath::ACos(acos);

        hRecoScattering->Fill(recoScatteringSigSel);
        hP2Theta2->Fill(recoScatteringSigSel*recoScatteringSigSel*120.*120.);

        // Extrapolate beam track upstream i.e. track segment 1
        double t = (-100. - trk0.sgmnt[0].pointA.Z())/(trk0.sgmnt[0].pointB.Z() - trk0.sgmnt[0].pointA.Z()) ;

        double x = trk0.sgmnt[0].pointA.X() + t*(trk0.sgmnt[0].pointB.X() - trk0.sgmnt[0].pointA.X());
        double y = trk0.sgmnt[0].pointA.Y() + t*(trk0.sgmnt[0].pointB.Y() - trk0.sgmnt[0].pointA.Y());

        hBeamProfileXY->Fill(x,y);
        hVertexX->Fill(trk1.posTrgt.X());
        hVertexY->Fill(trk1.posTrgt.Y());
        hVertexZ->Fill(trk1.posTrgt.Z());

        double trk0_dxdz = (trk0.sgmnt[0].pointB.X() - trk0.sgmnt[0].pointA.X()) / (trk0.sgmnt[0].pointB.Z() - trk0.sgmnt[0].pointA.Z());
        double trk0_dydz = (trk0.sgmnt[0].pointB.Y() - trk0.sgmnt[0].pointA.Y()) / (trk0.sgmnt[0].pointB.Z() - trk0.sgmnt[0].pointA.Z());
        hTrk0dXdZ->Fill(trk0_dxdz);
        hTrk0dYdZ->Fill(trk0_dydz);

        double trk1_dxdz = (trk1.sgmnt[0].pointB.X() - trk1.sgmnt[0].pointA.X()) / (trk1.sgmnt[0].pointB.Z() - trk1.sgmnt[0].pointA.Z());
        double trk1_dydz = (trk1.sgmnt[0].pointB.Y() - trk1.sgmnt[0].pointA.Y()) / (trk1.sgmnt[0].pointB.Z() - trk1.sgmnt[0].pointA.Z());
        hTrk1dXdZ->Fill(trk1_dxdz);
        hTrk1dYdZ->Fill(trk1_dydz);

        hTrk1dXdZvsX->Fill(trk1.posTrgt.X(),trk1_dxdz);
        hTrk1dYdZvsY->Fill(trk1.posTrgt.Y(),trk1_dydz);

        double angleDiff = recoScatteringSigSel - trueScatteringSig;
        hScatteringAngleResVsTrueAngle->Fill(trueScatteringSig,angleDiff);
        tScatteringAngleResVsTrueAngle->Fill(trueScatteringSig,angleDiff);

        ROOT::Math::XYZVector u1 = ts1v.Unit();
        ROOT::Math::XYZVector u2 = ts2v.Unit();
        double thetaXZ = std::atan2(u2.X(), u2.Z()) - std::atan2(u1.X(), u1.Z());
        double thetaYZ = std::atan2(u2.Y(), u2.Z()) - std::atan2(u1.Y(), u1.Z());
        double thetaXZ2 = thetaXZ = std::atan2(std::sin(thetaXZ), std::cos(thetaXZ));
        double thetaYZ2 = std::atan2(std::sin(thetaYZ), std::cos(thetaYZ));

        hScatResXZ->Fill(thetaXZ2t - thetaXZ2);
        hScatResYZ->Fill(thetaYZ2t - thetaYZ2);

        double scattres2 = trueScatteringSig - recoScatteringSigSel;
        hScatteringAngleResolution2->Fill(scattres2);

        hScatteringAngleMigrationMatrix->Fill(trueScatteringSig,recoScatteringSigSel);

	// Bending Angle Resolution
        double trueBendingSig= TMath::ACos(truep2sig.Unit().Dot(truep3sig.Unit()));
	double angleDiffB = recoBend - trueBendingSig;	
	hBendAngleRes->Fill(angleDiffB);

        // Momentum
        //hRecoPz->Fill(p1.Z());
        hRecoPtotSim->Fill(p1.R());

        double xz = trk1.mom.X()/trk1.mom.Z();
        double yz = trk1.mom.Y()/trk1.mom.Z();
        double polar = sqrt(xz*xz+yz*yz);
        hPolarSim->Fill(polar);

        double vtx_z = rec->vtxs.vtx[0].pos.Z();
        hVertexSim->Fill(vtx_z);

        for (auto s : rec->spcpts.sp){
          hSpacePointsPerRegionSigSel->Fill(s.station);
        }
	
      } // IsSel
    } // IsSig
    if (IsSel(rec->vtxs.vtx, true)){
      // Track
      caf::SRTrack& trk0 = rec->vtxs.vtx[0].beamtrk;
      caf::SRTrack& trk1 = rec->vtxs.vtx[0].sectrk[0];

      // Track segments
      caf::SRTrackSegment& ts1 = trk0.sgmnt[0];
      caf::SRTrackSegment& ts2 = trk1.sgmnt[0];
      caf::SRTrackSegment& ts3 = trk1.sgmnt[1];

      ROOT::Math::XYZVector ts1v((ts1.pointB.X() - ts1.pointA.X()), (ts1.pointB.Y() - ts1.pointA.Y()), (ts1.pointB.Z() - ts1.pointA.Z()));
      ROOT::Math::XYZVector ts2v((ts2.pointB.X() - ts2.pointA.X()), (ts2.pointB.Y() - ts2.pointA.Y()), (ts2.pointB.Z() - ts2.pointA.Z()));

      double acos = ts2v.Unit().Dot(ts1v.Unit());
      acos = TMath::Min(TMath::Max(acos, -1.), 1.);
      double recoScatteringSel = TMath::ACos(acos);

      hNSelReco->Fill(recoScatteringSel);

      if (IsSig(rec->truth,rec->sgmnts.seg)){
        hNSelSigReco->Fill(recoScatteringSel);
      } // IsSig
    } // IsSel
    int nts1=0; int nts2=0; int nts3=0;
    int nts2sp2=0; int nts2sp3=0;
    int nts3sp2=0; int nts3sp3=0;
    bool makets2 = false;
    bool makets3 = false;

    for (auto t : rec->sgmnts.seg){
      if (t.region == rb::Region::kRegion1) nts1++;
      if (t.region == rb::Region::kRegion2) nts2++;
      if (t.region == rb::Region::kRegion3) nts3++;
    }

    for (auto t : rec->sgmnts.seg){
      if (t.region == rb::Region::kRegion2){
        if (t.nspacepoints == 2) nts2sp2++;
        if (t.nspacepoints == 3) nts2sp3++;
      }
      if (t.region == rb::Region::kRegion3){
        if (t.nspacepoints == 2) nts3sp2++;
        if (t.nspacepoints == 3) nts3sp3++;
      }
    }
    if (nts1 == 1 &&
       ((nts2 == 1 || nts2 == 4) && nts2sp2 != 4)) makets2 = true;
    if (makets2 && (nts3 == 1 || nts3 == 4) && nts3sp2 != 4) makets3 = true;
    //std::cout<<"nts3sp3 = "<<nts3sp3<<std::endl;

    for (auto t : rec->sgmnts.seg){
      //if (t.region == rb::Region::kRegion1) hTrackSegmentsPerRegion->Fill(1,...);
    
      if (t.region == rb::Region::kRegion1) hTrackSegmentsPerRegion->Fill(1);
      if (t.region == rb::Region::kRegion2) hTrackSegmentsPerRegion->Fill(2);
      if (t.region == rb::Region::kRegion3) hTrackSegmentsPerRegion->Fill(3);

   }
     if (IsSig(rec->truth,rec->sgmnts.seg)){
   //if (!IsSel(rec->vtxs.vtx)){
     notsel++;
if (!IsSel(rec->vtxs.vtx, true)){

     //if (IsSig(rec->truth)){  
       int ds = 0;
       int reg2 = 0;
       std::set<int> uniqueStations;
       std::set<int> uniqueStationsReg2;
       for (auto s : rec->spcpts.sp){
         hSpacePointsPerRegionNotSel->Fill(s.station);
         if (s.station == 4) hBeamProfileXYNotSel4->Fill(s.x[0],s.x[1]);
         if (s.station == 5) hBeamProfileXYNotSel5->Fill(s.x[0],s.x[1]);
         if (s.station >=2 && s.station<=4){
	   reg2++;
	   uniqueStationsReg2.insert(s.station); 
         }
 	 if (s.station >= 5){
	   ds++;
           uniqueStations.insert(s.station);
         }
       }
       int unique = uniqueStations.size();
       int uniqueReg2 = uniqueStationsReg2.size();

//       std::cout<<"Region 2: Number of region 2 space points = "<<reg2<<" and number of unique space points = "<<uniqueReg2<<std::endl;
//       std::cout<<"Region 3: Number of downstream space points = "<<ds<<" and number of unique space points = "<<unique<<std::endl;
//       std::cout<<"Vertex size = "<<rec->vtxs.vtx.size()<<" and nvtx = "<<rec->vtxs.nvtx<<" and # second track = "<<rec->vtxs.vtx[0].nsectrk<<std::endl; 
/*
if (!rec->vtxs.vtx.empty()) {
    std::cout << "Second track = "
              << rec->vtxs.vtx[0].nsectrk << std::endl;
} else {
    std::cout << "Vertex vector is EMPTY!" << std::endl;
}
//std::cout << rec->vtxs.vtx.at(0).nsectrk << std::endl;

std::cout << "Vector size = "
          << rec->vtxs.vtx.size() << std::endl;

std::cout << "Vector empty = "
          << rec->vtxs.vtx.empty() << std::endl;

if (rec->vtxs.vtx.empty()) {
    std::cout << "No vertex available" << std::endl;
} else {
    std::cout << "nsectrk = "
              << rec->vtxs.vtx.at(0).nsectrk
              << std::endl;
}
*/

       //std::cout<<"Vertex x = "<<rec->vtxs.vtx[0].pos.X()<<std::endl;

       bool none23=false;
       bool toomany23=false;

int stationHits[8] = {0};
for (auto s : rec->spcpts.sp){
stationHits[s.station]++;
}
bool hasAnyHit = false;
    bool hasMultipleHits = false;
    bool exactlyOneInEveryStation = true;

    for (int station = 0; station < 8; station++)
    {
        if (stationHits[station] > 0)
            hasAnyHit = true;

        if (stationHits[station] > 1)
            hasMultipleHits = true;
if (stationHits[station] != 1)
            exactlyOneInEveryStation = false;
    }

    if (!hasAnyHit){
//        zeroHitsCount++;
      // has clusters?
      int nclust=0;
      for (auto c : rec->cluster.clust){
	nclust++;
//        std::cout<<"Cluster at station, plane, sensor = "<<c.station<<", "<<c.plane<<", "<<c.sens<<std::endl;
      }
      if (nclust > 25) toomanyclust++;
      //if (nclust < 25) std::cout<<"WRONG"<<std::endl;
std::cout<<"Number of clusters: "<<nclust<<std::endl;

//for (auto s : rec->spcpts.sp){
//std::cout<<"and Station = "<<s.station<<std::endl;
//}
}
   if (hasMultipleHits)
        multipleHitsCount++;
if (exactlyOneInEveryStation)
        exactlyOneHitCount++;
   if (hasAnyHit && !hasMultipleHits){
         other++;

    //     for (auto s : rec->spcpts.sp){
    //       std::cout<<"Station = "<<s.station<<std::endl;
    //     }
       }
bool group01 =
        stationHits[0] >= 1 &&
        stationHits[1] >= 1;
    int group234 = 0;

    for (int i = 2; i <= 4; i++)
    {
        if (stationHits[i] >= 1)
            group234++;
    }
int group567 = 0;

    for (int i = 5; i <= 7; i++)
    {
        if (stationHits[i] >= 1)
            group567++;
    }
    bool noMultiples = true;
    for (int i = 0; i < 8; i++)
    {
        if (stationHits[i] > 1)
            noMultiples = false;
    }

bool passesRequirements =
        group01 &&
        group234 >= 2 &&
        group567 >= 2 &&
	noMultiples;

bool passbutmult =
        group01 &&
        group234 >= 2 &&
        group567 >= 2;

if (!hasAnyHit) zeroHitsCount++;
//if (passesRequirements) justEnough++;
/*
else if (!passbutmult) notEnough++;
else if (passbutmult){
  for (auto s : rec->spcpts.sp){
    std::cout<<"Station = "<<s.station<<std::endl;
  }
  bool e=false;
  for (size_t j=0; j<rec->truth.truehits.truehits.size(); ++j) {
    caf::SRTrueSSDHits& h = rec->truth.truehits.truehits[j];
    if (h.pid != 22) std::cout<<" Truth: Station "<<h.station<<" with PID = "<<h.pid<<std::endl;
    if (h.pid == 11) e=true;
  }
  if (e) e_found++;
  extra++;
}
*/
if (passesRequirements) justEnough++;
else if (passbutmult){
bool e=false;
  for (size_t j=0; j<rec->truth.truehits.truehits.size(); ++j) {
    caf::SRTrueSSDHits& h = rec->truth.truehits.truehits[j];
//    if (h.pid != 22) std::cout<<" Truth: Station "<<h.station<<" with PID = "<<h.pid<<std::endl;
    if (h.pid == 11) e=true;
  }
  if (e) e_found++;
  extra++;
}
else notEnough++;

//f (passbutmult) extra++;

/*
if (!passbutmult) notEnough++;
if (!passesRequirements) std::cout<<std::endl; 
else{ justEnough++;
      for (auto s : rec->spcpts.sp){
           std::cout<<"Station = "<<s.station<<std::endl;
         }
}
*/
       if (reg2 == 0) notselyessig_nodownstreamspacepointsreg2++;
       if (reg2 == 0 || ds == 0){ none23=true; nsys_none_reg2and3++;}

       if (reg2 > uniqueReg2) notselyessig_toomany_reg2++;
       if (ds > unique) notselyessig_toomany++;
if (reg2 > uniqueReg2 || ds > unique){ toomany23=true; nsys_toomany_reg2and3++;}

       //if (!none23 && !toomany23){
	// other++;
	// for (auto s : rec->spcpts.sp){
	//   std::cout<<"Station = "<<s.station<<std::endl;
        // }
       //}
       if (ds == 0) notselyessig_nodownstreamspacepoints++;
       if (ds != 0 && ds <= unique){
         int epresent = 0;
         for (size_t j=0; j<rec->truth.truehits.truehits.size(); ++j) {
           caf::SRTrueSSDHits& h = rec->truth.truehits.truehits[j];
/*
	   //std::cout<<"Station "<<h.station<<" pid: "<<h.pid<<std::endl;

           if (h.station == 5){
             std::cout<<"Station 5 pid: "<<h.pid<<std::endl;
           }
           if (h.station == 6){
             std::cout<<"Station 6 pid: "<<h.pid<<std::endl;
           }
           if (h.station == 7){
             std::cout<<"Station 7 pid: "<<h.pid<<std::endl;
           }
*/
	   if (h.station >= 5 && h.pid == -11) epresent++; 
	 }
	 if (epresent > 0) notselyessig_electron++;
       } 

       int cphoton = 0;
       int celectron = 0;
       for (size_t j=0; j<rec->truth.truehits.truehits.size(); ++j) {
          caf::SRTrueSSDHits& h = rec->truth.truehits.truehits[j];
/*
          if (h.station == 5){
            std::cout<<"Station 5 pid: "<<h.pid<<std::endl;
	  }
          if (h.station == 6){
            std::cout<<"Station 6 pid: "<<h.pid<<std::endl;
          }
          if (h.station == 7){
            std::cout<<"Station 7 pid: "<<h.pid<<std::endl;
          }
*/
	  if (h.station >= 5 && h.pid == 22) cphoton++;
	  if (h.station >= 5 && std::abs(h.pid) == 11) celectron++; 
       }
       notselyessig++;
       if (cphoton > 5) photonevent++;
       if (celectron > 0) electronevent++;
     }
   }

   std::cout<<"..."<<std::endl;

    std::vector<caf::SRTrackSegment> tsvcut;
    if (nts1 == 1){
      for (auto t : rec->sgmnts.seg){
        if (t.region == rb::Region::kRegion1){
          tsvcut.push_back(t);
        }
      }
    }
    if (makets2){
      for (auto t : rec->sgmnts.seg){
        if (t.region == rb::Region::kRegion2){
          bool shortTrackSeg = true;
          if (nts2 == 1) tsvcut.push_back(t); // Only one combination
          else{
            if (t.pointB.Z() > 700) shortTrackSeg = false;
            if (shortTrackSeg) tsvcut.push_back(t);
          }
        }
      }
    }
    if (makets3){
      for (auto t : rec->sgmnts.seg){
        if (t.region == rb::Region::kRegion3){
          if (nts3 == 1) tsvcut.push_back(t); // Only one combination
          else{
            if (t.nspacepoints == 3) tsvcut.push_back(t);
          }
        }
      }
    }
    for (auto t : tsvcut){
      if (t.region == rb::Region::kRegion1){
        double tz = (-10. - t.pointA.Z()) / (t.pointB.Z() - t.pointA.Z());
        double xe = t.pointA.X() + tz*(t.pointB.X() - t.pointA.X());
        double ye = t.pointA.Y() + tz*(t.pointB.Y() - t.pointA.Y());
        hRecoTS1XY->Fill(xe,ye);
      }
      // For 2, extrapolate to (4,1) roughly at 849
      // For 3, extrapolate to (5,0) roughly at 1142
      if (t.region == rb::Region::kRegion2){
        double tz = (849. - t.pointA.Z()) / (t.pointB.Z() - t.pointA.Z());
        double xe = t.pointA.X() + tz*(t.pointB.X() - t.pointA.X());
        double ye = t.pointA.Y() + tz*(t.pointB.Y() - t.pointA.Y());
        hRecoTS2XY->Fill(xe,ye);
      }
      if (t.region == rb::Region::kRegion3){
        double tz = (1142 - t.pointA.Z()) / (t.pointB.Z() - t.pointA.Z());
        double xe = t.pointA.X() + tz*(t.pointB.X() - t.pointA.X());
        double ye = t.pointA.Y() + tz*(t.pointB.Y() - t.pointA.Y());
        hRecoTS3XY->Fill(xe,ye);
      }
    }
  } // Entries

  // Data
  TChain *chain_evtsd = new TChain("recTree");  
  
  std::ifstream dataFile(data);
  std::string filenamed;

  if (dataFile.is_open()) {
    while (std::getline(dataFile, filenamed)) {
      chain_evtsd->Add(filenamed.c_str());
    }
    dataFile.close();
  }
  else {
    std::cerr << "Error opening data file list" << std::endl;
  }

  caf::StandardRecord* recd = 0;
  chain_evtsd->SetBranchAddress("rec", &recd);
  int nentriesd  = chain_evtsd->GetEntries();

  std::cout<<"Entries (data) = "<< chain_evtsd->GetEntries()<<std::endl;

  int potd = 0;

  for(int i=0;i<nentriesd;i++){
    chain_evtsd->GetEntry(i);

    bool useEvent = false;
//    if (rec->evtqual.hasssdhits) std::cout<<"ssd"<<std::endl;
//    if (recd->evtqual.hast0trb3) std::cout<<"trb3"<<std::endl;
//    if (recd->evtqual.hast0caen) std::cout<<"caen"<<std::endl;
//std::cout << rec->evtqual.hast0caen << std::endl;
//std::cout<<"..."<<std::endl;
    if (recd->evtqual.hasssdhits && recd->evtqual.hast0trb3 && recd->evtqual.hast0caen) useEvent = true;
    if (!useEvent) continue;

    potd++;
      int nclust=0;
      for (auto c : recd->cluster.clust){
        nclust++;
      }
      hClustData->Fill(nclust);

    if (IsSel(recd->vtxs.vtx, false)){
      ndatasel++;

      //int nclust=0;
      //for (auto c : recd->cluster.clust){
      //  nclust++;
      //}
      //hClustData->Fill(nclust);

      // Tracks
      caf::SRTrack& trk0 = recd->vtxs.vtx[0].beamtrk;
      caf::SRTrack& trk1 = recd->vtxs.vtx[0].sectrk[0];

      // Track segments
      caf::SRTrackSegment& ts1 = trk0.sgmnt[0];
      caf::SRTrackSegment& ts2 = trk1.sgmnt[0];
      caf::SRTrackSegment& ts3 = trk1.sgmnt[1];

      ROOT::Math::XYZVector ts1v((ts1.pointB.X() - ts1.pointA.X()), (ts1.pointB.Y() - ts1.pointA.Y()), (ts1.pointB.Z() - ts1.pointA.Z()));
      ROOT::Math::XYZVector ts2v((ts2.pointB.X() - ts2.pointA.X()), (ts2.pointB.Y() - ts2.pointA.Y()), (ts2.pointB.Z() - ts2.pointA.Z()));

      double acos = ts2v.Unit().Dot(ts1v.Unit());
      acos = TMath::Min(TMath::Max(acos, -1.), 1.);
      double recoScatteringSel = TMath::ACos(acos);

      hNSelRecoData->Fill(recoScatteringSel);

      // Extrapolate beam track upstream i.e. track segment 1
      double t = (-100. - trk0.sgmnt[0].pointA.Z())/(trk0.sgmnt[0].pointB.Z() - trk0.sgmnt[0].pointA.Z()) ;

      double x = trk0.sgmnt[0].pointA.X() + t*(trk0.sgmnt[0].pointB.X() - trk0.sgmnt[0].pointA.X());
      double y = trk0.sgmnt[0].pointA.Y() + t*(trk0.sgmnt[0].pointB.Y() - trk0.sgmnt[0].pointA.Y());

      hBeamProfileXYData->Fill(x,y);

      double beamanglexz = (ts1.pointB.X() - ts1.pointA.X()) / (ts1.pointB.Z() - ts1.pointA.Z());
      double beamangleyz = (ts1.pointB.Y() - ts1.pointA.Y()) / (ts1.pointB.Z() - ts1.pointA.Z());
      hRecoBeamAnglePxPzData->Fill(beamanglexz);
      hRecoBeamAnglePyPzData->Fill(beamangleyz);

      hRecoPz->Fill(trk1.mom.Z());
      hRecoPtot->Fill(trk1.mom.R());

      //double polar = sqrt(trk1.mom.X()*trk1.mom.X()+trk1.mom.Y()*trk1.mom.Y());
      //std::cout<<polar<<std::endl;

      double xz = trk1.mom.X()/trk1.mom.Z();
      double yz = trk1.mom.Y()/trk1.mom.Z();
      double polar = sqrt(xz*xz+yz*yz);
      //std::cout<<"dx/dz = "<<xz<<" and dy/dz = "<<yz<<std::endl;

      hLowMom->Fill(trk1.mom.R(),polar);
      hLowMomZoom->Fill(trk1.mom.R(),polar);
      hLowMomX->Fill(trk1.mom.R(),xz);
      hLowMomY->Fill(trk1.mom.R(),yz);

      hPolarData->Fill(polar);

      // get vertex position and plots     
      double vtx_z = recd->vtxs.vtx[0].pos.Z();
      hVertexData->Fill(vtx_z);
      //hVertex->Fill(trk1.posTrgt.Z());

    } //IsSel Data
 } // Data entries

  TFile* caf_out = new TFile("ana.root","RECREATE");

  // Efficiency
  TH1F *hEff = (TH1F*)hNSigSelTruth->Clone("hEff");
  hEff->Divide(hNSigSelTruth, hNSigTruth, 1.0, 1.0, "B");
  //hEff->Divide(hNSigTruth, 1, 1, "B");
  hEff->SetTitle("Efficiency; Scattering Angle [rad]; N_{sig,sel}/N_{sig}");
  hEff->Write();

  // Purity
  TH1F *hPur = (TH1F*)hNSelSigReco->Clone("hPur");
  //hPur->Divide(hNSelReco, 1, 1, "B");
  hPur->Divide(hNSelSigReco, hNSelReco, 1.0, 1.0, "B");
  hPur->SetTitle("Purity; Scattering Angle [rad]; N_{sel,sig}/N_{sel}");
  hPur->Write();

  hNSigTruth->Write();
  hNSigSelTruth->Write();
  hNSelReco->Write();
  hNSelSigReco->Write();

  hNSelRecoData->Write();

  // Cross section calculation
  double N_A = 6.02214076 * TMath::Power(10,23); // mol^-1
  double rho = 1.83; // g/cm^3
  double M = 12.0107; // g/mol
  double target_L = 2.; // cm
  double numberdensity = N_A*rho/M*target_L; // cm^-2
  double cm2tobarns = TMath::Power(10,-27); // cm^2/mb
  double numberdensitymb = numberdensity * cm2tobarns; //mb^-1
  //double binwidth = 0.0025;
  hP2Theta2->Sumw2();

  for (int i=0; i<hP2Theta2->GetNbinsX(); i++){
    double N_i = hP2Theta2->GetBinContent(i);
    double binwidth = hP2Theta2->GetBinWidth(i);
    hCrossSection->SetBinContent(i,N_i/pot/numberdensitymb/binwidth);
  }
  hCrossSection->SetTitle("Differential Cross Section; p_{beam}^{2}theta^{2} [(GeV/c)^{2}]; d#sigma/d(p_{beam}^{2}#theta^{2}) [mb/(GeV)^{2}]");
  hCrossSection->Write();

  for (int i=1; i<=hNSigSelTruth->GetNbinsX(); i++){
    double N_i = hNSelReco->GetBinContent(i);
    double binwidth = hNSelReco->GetBinWidth(i);
    hCrossSectionSelReco->SetBinContent(i,N_i/pot/numberdensitymb/binwidth);
  }
  hCrossSectionSelReco->SetTitle("Differential Cross Section; Scattering Angle [rad]; d#sigma/d#theta [mb]");
  hCrossSectionSelReco->Write();
  TH1F *hCrossSectionSelRecoFinal = (TH1F*) hCrossSectionSelReco->Clone("hCrossSectionSelRecoFinal");
  hCrossSectionSelRecoFinal->Multiply(hPur);
  hCrossSectionSelRecoFinal->Divide(hEff);
  hCrossSectionSelReco->SetTitle("Differential Cross Section; Scattering Angle [rad]; d#sigma/d#theta [mb]");
  hCrossSectionSelRecoFinal->Write();

  for (int i=1; i<=hNSigSelTruth->GetNbinsX(); i++){
    double N_i = hNSigSelTruth->GetBinContent(i);
    double binwidth = hNSigSelTruth->GetBinWidth(i);
    hCrossSectionSimReco->SetBinContent(i,N_i/pot/numberdensitymb/binwidth);
  }
  hCrossSectionSimReco->SetTitle("Differential Cross Section; Scattering Angle [rad]; d#sigma/d#theta [mb]");
  hCrossSectionSimReco->Write();
  TH1F *hCrossSectionSimRecoFinal = (TH1F*) hCrossSectionSimReco->Clone("hCrossSectionSimRecoFinal");
  hCrossSectionSimRecoFinal->Multiply(hPur);
  hCrossSectionSimRecoFinal->Divide(hEff);
  hCrossSectionSimReco->SetTitle("Differential Cross Section; Scattering Angle [rad]; d#sigma/d#theta [mb]");
  hCrossSectionSimRecoFinal->Write();

  for (int i=1; i<=hNSigTruth->GetNbinsX(); i++){
    double N_i = hNSigTruth->GetBinContent(i);
    double binwidth = hNSigTruth->GetBinWidth(i);
    hCrossSectionTruth->SetBinContent(i,N_i/pot/numberdensitymb/binwidth);
  }

  hCrossSectionTruth->SetTitle("Differential Cross Section; Scattering Angle [rad]; d#sigma/d#theta [mb]");
  hCrossSectionTruth->Write();

  //hNSelRecoData->Sumw2();
  double matejnd = 0.000179; 
  for (int i=1; i<=hNSelRecoData->GetNbinsX(); i++){
    double N_i = hNSelRecoData->GetBinContent(i);
    double binwidth = hNSelRecoData->GetBinWidth(i);
    double scale = 1.0 / (potd * matejnd * binwidth);

    //hCrossSectionScat->SetBinContent(i,N_i/pot/numberdensitymb/binwidth);
    hCrossSectionScat->SetBinContent(i, N_i * scale);
    hCrossSectionScat->SetBinError(i, sqrt(N_i) * scale);
  }

  //hPur->Sumw2();
  //hEff->Sumw2();
  //hCrossSectionScat->Sumw2();
  TH1F *hCrossSectionFinal = (TH1F*) hCrossSectionScat->Clone("hCrossSectionFinal");
  hCrossSectionFinal->Multiply(hPur);
  hCrossSectionFinal->Divide(hEff);

  hCrossSectionScat->SetTitle("Differential Cross Section; Scattering Angle [rad]; d#sigma/d#theta [mb]");
  hCrossSectionScat->Write();

  hCrossSectionFinal->SetTitle("Differential Cross Section; Scattering Angle [rad]; d#sigma/d#theta [mb]");
  hCrossSectionFinal->Write();  

  // Systematics Plots
  TH1F* hTotalError = new TH1F("hTotalError","hTotalError",24,0.,0.018);
  TH1F* hSyst = new TH1F("hSyst","hSyst",24,0.,0.018);
  TH1F* hStat = new TH1F("hStat","hStat",24,0.,0.018);
  
  for (int i = 1; i <= hRecoScattering->GetNbinsX(); i++) {
    double binwidth = hP2Theta2->GetBinWidth(i);
    double N = hRecoScattering->GetBinContent(i);
    double dN = hRecoScattering->GetBinError(i);

    //double sigma = N/potd/numberdensitymb/binwidth;
    //double dsigma = dN/potd/numberdensitymb/binwidth;
    double sigma = N/potd/matejnd/binwidth;
    double dsigma = dN/potd/matejnd/binwidth;

    hStat->SetBinContent(i,dsigma/sigma); // Set relative error
  } 

  hClustersVsPlane->SetTitle("Clusters Vs Plane; Plane; # Clusters");
  hClustersVsPlane->Write();

  hClusters->SetTitle("Clusters Distribution; # Clusters; Events (A.U.)");
  hClusters->Write();

  hClustersNotSel->SetTitle("If not IsSel: Clusters Distribution; # Clusters; Events (A.U.)");
  hClustersNotSel->Write();

  hClustersVsPlaneNotSel->SetTitle("If not IsSel: Clusters Vs Plane; Plane; # Clusters");
  hClustersVsPlaneNotSel->Write();

  hTrackSegmentsPerRegion->Write();
  hSpacePointsPerRegionSigSel->Write();
  hSpacePointsPerRegionNotSel->Write();
  hBeamProfileXYNotSel4->Write();
  hBeamProfileXYNotSel5->Write();

  hRecoScattering->SetTitle("Scattering Angle Distribution; Scattering Angle [rad]; Events (A.U.)");
  hRecoScattering->Write();

  hRecoBending->SetTitle("Bending Angle Distribution; Bending Angle [rad]; Events (A.U.)");
  hRecoBending->Write();

  hBendAngleRes->SetTitle("Bending Angle Resolution; Angle [rad]; Events (A.U.)");
  hBendAngleRes->Write();

  hBeamProfileXY->SetTitle("Beam Profile @ z = - 100; Position (X) [mm]; Position (Y) [mm]");
  hBeamProfileXY->Write();

  hBeamProfileXYData->SetTitle("Beam Profile @ z = - 100; Position (X) [mm]; Position (Y) [mm]");
  hBeamProfileXYData->Write();

  hVertexX->SetTitle("Reco Track Vertex X-Position; Position (X) [mm]; Events (A.U.)");
  hVertexX->Write();

  hVertexY->SetTitle("Reco Track Vertex Y-Position; Position (Y) [mm]; Events (A.U.)");
  hVertexY->Write();

  hVertexZ->SetTitle("Reco Track Vertex Z-Position; Position (Z) [mm]; Events (A.U.)");
  hVertexZ->Write();

  hP2Theta2->Write();

  hTrk0dXdZ->SetTitle("Beam Track Slope (dx/dz); dx/dz; Events (A.U.)");
  hTrk0dXdZ->Write();

  hTrk0dYdZ->SetTitle("Beam Track Slope (dy/dz); dy/dz; Events (A.U.)");
  hTrk0dYdZ->Write();

  hTrk1dXdZ->SetTitle("Reco Track Slope (dx/dz); dx/dz; Events (A.U.)");
  hTrk1dXdZ->Write();

  hTrk1dYdZ->SetTitle("Reco Track Slope (dy/dz); dy/dz; Events (A.U.)");
  hTrk1dYdZ->Write();

  hTrk1dXdZvsX->SetTitle("Reco Track Slope (dx/dz) vs Vertex X-Position; Position (X) [mm]; dx/dz");
  hTrk1dXdZvsX->Write();

  hTrk1dYdZvsY->SetTitle("Reco Track Slope (dy/dz) vs Vertex Y-Position; Position (Y) [mm]; dy/dz");
  hTrk1dYdZvsY->Write();

  hScatteringAngleResVsTrueAngle->Write();
  tScatteringAngleResVsTrueAngle->Write();

  hRecoTS1XY->Write();
  hRecoTS2XY->Write();
  hRecoTS3XY->Write();

  hMomentumRes->Write();

  hRecoBeamAnglePxPz->Write();
  hRecoBeamAnglePyPz->Write();

  hRecoBeamAnglePxPzData->Write();
  hRecoBeamAnglePyPzData->Write();

  hRecoBeamAnglePxPzSig->Write();
  hRecoBeamAnglePxPzSigSel->Write();

  TH1F *hEffAngle = (TH1F*)hRecoBeamAnglePxPzSigSel->Clone("hEffAngle");
  hEffAngle->Divide(hRecoBeamAnglePxPzSig);
  hEffAngle->Write();

  hRecoPz->Write();
  hRecoPtot->Write();

  TH1F *hMomCompData = (TH1F*)hRecoPtot->Clone("hMomCompData"); 
  hMomCompData->Scale(1.0/hMomCompData->Integral());
  hMomCompData->Write();

  TH1F *hMomCompSim = (TH1F*)hRecoPtotSim->Clone("hMomCompSim");
  hMomCompSim->Scale(1.0/hMomCompSim->Integral());
  hMomCompSim->Write();

  hLowMom->Write();
  hLowMomZoom->Write();
  hLowMomX->Write();
  hLowMomY->Write();

  hPolarSim->SetTitle("Polar Angle; #theta_{polar}; Events (A.U.)");
  hPolarSim->Write();
  hPolarData->SetTitle("Polar Angle; #theta_{polar}; Events (A.U.)");
  hPolarData->Write();

  // from data
  hVertexSim->SetTitle("Vertex Position; z [mm]; Events (A.U.)");
  hVertexSim->Write();

  hVertexData->SetTitle("Vertex Position; z [mm]; Events (A.U.)");
  hVertexData->Write();

  hScatResXZ->SetTitle("#theta_{xz} Resolution; #theta_{xz,true} - #theta_{xz,reco} [rad]; Events (A.U.)");
  hScatResXZ->Write();

  hScatResYZ->SetTitle("#theta_{yz} Resolution; #theta_{yz,true} - #theta_{yz,reco} [rad]; Events (A.U.)");
  hScatResYZ->Write();

  hScatteringAngleResolution2->SetTitle("Scattering Angle Resolution; #theta_{true} - #theta_{reco}; Events (A.U.)");
  hScatteringAngleResolution2->Write();

  for (int i=1; i<=hScatteringAngleMigrationMatrix->GetNbinsX(); i++){
    double diag = hScatteringAngleMigrationMatrix->GetBinContent(i, i);
    for (int j=1; j<=hScatteringAngleMigrationMatrix->GetNbinsY(); j++){
      double content = hScatteringAngleMigrationMatrix->GetBinContent(i,j);
      if (diag != 0) hMigrationMatrixRelative->SetBinContent(i,j,content/diag);
//        if (diag != 0) hMigrationMatrixRelative->SetBinContent(i,j,content/diag);
//      if (content != 0 && diag != 0) hMigrationMatrixRelative->SetBinContent(i,j,content/diag);
    }
  }
  hScatteringAngleMigrationMatrix->SetTitle("Scattering Angle Migration Matrix; True [rad]; Reco [rad]");
  hScatteringAngleMigrationMatrix->Write();

  hClustSim->Write();
  hClustData->Write();

  TCanvas *mc2 = new TCanvas("mc2","My canvas", 1200, 800);
  hScatteringAngleResolution2->SetStats(0);
  hScatteringAngleResolution2->Draw();
  mc2->SaveAs("scat_res.png");

  hMigrationMatrixRelative->SetTitle("Scattering Angle Migration Matrix; True [rad]; Reco [rad]");
  hMigrationMatrixRelative->SetStats(0);
  hMigrationMatrixRelative->Write();
  hMigrationMatrixRelative->Draw("COLZ");
  mc2->SaveAs("migration_matrix_relative.png");

  hScatResXZ->SetStats(0);
  hScatResXZ->Draw();
  mc2->SaveAs("scat_res_xz.png");

  hScatResYZ->SetStats(0);
  hScatResYZ->Draw();
  mc2->SaveAs("scat_res_yz.png");

  hEff->SetStats(0);
  hEff->SetMinimum(0.0);
  hEff->SetMaximum(1.0);
  hEff->Draw("HIST");
  mc2->SaveAs("eff.png");

  hPur->SetStats(0);
  hPur->SetMinimum(0.0);
  hPur->SetMaximum(1.0);
  hPur->Draw("HIST");
  mc2->SaveAs("pur.png");

  hCrossSectionFinal->SetStats(0);
  hCrossSectionFinal->SetMarkerStyle(20);
  hCrossSectionFinal->Draw("E1");
  hCrossSectionSimRecoFinal->SetStats(0);
  hCrossSectionSimRecoFinal->SetLineColor(kRed);
  hCrossSectionSimRecoFinal->SetLineWidth(2);
  hCrossSectionSimRecoFinal->Draw("histsame");
  hCrossSectionFinal->SetMinimum(10);
  hCrossSectionSimRecoFinal->SetMinimum(10);

  TLegend *legxs = new TLegend(0.6, 0.6, 0.88, 0.88);
  legxs->AddEntry(hCrossSectionFinal, "Data", "lep");
  legxs->AddEntry(hCrossSectionSimRecoFinal, "Simulation", "l");
  legxs->SetTextSize(0.05); 
  legxs->Draw();
  mc2->SetLogy();
  mc2->SaveAs("cross_section.png");
  //TF1 *gaus = new TF1("gaus", "gaus", 0.0089, 0.0092);
  //hPolar->Fit(gaus, "R");

  TF1 *fit = new TF1(
    "doubleGaus",
//    "gaus(0)",
    "gaus(0) + gaus(3) + gaus(6)",
    0.0065, 0.011
  );

//fit->SetParameters(2000, 0.0085, 0.0002);
  fit->SetParameters(2000, 0.00845, 0.0002, 190, 0.009, 0.00015, 450, 0.0083, 0.00025);
fit->FixParameter(0,3500);
fit->FixParameter(1, 0.00845);
//fit->FixParameter(2, 0.001376); 
fit->FixParameter(3, 199);
fit->FixParameter(4, 0.00899); //close to 0.009
fit->FixParameter(5, 0.00015); //close to 0.00015
fit->FixParameter(6, 411);
fit->FixParameter(7, 0.0083);
//fit->FixParameter(7, 0.0083);
fit->FixParameter(8, 0.00027);

  hPolarData->Fit(fit, "R");

  TCanvas *c = new TCanvas("c", "Double Gaussian Fit", 800, 600);
  hPolarData->Draw();
  fit->Draw("SAME");

double mean1  = fit->GetParameter(1);
double sigma1 = fit->GetParameter(2);
double mean2  = fit->GetParameter(4);
double sigma2 = fit->GetParameter(5);
double mean3  = fit->GetParameter(7);
double sigma3 = fit->GetParameter(8);

//fit->Print("V");

  c->SaveAs("double_gaussian_fit.png");

double xmin = 0.0065;
double xmax = 0.011;

TF1 *g1 = new TF1("g1", "gaus", xmin, xmax);
TF1 *g2 = new TF1("g2", "gaus", xmin, xmax);
TF1 *g3 = new TF1("g3", "gaus", xmin, xmax);

g1->SetParameters(fit->GetParameter(0),
                  fit->GetParameter(1),
                  fit->GetParameter(2));

g2->SetParameters(fit->GetParameter(3),
                  fit->GetParameter(4),
                  fit->GetParameter(5));

g3->SetParameters(fit->GetParameter(6),
                  fit->GetParameter(7),
                  fit->GetParameter(8));

double int1 = g1->Integral(xmin, xmax);
double int2 = g2->Integral(xmin, xmax);
double int3 = g3->Integral(xmin, xmax);

xmin=0.0082;

double intcutbeam = g1->Integral(xmin,0.0087);
double intcutbump = g2->Integral(xmin,0.0087);
double intcutbroad = g3->Integral(xmin,0.0087);

double totalIntegral = int1 + int2 + int3;

cout << "Integral of g1 = " << int1 << endl;
cout << "Integral of g2 = " << int2 << endl;
cout << "Integral of g3 = " << int3 << endl;
cout << "Total integral = " << totalIntegral << endl;
cout << "Background/Signal = " << intcutbump/(intcutbeam+intcutbroad) << endl;
cout << "(Larger Background)/Signal = " << (intcutbump+intcutbroad)/intcutbeam << endl;

g1->SetLineColor(kBlue);
g2->SetLineColor(kGreen + 2);
g3->SetLineColor(kMagenta);
g1->SetLineWidth(2);
g2->SetLineWidth(2);
g3->SetLineWidth(2);

g1->SetNpx(1000);
g2->SetNpx(1000);
g3->SetNpx(1000);
fit->SetNpx(2000);

hPolarData->SetStats(0);
hPolarData->Draw("E");
fit->SetLineColor(kRed);
fit->SetLineWidth(2);
fit->Draw("SAME");

g1->Draw("SAME");
g2->Draw("SAME");
g3->Draw("SAME");

TLegend *leg = new TLegend(0.60, 0.65, 0.88, 0.88);
leg->AddEntry(hPolarData, "Data", "lep");
leg->AddEntry(fit, "Total fit", "l");
leg->AddEntry(g1, "Gaussian 1", "l");
leg->AddEntry(g2, "Gaussian 2", "l");
leg->AddEntry(g3, "Gaussian 3", "l");
leg->Draw();

c->SaveAs("triple_gaussian_components.png");

  TCanvas *c2 = new TCanvas("c2", "Data and Simulation Comparison", 1200, 800);
hMomCompData->SetTitle("Momentum Comparison");
hMomCompData->GetXaxis()->SetTitle("p_{tot} [GeV/c]");
hMomCompData->GetYaxis()->SetTitle("Events (A.U.)");
//hMomCompData->GetYaxis()->SetTitleOffset(0.98);
hMomCompData->SetLineColor(kBlue);
hMomCompData->SetMarkerColor(kBlue);
hMomCompData->SetMinimum(0);
hMomCompData->SetMaximum(0.01);
hMomCompSim->SetLineColor(kRed);
hMomCompSim->SetMarkerColor(kRed);

TLegend *legcomp = new TLegend(0.6, 0.6, 0.88, 0.88);
legcomp->AddEntry(hMomCompData, "Data", "l");
legcomp->AddEntry(hMomCompSim, "Simulation", "l");
legcomp->SetTextSize(0.05);

hMomCompData->SetStats(0);
hMomCompSim->SetStats(0);
hMomCompData->Draw("hist");
hMomCompSim->Draw("histsame");
legcomp->Draw();
c2->SaveAs("momcomp.png");

  std::cout<<"Nsig = "<<nsig<<std::endl;
  std::cout<<"Nsigsel = "<<nsigsel<<std::endl;

  std::cout<<"Ndatasel = "<<ndatasel<<std::endl;

  std::cout<<"Not sel, yes sig, event with >5 photons downstream: "<<photonevent<<std::endl;
  std::cout<<"Not sel, yes sig, event with electrons downstream: "<<electronevent<<std::endl;

  std::cout<<"Not sel = "<<notsel<<std::endl;
  std::cout<<"Not sel yes sig = "<<notselyessig<<std::endl;
  std::cout<<"Not sel yes sig no downstream space points= "<<notselyessig_nodownstreamspacepoints<<std::endl;
  std::cout<<"Not sel yes sig no region 2 space points= "<<notselyessig_nodownstreamspacepointsreg2<<std::endl;
  std::cout<<"Not sel yes sig no space points regions 2 and 3 = "<<nsys_none_reg2and3<<std::endl;

  std::cout<<"Not sel yes sig too many space points (region 3) = "<<notselyessig_toomany<<std::endl;
  std::cout<<"Not sel yes sig too many space points (region 2) = "<<notselyessig_toomany_reg2<<std::endl;
  std::cout<<"Not sel yes sig too many space points regions 2 and 3 = "<<nsys_toomany_reg2and3<<std::endl;

  std::cout<<"Not sel yes sig too many clusters = "<<toomanyclust<<std::endl;

  std::cout<<"Other = "<<other<<std::endl;

std::cout << "NSYS with zero hits: "
          << zeroHitsCount << std::endl;

std::cout << "NSYS with multiple hits in any station: "
          << multipleHitsCount << std::endl;

std::cout << "Exactly one hit in every station: "
          << exactlyOneHitCount << std::endl;

std::cout << "Not enough hits: "
          << notEnough << std::endl;

std::cout << "Multiple hits: "
          << extra << std::endl;

std::cout << "Just enough hits: "
          << justEnough << std::endl;

std::cout<< "Electrons found in truth"<<e_found<<std::endl;

  std::cout<<"Not sel yes sig electrons in truth = "<<notselyessig_electron<<std::endl;
  //std::cout<<"Two or more clusters but after the target = "<<dontcare<<std::endl;

std::cout<<"POT for data: "<<potd<<std::endl;
std::cout<<"POT (sim) = "<<pot<<std::endl;

  caf_out->Close();
}
bool IsSigSimple(std::vector<caf::SRSimpleTruth> beamtruth, std::vector<caf::SRSimpleTruth> sectruth)
{
  std::vector<caf::SRSimpleTruth> one_particle11;
  std::vector<caf::SRSimpleTruth> one_particle20;
  std::vector<caf::SRSimpleTruth> allbeamparticles;
  std::vector<caf::SRSimpleTruth> vbeamparticles;

  int ssd11 = 0; int ssd20 = 0;
  int beamparticles = 0;
  bool good = false;

  for (size_t j=0; j<beamtruth.size(); ++j) {
    caf::SRSimpleTruth& h = beamtruth[j];
    allbeamparticles.push_back(h);
  }
  for (size_t j=0; j<sectruth.size(); ++j) {
    caf::SRSimpleTruth& h = sectruth[j];
    allbeamparticles.push_back(h);
  }

  for (size_t j=0; j<allbeamparticles.size(); ++j) {
    caf::SRSimpleTruth& h = allbeamparticles[j];

    if (h.station <= 1){
      beamparticles++;
      vbeamparticles.push_back(h);
    }
    if (h.station == 1 && h.plane == 1){
      if (h.pdgCode == 2212){
        one_particle11.push_back(h);
        ssd11++; }
    }
    if (h.station == 2 && h.plane == 0){
      if (h.pdgCode == 2212){
        one_particle20.push_back(h);
        ssd20++; }
    }
  }

  if (one_particle11.size() > 1){
    for (size_t j=0; j+1<one_particle11.size(); ++j) {
      if (std::abs(one_particle11[j].strip - one_particle11[j+1].strip) <= 1) ssd11--;
    }
  }
  if (one_particle20.size() > 1){
    for (size_t j=0; j+1<one_particle20.size(); ++j) {
      if (std::abs(one_particle20[j].strip - one_particle20[j+1].strip) <= 1) ssd20--;
    }
  }
  if (vbeamparticles.size() > 1){
    for (size_t j=0; j+1<vbeamparticles.size(); ++j) {
      if (std::abs(vbeamparticles[j].strip - vbeamparticles[j+1].strip) <= 1) beamparticles--;
    }
  }

  if (ssd11 == 1 && ssd20 == 1 && beamparticles == 4) good = true;
  //if (good) std::cout<<"This is Signal"<<std::endl;
  //else std::cout<<"This is NotSignal"<<std::endl;
  return good;

}
void getPOT(caf::SRTruth& truth){
  std::vector<caf::SRTrueSSDHits> vbeamparticles;

  int beamparticles = 0;

  for (size_t j=0; j<truth.truehits.truehits.size(); ++j) {
    caf::SRTrueSSDHits& h = truth.truehits.truehits[j];

    if (h.station <= 1 && h.pid == 2212){
      beamparticles++;
      vbeamparticles.push_back(h);
    }
  }

  if (vbeamparticles.size() > 1){
    for (size_t j=0; j+1<vbeamparticles.size(); ++j) {
      if (std::abs(vbeamparticles[j].strip - vbeamparticles[j+1].strip) <= 1) beamparticles--;
    }
  }

  if (beamparticles == 4) pot++;
}
bool IsSig(caf::SRTruth& truth, std::vector<caf::SRTrackSegment> seg)
{
  std::vector<caf::SRTrueSSDHits> one_particle11;
  std::vector<caf::SRTrueSSDHits> one_particle20;
  std::vector<caf::SRTrueSSDHits> vbeamparticles;

  int ssd11 = 0; int ssd20 = 0;
  int beamparticles = 0;
  bool good = false;

  for (size_t j=0; j<truth.truehits.truehits.size(); ++j) {
    caf::SRTrueSSDHits& h = truth.truehits.truehits[j];

    if (h.station <= 1 && h.pid == 2212){
      beamparticles++;
      vbeamparticles.push_back(h);
    }
   if (h.station == 1 && h.plane == 1){
      if (h.pid == 2212){
        one_particle11.push_back(h);
        ssd11++; }
      //else if (h.pid == 11) std::cout<<"Electron with DE = "<<h.dE<<std::endl;
      //else std::cout<<"Other pdg = "<<h.pid<<std::endl;
    }
    if (h.station == 2 && h.plane == 0){
      if (h.pid == 2212){
        one_particle20.push_back(h);
        ssd20++; }
      //else if (h.pid == 11) std::cout<<"Electron with DE = "<<h.dE<<std::endl;
      //else std::cout<<"Other pdg = "<<h.pid<<std::endl;
    }
  }

  if (one_particle11.size() > 1){
    for (size_t j=0; j+1<one_particle11.size(); ++j) {
      if (std::abs(one_particle11[j].strip - one_particle11[j+1].strip) <= 1) ssd11--;
    }
  }
  if (one_particle20.size() > 1){
    for (size_t j=0; j+1<one_particle20.size(); ++j) {
      if (std::abs(one_particle20[j].strip - one_particle20[j+1].strip) <= 1) ssd20--;
    }
  }
  if (vbeamparticles.size() > 1){
    for (size_t j=0; j+1<vbeamparticles.size(); ++j) {
      if (std::abs(vbeamparticles[j].strip - vbeamparticles[j+1].strip) <= 1) beamparticles--;
    }
  }

  //std::cout<<"ssd11 = "<<ssd11<<" and ssd20 = "<<ssd20<<std::endl;

  int nts1 = 0;
  for (auto t : seg){
    if (t.region == rb::Region::kRegion1) nts1++;
  }

  //if (beamparticles == 4) pot++;

  if (nts1 == 1 && ssd11 == 1 && ssd20 == 1 && beamparticles == 4) good = true;
  //if (good) std::cout<<"This is Signal"<<std::endl;
  //else std::cout<<"This is NotSignal"<<std::endl;
  return good;

}
bool IsSel(std::vector<caf::SRVertex> vtx, bool sim)
{
  bool sigsel = false;
//  if (vtx.size() == 1 && vtx[0].nsectrk == 1) sigsel = true;

  if (vtx.size() == 1 && vtx[0].nsectrk == 1){
    auto trk1 = vtx[0].sectrk[0];
    double mom = trk1.mom.Z();
    //double mom = vtx[0].sectrk[0].mom.Z();

    double xz = trk1.mom.X()/trk1.mom.Z();
    double yz = trk1.mom.Y()/trk1.mom.Z();
    double polar = sqrt(xz*xz+yz*yz);

//    if (sim) sigsel = true;
//    else{
    //mom -= mom*0.05;
//      if (mom >= 80){
//    if (polar < 0.0087){ // && polar > 0.0082){
      if (mom >= 80){
        if (vtx[0].pos.Z() > 100 && vtx[0].pos.Z() < 900){
          sigsel = true;
	}
      }
//    } 
//    }
  }

  return sigsel;
}

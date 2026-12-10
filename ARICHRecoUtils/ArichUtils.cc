////////////////////////////////////////////////////////////////////////
///// \brief   ARICH_UTILS class 
///// \author  mdallolio
///// \date
//////////////////////////////////////////////////////////////////////////

#include <stdio.h>
#include <algorithm>
#include <string>
#include <ostream> 
#include <iostream>
#include <cstddef>
#include "TRandom3.h"
#include "TMath.h"
#include "CLHEP/Random/Randomize.h"

#include "Geometry/service/GeometryService.h"
#include "ARICHRecoUtils/ArichUtils.h"
#include "ARICHRecoUtils/Particle.h"
#include <map>
#include <unordered_map>

const int NUMPARTICLES = 3;
const double MASSES[NUMPARTICLES] = {0.1395701, 0.493677, 0.938272};
const char* PNAMES[NUMPARTICLES] = {"Pion", "Kaon", "Proton"};
const std::vector<double> ARICHBins = {-78, -72.7, -66.7, -60.7, -54.7, -48.7, -42.7, -36.7, -30.45, -24.25, -18, -12, -6, 0, 6, 12, 18, 24.25, 30.45, 36.7, 42.7, 48.7, 54.7, 60.7, 66.7, 72.7, 78};

namespace arichreco
{

   // Detector/Arich are only created by SetUpDet/SetUpArich, but the destructor deletes
   // both: they must start null, or a utils object that never ran SetUp* (MakeRing,
   // GetDataML, services) crashes in ~ARICH_UTILS at end of job.
   ARICH_UTILS::ARICH_UTILS() : Detector(nullptr), Arich(nullptr) {
    }
//=======================================================//
   ARICH_UTILS::~ARICH_UTILS() { 
    delete Detector;
    delete Arich;
    }
//=======================================================//
   void ARICH_UTILS::SetUpDet(double PDdarkrate, double PDwin, double PDfillfactor, double PDzpos, TString file, int Nevents) { 
	fNevents = Nevents;
	PDfile = file;
	Detector = new arichreco::Detector(true, PDdarkrate, PDwin, PDfillfactor, PDzpos, PDfile);
   }
//=======================================================//
   void ARICH_UTILS::SetUpArich(double up_n, double down_n, double up_pos, double down_pos, double up_thick, double down_thick) {
	Arich = new arichreco::Arich(Detector, up_n, down_n, up_pos, down_pos, up_thick, down_thick);
   }
//=======================================================//

void ARICH_UTILS::SetNoiseMap(const TString& file, const TString& hist,
                                double meanOccupancy, double floor)
  {
    fHaveNoiseMap = false;
    if (file.IsNull() || meanOccupancy <= 0.) return;   // disabled -> scalar darkrate
    TFile f(file);
    TH2D* h = (TH2D*)f.Get(hist);
    if (!h) return; 
    fNoiseMap = *h;
    fNoiseMap.SetDirectory(nullptr);
    // floor first: a zero bin gives log(1-exp(0)) = -inf on any hit there
    for (int i = 0; i <= fNoiseMap.GetNcells(); ++i)
    if (fNoiseMap.GetBinContent(i) < floor) fNoiseMap.SetBinContent(i, floor);
	double mean = fNoiseMap.Integral() / fNoiseMap.GetNbinsX() / fNoiseMap.GetNbinsY();
	 if (mean > 0.) fNoiseMap.Scale(meanOccupancy / mean);
	 fHaveNoiseMap = true;
  }

//=======================================================//
   TH2D* ARICH_UTILS::DigsToHist(std::vector<std::pair<int, int>> cluster) {
	TH2D *fARICHNHitsPxl = new TH2D();        
	fARICHNHitsPxl->GetXaxis()->SetTitle("X (mm)");
	fARICHNHitsPxl->GetYaxis()->SetTitle("Y (mm)");
	fARICHNHitsPxl->SetBins(ARICHBins.size() - 1, ARICHBins.data(), ARICHBins.size() - 1, ARICHBins.data());
 	art::ServiceHandle<emph::cmap::ChannelMapService> cmap;	
	for (size_t i = 0; i < cluster.size(); i++) {
		int board = cluster[i].first;
		int channel = cluster[i].second; 
		emph::cmap::EChannel echan(emph::cmap::TRB3, board, channel);
		emph::cmap::DChannel dchan = cmap->DetChan(echan);
		int pmt = dchan.HiLo();
		int dch = dchan.Channel();
			
		int pxlxbin0 = 25 - pmt * 9 + (pmt / 3) * 27;
		int pxlybin0 = (pmt / 3) * 9;
		int pmtrow = dch / 8;
		int pmtcol = dch - pmtrow * 8;
		int pxlxbin = pxlxbin0 - pmtcol;
		int pxlybin = pxlybin0 + pmtrow;
		double pxlx = fARICHNHitsPxl->GetXaxis()->GetBinCenter(pxlxbin+1);
		double pxly = fARICHNHitsPxl->GetYaxis()->GetBinCenter(pxlybin+1);
		fARICHNHitsPxl->Fill(pxlx, pxly);
	}
	return fARICHNHitsPxl;
	delete fARICHNHitsPxl;
  }
//=======================================================//
double ARICH_UTILS::EchanToBin(std::pair<int,int> dig){

  TH2D *fARICHNHitsPxl = new TH2D();
  fARICHNHitsPxl->SetBins(ARICHBins.size() - 1, ARICHBins.data(), ARICHBins.size() - 1, ARICHBins.data());
  art::ServiceHandle<emph::cmap::ChannelMapService> cmap;
   int board = dig.first;
   int channel = dig.second;
   emph::cmap::EChannel echan(emph::cmap::TRB3, board, channel);
   emph::cmap::DChannel dchan = cmap->DetChan(echan);
   int pmt = dchan.HiLo();
   int dch = dchan.Channel();
   int pxlxbin0 = 25 - pmt * 9 + (pmt / 3) * 27;
   int pxlybin0 = (pmt / 3) * 9;
   int pmtrow = dch / 8;
   int pmtcol = dch - pmtrow * 8;
   int pxlxbin = pxlxbin0 - pmtcol;
   int pxlybin = pxlybin0 + pmtrow;
   int pxlx = fARICHNHitsPxl->GetXaxis()->GetBinCenter(pxlxbin + 1);
   int pxly = fARICHNHitsPxl->GetYaxis()->GetBinCenter(pxlybin + 1);
 
   int bin = (double)fARICHNHitsPxl->FindBin(pxlx,pxly);
   delete fARICHNHitsPxl;

   return bin; 

} 
//=======================================================//
bool ARICH_UTILS::EchanToXY(const std::pair<int,int>& dig, double& x, double& y)
{
static const std::vector<double> kCentre = [](){
    std::vector<double> c(ARICHBins.size() - 1);
    for (size_t i = 0; i + 1 < ARICHBins.size(); ++i)
      c[i] = 0.5 * (ARICHBins[i] + ARICHBins[i+1]);
    return c;
  }();
  const int nbin = (int)kCentre.size();

  art::ServiceHandle<emph::cmap::ChannelMapService> cmap;
  emph::cmap::EChannel echan(emph::cmap::TRB3, dig.first, dig.second);
  emph::cmap::DChannel dchan = cmap->DetChan(echan);

  const int pmt = dchan.HiLo();
  const int dch = dchan.Channel();
  if (pmt < 0 || pmt > 8 || dch < 0 || dch > 63) return false;

  const int pxlxbin0 = 25 - pmt * 9 + (pmt / 3) * 27;
  const int pxlybin0 = (pmt / 3) * 9;
  const int pmtrow   = dch / 8;
  const int pmtcol   = dch - pmtrow * 8;
  const int pxlxbin  = pxlxbin0 - pmtcol;
  const int pxlybin  = pxlybin0 + pmtrow;

  if (pxlxbin < 0 || pxlxbin >= nbin || pxlybin < 0 || pxlybin >= nbin) return false;

  x = kCentre[pxlxbin];
  y = kCentre[pxlybin];
  return true;
}

//=======================================================//
 TGraph2D* ARICH_UTILS::DigsToHist(std::vector<std::pair<int,int>> cluster, std::vector<float> cluster_times){

  TGraph2D *g = new TGraph2D();

  TH2D *fARICHNHitsPxl = new TH2D();fARICHNHitsPxl->SetBins(ARICHBins.size() - 1, ARICHBins.data(), ARICHBins.size() - 1, ARICHBins.data());

  art::ServiceHandle<emph::cmap::ChannelMapService> cmap;
  for (size_t i = 0; i < cluster.size(); i++) {
       int board = cluster[i].first;
       int channel = cluster[i].second;
       emph::cmap::EChannel echan(emph::cmap::TRB3, board, channel);
       emph::cmap::DChannel dchan = cmap->DetChan(echan);
       int pmt = dchan.HiLo();
       int dch = dchan.Channel();

       int pxlxbin0 = 25 - pmt * 9 + (pmt / 3) * 27;
       int pxlybin0 = (pmt / 3) * 9;
       int pmtrow = dch / 8;
       int pmtcol = dch - pmtrow * 8;
       int pxlxbin = pxlxbin0 - pmtcol;
       int pxlybin = pxlybin0 + pmtrow;
       int pxlx = fARICHNHitsPxl->GetXaxis()->GetBinCenter(pxlxbin + 1);
       int pxly = fARICHNHitsPxl->GetYaxis()->GetBinCenter(pxlybin + 1);
      
	g->SetPoint(i,pxlx, pxly, cluster_times[i]);
  }

  delete fARICHNHitsPxl;
  return g;
}
//=======================================================//
  double ARICH_UTILS::computeLogLikelihood(TH2D* event, TH2D* distribution) {
     double darkrate = Detector->getDarkRate() * Detector->getWin();
     int nBins = event->GetNcells();
     int test = distribution->GetNcells();
     double logLikelihood = 0.;
     if (nBins != test) {
	std::cerr << "ERROR: Bin Mismatch" << std::endl;
	throw "Bin Mismatch Error";
     }
		
     for (int i = 1; i <= nBins; i++) {
	double lambda = distribution->GetBinContent(i);
	if (!fHaveNoiseMap) lambda += darkrate;  // legacy path
	if (lambda <= 0.) lambda = 1e-9;  
	// w = hit weight of the pixel, clipped to [0, 1]: a pixel is counted as w * hit +
	// (1 - w) * no-hit. Plain hit counts give w = 0 or 1, i.e. exactly the binary LL;
	// ringNN-weighted pixels (P in [0, 1]) contribute in proportion to P.
	const double w = std::min(1., std::max(0., event->GetBinContent(i)));
	logLikelihood += w * log(1 - exp(-lambda)) + (1. - w) * (-lambda);
	}
    return -2 * logLikelihood;
}
//=======================================================//
double ARICH_UTILS::calcBeta(int particlei, double mom) {
	double M = MASSES[particlei];
	return sqrt(1. / (1. + M * M / (mom * mom)));
}
//=======================================================//
double ARICH_UTILS::calcP(double mass, double beta) {
	return sqrt(mass * mass / (pow(beta, -2) - 1));	
}
//=======================================================//
std::vector<double> ARICH_UTILS::IdentifyMultiParticle(TH2D* hist, int np, std::vector<double> mom, 
	 std::vector<TVector3> pos0s,std::vector<TVector3> dir0s) {

	std::vector<std::vector<TH2D>> calculatedPdfs;
	std::vector<double> LogLike;
	TH2D calculatedPdf;

	for (int i = 0; i < np; i++) {
		std::vector<TH2D> particleiCalculatedPdfs;
		hypothesis.pos = pos0s[i];
		hypothesis.dir = dir0s[i];
			
		for (int p = 0; p < NUMPARTICLES; p++) { 
			//NUMPARTICLES = number of possible particles for now = 3	
			hypothesis.beta =  calcBeta(p, mom[i]);
			hypothesis.name = PNAMES[p];
			
			calculatedPdf = Arich->calculatePdf(hypothesis, Form("pdf_%i_%i", i, p),fNevents);
			particleiCalculatedPdfs.push_back(calculatedPdf);
		}
		calculatedPdfs.push_back(particleiCalculatedPdfs);
		particleiCalculatedPdfs.clear();
	}

	int numCombinations = TMath::Power(NUMPARTICLES, np);
	double minLoglikelihood = 1E10;
	TH2D *hs = nullptr;
			
	for (int i = 0; i < numCombinations; i++) {
		int index = i;
		if (i > 0 && hs != 0 && hs != nullptr) { delete hs; hs = nullptr; }
		char* stackedTitle = Form("PDF%i", i);
		//int combination[np];
		for (int k=np-1; k>=0; k--) { 
			int p = index % NUMPARTICLES;
			index = index / NUMPARTICLES;
			//combination[k] = p;
			stackedTitle = Form("%s_%s", stackedTitle, PNAMES[p]);
			if(k==np-1) {
				hs=(TH2D*)calculatedPdfs[k][p].Clone();
			}
			else for(int j=1;j<=calculatedPdfs[k][p].GetNcells();j++) {
				hs->SetBinContent(j,hs->GetBinContent(j)+ calculatedPdfs[k][p].GetBinContent(j));
			}
			
		}
			//hs->SetTitle(stackedTitle);
		double logLikelihood = computeLogLikelihood(hist, hs);
		LogLike.push_back(logLikelihood);
	}
	if (hs != nullptr) { delete hs; hs = nullptr; }
	calculatedPdfs.clear();
	return LogLike;		
		
} //end IdentifyMultiParticle

//.......................................................................
std::vector<double> ARICH_UTILS::identifyParticle(TH2D* eventHist, float particleMom, TVector3 pos0, TVector3 dir0) {

		std::vector<double> loglikes;
		particleInfoStruct hypothesis;
		hypothesis.pos = pos0;
		hypothesis.dir = dir0;
		for(int particleId = 0; particleId < NUMPARTICLES; particleId++) {
			char* particleName = (char*) PNAMES[particleId];
			double betaGuess = calcBeta(particleId, particleMom);
			hypothesis.beta = betaGuess;
			TH2D calculatedPdf = Arich->calculatePdf(hypothesis, particleName, fNevents);
			double logLikelihood = computeLogLikelihood(eventHist, &calculatedPdf);
			loglikes.push_back(logLikelihood);
		}
		return loglikes;
	}

	//.......................................................................
	std::vector<std::vector<TH2D>> ARICH_UTILS::GetPDFs(int np, std::vector<double> mom,
	std::vector<TVector3> pos0s,std::vector<TVector3> dir0s) {
		std::vector<std::vector<TH2D>> calculatedPdfs;
		std::vector<double> LogLike;
		for (int i = 0; i < np; i++) {
			std::vector<TH2D> particleiCalculatedPdfs;
			arichreco::particleInfoStruct hypothesis;
			hypothesis.pos = pos0s[i];
			hypothesis.dir = dir0s[i];
			for (int p = 0; p < NUMPARTICLES; p++) { //NUMPARTICLES = number of possible particles for now = 3

				hypothesis.beta =  calcBeta(p, mom[i]);
				hypothesis.name = PNAMES[p];

				TH2D calculatedPdf = Arich->calculatePdf(hypothesis, Form("pdf_%i_%i", i, p),fNevents);
				if (fHaveNoiseMap) {
				if (calculatedPdf.GetNcells() != fNoiseMap.GetNcells()) throw cet::exception("ARICHReco") << "noise map binning != PDF binning";	
				      calculatedPdf.Add(&fNoiseMap);
				}
				particleiCalculatedPdfs.push_back(calculatedPdf);
			}
			calculatedPdfs.push_back(particleiCalculatedPdfs);
		}
		return calculatedPdfs;
	}
	 //.......................................................................
	 std::vector<TH2D> ARICH_UTILS::GetPDF(double mom, TVector3 pos0s, TVector3 dir0s) {
                std::vector<TH2D> calculatedPdfs;
                arichreco::particleInfoStruct hypothesis;
                hypothesis.pos = pos0s;
                hypothesis.dir = dir0s;
                for (int p = 0; p < NUMPARTICLES; p++) { //NUMPARTICLES = number of possible particles for now = 3

                hypothesis.beta =  calcBeta(p, mom);
                hypothesis.name = PNAMES[p];

                TH2D calculatedPdf = Arich->calculatePdf(hypothesis, Form("pdf_%i_%i", 0, p),fNevents);
                if (fHaveNoiseMap) {
                if (calculatedPdf.GetNcells() != fNoiseMap.GetNcells()) throw cet::exception("ARICHReco") << "noise map binning != PDF binning";
                calculatedPdf.Add(&fNoiseMap);
                }    
                    
                calculatedPdfs.push_back(calculatedPdf);
                }
                return calculatedPdfs;
        }
	
	//.......................................................................
	std::vector<double> ARICH_UTILS::recoCherenkov(TH2Poly* eventHist, int nDetected, std::vector<TVector3> pos0s, std::vector<TVector3> dir0s) {
		
		TVector3 hiti, diri;
		std::vector<std::vector<double>> theta_bin(nDetected);
		std::vector<double> thetasC;
		double thetai, thetaC = 0;

		TList *binlist=eventHist->GetBins();
		TH2PolyBin *thisBin;

		for(int np = 0; np < nDetected; np ++) {
			for(int j=0;j<eventHist->GetNumberOfBins();j++) {
				if(eventHist->GetBinContent(j+1) < 1e-6) continue;
				thisBin=(TH2PolyBin*)binlist->At(j);
				hiti[0] = ((thisBin->GetXMax()+thisBin->GetXMin())/2 - pos0s[np][0])/10; // dividing by 2 and convert it to cm
				hiti[1] = ((thisBin->GetYMax()+thisBin->GetYMin())/2 - pos0s[np][1])/10; // dividing by 2 and convert it to cm
				hiti[2] =  Detector->getDist();   //already in cm
				diri = hiti.Unit();
				thetai = diri.Angle(dir0s[np]) * 180 / TMath::Pi();
				theta_bin[np].push_back(thetai);
			}
			std::unordered_map<double, int> frequency;
			for (double num : theta_bin[np]) {
				num = static_cast<double>(static_cast<int>(num * 20.)) / 20.;  //precision to 0.05 degrees
				frequency[num]++;
			}
			double mode = 0;
			int maxFrequency = 0;
			for (const auto& pair : frequency) {
				std::cout << pair.first << " freq " << pair.second << std::endl;
				if (pair.second > maxFrequency) {
				maxFrequency = pair.second;     
							mode = pair.first; 
				} 
			} 
			thetasC.push_back(mode);
		}
		return thetasC;
		thetasC.clear();
 } //end recoCherenkov

} // end namespace arichreco

////////////////////////////////////////////////////////////////////////
///// \brief   Definition of ARICH_UTILS class
///// \author  mdallolio
///// \date
//////////////////////////////////////////////////////////////////////////
#ifndef ARICH_UTILS_H
#define ARICH_UTILS_H

#include "ChannelMap/service/ChannelMapService.h"

#include "ARICHRecoUtils/Detector.h"
#include "ARICHRecoUtils/Arich.h"
#include "ARICHRecoUtils/HoughFitter.h"
#include "TFile.h"
#include "TGraph2D.h"
#include "Geometry/Geometry.h"

#include "TVector3.h"
#include <map>

namespace arichreco{

    class ARICH_UTILS {

	public: 

	ARICH_UTILS();
	//ARICH_UTILS(std::string fParamsFile);
	void SetUpDet(double PDdarkrate, double PDwin, double PDfillfactor, double PDzpos,TString PDfile, int Nevents);
	void SetUpArich(double up_n, double down_n, double up_pos, double down_pos, double up_thick, double down_thick);
	~ARICH_UTILS();

	double computeLogLikelihood(TH2D* event, TH2D* distribution);
	double EchanToBin(std::pair<int,int> dig); 
	bool EchanToXY(const std::pair<int,int>& dig, double& x, double& y);

	std::vector<double> recoCherenkov(TH2Poly* eventHist, int nDetected, std::vector<TVector3> pos0s, std::vector<TVector3> dir0s);	
	
	TH2D* DigsToHist(std::vector<std::pair<int,int>> cluster);
	TGraph2D* DigsToHist(std::vector<std::pair<int,int>> cluster, std::vector<float> cluster_times);

	std::vector<double> IdentifyMultiParticle(TH2D* hist, int np, std::vector<double> mom, std::vector<TVector3> pos0s,std::vector<TVector3> dir0s);
	std::vector<double> identifyParticle(TH2D* eventHist, float  particleMom, TVector3 pos0, TVector3 dir0);
	
	std::vector<std::vector<TH2D>> GetPDFs(int np, std::vector<double> mom,  std::vector<TVector3> pos0s,std::vector<TVector3> dir0s);
	std::vector<TH2D> GetPDF(double mom, TVector3 pos0s, TVector3 dir0s);

	double calcBeta(int particlei, double mom);
	double calcP(double mass, double beta);
	
	void SetNoiseMap(const TString& file, const TString& hist, double meanOccupancy, double floor = 1e-4);
	std::map<std::string, double> GetMap() const {return Particle_LogLike;};
	TString GetFile() const{return PDfile;};

	
	private:
        double PDdarkrate;
	double PDwin;
	double PDfillfactor;
	double PDzpos;
	TString PDfile;

	double up_n;
	double up_pos;
	double up_thick;
	double down_n;
	double down_pos;
	double down_thick;

	int fNevents; 	
	std::vector<double>  fLogLike;
	arichreco::Detector *Detector = nullptr;   // set by SetUpDet/SetUpArich only; the dtor deletes both
        arichreco::Arich    *Arich = nullptr;
	arichreco::particleInfoStruct hypothesis;
	
	std::map<std::string, double> Particle_LogLike;
	TH2D   fNoiseMap;
    	bool   fHaveNoiseMap = false;
    };

} //end arichreco
#endif

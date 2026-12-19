#include <iostream>
#include <vector>
#include <cmath>
#include <string>

#include "TCanvas.h"
#include "TH1D.h"
#include "TLegend.h"
#include "TFile.h"
#include "TString.h"
#include "TStyle.h"

using namespace std;

void DrawSystematics(){

  const int nBins = 10;
  double edges[nBins + 1] = {0.0, 0.00075, 0.00150, 0.00225, 0.003, 0.0045, 0.006, 0.009, 0.012, 0.015, 0.018};

  double xmin = 0;
  double xmax = 0.018;

  vector<double> hAlign = {0.00505738,0.173637,0.0226414,0.0196139,0.0104923,
                           0.0141145,0.0141735,0.0196088,0.0146366,0.0185473};

  vector<double> hAlignZ = {0.000715187,0.0272002,0.006915,0.00826906,0.0068561,
		            0.0106566,0.00946692,0.0141307,0.00507189,0};

  vector<double> hTarget = {0.02,0.02,0.02,0.02,0.02,0.02,0.02,0.02,0.02,0.02};

  vector<double> hBeam = {0.015,0.015,0.015,0.015,0.015,0.015,0.015,0.015,0.015,0.015};

  vector<double> hMagneticField = {0.0355,0.0355,0.0355,0.0355,0.0355,0.0355,0.0355,0.0355,0.0355,0.0355};
  
  vector<double> hStat = { 0.00298799, 0.0234194, 0.0473312, 0.0781789, 0.06966, 
                           0.110249, 0.153238, 0.228797, 0.431995, 0.727806};

  vector<vector<double>> contents = {hAlign,hAlignZ,hTarget,hBeam,hMagneticField};

  vector<string> names = {
        "Alignment (x, y,#phi)",
        "Alignment (z)",
        "Target Density",
        "Beam Contamination",
        "Magnetic Field"
  };

  vector<TH1D*> histograms;

  for (int j = 0; j < contents.size(); j++) {

    TH1D* hist = new TH1D(Form("hist%d", j),names[j].c_str(),nBins, edges);
    for (int i = 0; i < nBins; i++) {
      hist->SetBinContent(i + 1, contents[j][i]);
    }
    histograms.push_back(hist);
  }

  TH1D* hStatHist = new TH1D("hStatHist","hStatHist",nBins, edges);
  for (int i = 0; i < nBins; i++) {
    hStatHist->SetBinContent(i + 1, hStat[i]);
  } 

  TH1D* hTotalSyst = new TH1D("hTotalSyst","Total Systematic Uncertainty",nBins, edges);

  for (int i = 1; i <= nBins; i++) {
    double sumSquares = 0;

    for (int j = 0; j < contents.size(); j++) {
      double uncertainty = histograms[j]->GetBinContent(i);
      sumSquares += uncertainty * uncertainty;
    }

    hTotalSyst->SetBinContent(i, sqrt(sumSquares));
  }

  gStyle->SetOptStat(0);
  TCanvas* c1 = new TCanvas("c1", "Original", 1000, 700);

    //int colors[] = {kOrange+5, kGreen+2, kCyan+1, kBlue, kMagenta};
  int colors[] = {kOrange+1,kGreen+2,kCyan+1,kBlue+1,kViolet};

  TLegend* leg1 = new TLegend(0.6, 0.6, 0.88, 0.88);

  histograms[0]->SetTitle("Systematic Uncertainty;Scattering Angle [rad];Relative Uncertainty");
  histograms[0]->SetMinimum(0);
  histograms[0]->SetMaximum(0.2);

  leg1->AddEntry(hTotalSyst, "Total Syst. Uncertainty", "l");

  for (int j = 0; j < histograms.size(); j++) {
    histograms[j]->SetLineColor(colors[j]);
    histograms[j]->SetLineWidth(2);

    histograms[j]->Draw(j == 0 ? "HIST" : "HIST SAME");

    leg1->AddEntry(histograms[j], names[j].c_str(), "l");
  }

  hTotalSyst->SetLineColor(kRed);
  hTotalSyst->SetLineWidth(2);
  hTotalSyst->SetTitle("Systematic Uncertainty");
  hTotalSyst->Draw("HIST SAME");
  leg1->Draw();

  c1->SaveAs("total_syst_uncertainties.png");

  TFile* output = new TFile("systematics.root", "RECREATE");

  for (int j = 0; j < histograms.size(); j++) {
    histograms[j]->Write();
  }

  hTotalSyst->Write();

  TH1D* hTotal = new TH1D("hTotal","Total Uncertainty;Scattering Angle [rad];Relative Uncertainty",nBins, edges);

  for (int i = 1; i <= nBins; i++) {
    double stat = hStat[i - 1];
    double syst = hTotalSyst->GetBinContent(i);
    double total = sqrt(stat * stat + syst * syst);
    hTotal->SetBinContent(i, total);
  }

  TCanvas* c2 = new TCanvas("c2", "Total Uncertainty", 1000, 700);

  hTotal->SetLineColor(kBlack);
  hTotal->SetLineWidth(2);
  hTotal->SetMinimum(0);
  hTotal->SetMaximum(1.0);
  hTotal->Draw("HIST");

  hStatHist->SetLineColor(kBlue);
  hStatHist->SetLineWidth(2);
  hStatHist->Draw("HIST SAME");

  hTotalSyst->SetLineColor(kRed);
  hTotalSyst->SetLineWidth(2);
  hTotalSyst->Draw("HIST SAME");

  TLegend* leg2 = new TLegend(0.6, 0.7, 0.88, 0.88);
  leg2->AddEntry(hTotal, "Total Uncertainty", "l");
  leg2->AddEntry(hStatHist, "Stat. Uncertainty", "l");
  leg2->AddEntry(hTotalSyst, "Syst. Uncertainty", "l");
  leg2->Draw();

  c2->SaveAs("total_uncertainty.png"); 

  hTotal->Write();

  output->Close();

}

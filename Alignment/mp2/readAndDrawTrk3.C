#include "TString.h"
#include "TH1.h"
#include "TFile.h"
#include "TGraph.h"
#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include "TCanvas.h"
#include "TGraphErrors.h"
#include "TObjArray.h"
#include "TMultiGraph.h"
#include "TColor.h"
#include "TH1F.h"
#include "TMarker.h"
#include "TExec.h"
#include "TLatex.h"
#include "TLegend.h"
#include "TLine.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <sstream>

using namespace std;

std::vector<Double_t> zpos;
std::vector<std::pair<std::string,std::string>> pair_1c, pair_1b, planeViews;
std::vector<std::string> names;
std::vector<std::vector<std::vector<std::vector<TGraphErrors>>>> runsx, runsy, runsz, runsphi;
std::vector<std::vector<std::vector<std::vector<TGraph>>>> runsxd, runsyd, runszd, runsphid;
int ni;

// grouping by date (optional fourth argument): every matched run's x position and date, the dates in
// list order with a colour each, and the legend that keys them. Without a dates file every run is one
// unit apart and drawn in black, as before.
std::vector<double> runX;
std::vector<std::string> runDate;
std::vector<std::string> dateOrder;
std::vector<Int_t> dateColor;
TLegend* dateLegend = nullptr;
double curX = 0.;
// time axis (optional fifth argument, a times file written by makeRunTimes.sh): each run sits at its start
// date and time on a true time axis, x = Unix seconds shifted to CDT, with date-and-time tick labels
bool timeAxis = false;
const double CDT_SHIFT_S = -5. * 3600.;   // July 2022 is CDT = UTC-5; the axis then shows the shifted time as GMT
void styleRunAxis(TAxis* ax);
const double DATE_GAP = 1.;   // extra space between the runs of two dates
// reference categorical palette, in order: blue, orange, aqua, yellow, magenta, green, violet, red
std::vector<std::string> dateHex = {"#2a78d6", "#eb6834", "#1baf7a", "#eda100",
                                    "#e87ba4", "#008300", "#6250d6", "#e34948"};
int runAt(double x);
void colorByDate(TGraph* g);

std::vector<Color_t> pal = {kRed,kOrange-3,kGreen,kBlue,kViolet,kViolet+3};
std::vector<Color_t> pal8 = {kRed,kOrange-3,kYellow+1,kGreen+1,kTeal,kBlue-2,kViolet,kPink+1};
int findStation(int n);
void makeMarkers(std::vector<string> n0, vector<vector<vector<Double_t>>> &t, vector<vector<vector<Double_t>>> &p, vector<vector<vector<Double_t>>> &tz, Double_t z, vector<vector<vector<int>>> &s, float pssd);
void DrawText();
void DrawTimeLabels();
std::string viewOf(const std::string& lab);
bool hasFreePoint(TMultiGraph* mg);
void noteIfFixed(TMultiGraph* mg);
std::string plotTitle(const char* what, int station, int view, int sensor);
bool phase1b = false;
float getParam(std::vector<int> id, const char* entry2);
void readMe(const char* entry, const char* entry2);
// Usage: root -b -q 'readAndDrawTrk3.C("list","ssdlist")'        for phase 1c runs
//        root -b -q 'readAndDrawTrk3.C("list","ssdlist","1b")'   for phase 1b runs (dsphase1b.gdml)
//        root -b -q 'readAndDrawTrk3.C("list","ssdlist","1b","rundates_1b.txt")'
//               groups the runs by date: a gap between dates, one colour per date, and a legend of
//               the dates. Each line of the dates file is a run number and a date label
//               ("1043 1 Jul"); list the runs in date order, so that a date's runs sit together.
//        root -b -q 'readAndDrawTrk3.C("list","ssdlist","1b","rundates_1b.txt","runtimes_1b.txt")'
//               puts the x axis on time instead: each run at its start date and time (CDT), with date and
//               time as the tick labels and the shift on the y axis; every point is labelled with its run
//               number, and the start times are printed to the terminal. The times file comes from makeRunTimes.sh (run, start and end in
//               Unix seconds, start date, start and end clock time). For one day in detail, give a list with
//               only that day's runs: the axis follows the runs it is given.
void readAndDrawTrk3(const char* list, const char* ssdlist, const char* phase="1c", const char* dates="", const char* times=""){

  std::vector<Double_t> zpos28 = { -6.95, 0.3, 274.05, 281.3, 494.05, 506.75, 511.3, 608.05,
                              620.75, 625.3, 839.05, 846.3, 1139.43, 1140.63, 1146.68,
                              1146.68, 1156.68, 1156.68, 1464.87, 1466.07, 1472.12,
                              1472.12, 1482.12, 1482.12, 1737.87, 1739.07, 1745.12, 1745.12 };

  zpos = { -6.95, 0.3, 274.05, 281.3, 494.05, 506.75, 511.3, 608.05,
                              620.75, 625.3, 839.05, 846.3, 1139.43, 1146.68,
                              1156.68, 1464.87, 1472.12,
                              1482.12, 1737.87, 1745.12 };
  std::vector<Double_t> z;

  ni = 0;
  curX = 0.;

  std::string line;

  pair_1c = {
  //  {"0","y"}, {"10", "x"},
    {"100", "y"}, {"110", "x"},
    {"200", "u"}, {"210", "y"}, {"220", "x"}, 
    {"300", "u"}, {"310", "y"}, {"320", "x"},
    {"400", "y"}, {"410", "x"},
    {"500", "x"}, {"501", "x"}, {"510", "y"}, {"511", "y"}, {"520", "u"}, {"521", "u"},
    {"600", "x"}, {"601", "x"}, {"610", "y"}, {"611", "y"}, {"620", "u"}, {"621", "u"}, 
    {"700", "x"}, {"701", "x"}, {"710", "y"}, {"711", "y"}
    };

  // phase 1b: stations 2-3 lead with a U plane, and stations 4-5 are
  // double-sensor X, Y, W stations (W plotted as "u")
  pair_1b = {
  //  {"0","y"}, {"10", "x"},
    {"100", "y"}, {"110", "x"},
    {"200", "u"}, {"210", "y"}, {"220", "x"},
    {"300", "u"}, {"310", "y"}, {"320", "x"},
    {"400", "x"}, {"401", "x"}, {"410", "y"}, {"411", "y"}, {"420", "u"}, {"421", "u"},
    {"500", "x"}, {"501", "x"}, {"510", "y"}, {"511", "y"}, {"520", "u"}, {"521", "u"}
    };

  if (std::string(phase) == "1b") planeViews = pair_1b;
  else planeViews = pair_1c;
  phase1b = (std::string(phase) == "1b");

  // optional dates file: run number, then the date label
  std::map<std::string, std::string> dateOf;
  if (dates != nullptr && std::string(dates) != "") {
    ifstream d(dates);
    std::string dl;
    while (getline(d, dl)) {
      if (dl.empty() || dl[0] == '#') continue;
      std::stringstream ds(dl);
      std::string r, rest;
      ds >> r;
      getline(ds, rest);
      rest.erase(0, rest.find_first_not_of(" \t"));
      rest.erase(rest.find_last_not_of(" \t\r") + 1);
      if (!r.empty() && !rest.empty()) dateOf[r] = rest;
    }
    if (dateOf.empty()) std::cout << "readAndDrawTrk3: no dates read from " << dates << std::endl;
  }

  // optional times file: run, start and end (Unix seconds), start date, start clock, end clock
  std::map<std::string, double> startOf;
  std::map<std::string, std::string> clockOf;
  std::map<std::string, std::string> tdayOf;
  if (times != nullptr && std::string(times) != "") {
    ifstream tf(times);
    std::string tl;
    while (getline(tf, tl)) {
      if (tl.empty() || tl[0] == '#') continue;
      std::stringstream ts(tl);
      std::string r, day, clk;
      double t0 = 0., t1 = 0.;
      if ((ts >> r >> t0 >> t1 >> day >> clk) && t0 > 0.) {
        startOf[r] = t0;
        clockOf[r] = clk;
        tdayOf[r] = day;
      }
    }
    timeAxis = !startOf.empty();
    if (!timeAxis) std::cout << "readAndDrawTrk3: no run times read from " << times << std::endl;
  }

  ifstream l;
  l.open(list);
  std::string entry;

  // one millepede.res file per line; the run number follows ".res-" (millepede.res-1274-2.txt), and
  // the first SSDAlign file in ssdlist whose name contains it supplies the constants
  while (getline(l, entry)){
    if (entry.empty()) continue;
    auto p = entry.rfind(".res-");
    if (p == std::string::npos) {
      std::cout << "readAndDrawTrk3: skipping " << entry << " (not a millepede.res-RUN-PASS file)" << std::endl;
      continue;
    }
    std::string nn = entry.substr(p + 5, entry.find('-', p + 5) - (p + 5));
    ifstream m;
    m.open(ssdlist);
    std::string entry2, match;
    while (getline(m, entry2)){
      if (entry2.find(nn) != std::string::npos) { match = entry2; break; }
    }
    m.close();
    if (match.empty()) {
      std::cout << "readAndDrawTrk3: no SSDAlign file for run " << nn << " in " << ssdlist << std::endl;
      continue;
    }
    std::string day = dateOf.count(nn) ? dateOf[nn] : "";
    if (!dateOf.empty() && day.empty())
      std::cout << "readAndDrawTrk3: run " << nn << " is not in " << dates << std::endl;
    if (timeAxis) {
      if (!startOf.count(nn)) {
        std::cout << "readAndDrawTrk3: run " << nn << " is not in " << times << "; left out" << std::endl;
        continue;
      }
      // true time: the run's start, shifted to CDT; the start times are also listed here
      curX = startOf[nn] + CDT_SHIFT_S;
      std::cout << "readAndDrawTrk3: run " << nn << " starts " << tdayOf[nn] << " " << clockOf[nn] << " CDT" << std::endl;
    } else if (!dateOf.empty() && ni > 0 && day != runDate.back()) curX += DATE_GAP;
    names.push_back(nn);
    runDate.push_back(day);
    runX.push_back(curX);
    readMe(entry.c_str(), match.c_str());
    ni++;
    curX += 1.;
  }
  l.close();

  // a colour per date, in the order the dates first appear, and a legend in the top margin
  for (auto &dd : runDate) {
    if (dd.empty() || std::find(dateOrder.begin(), dateOrder.end(), dd) != dateOrder.end()) continue;
    dateOrder.push_back(dd);
    dateColor.push_back(TColor::GetColor(dateHex[(dateOrder.size() - 1) % dateHex.size()].c_str()));
  }
  if (!dateOrder.empty()) {
    dateLegend = new TLegend(0.62, 0.905, 0.99, 0.995);
    dateLegend->SetNColumns(dateOrder.size());
    dateLegend->SetBorderSize(0);
    dateLegend->SetFillStyle(0);
    dateLegend->SetTextSize(0.035);
    for (size_t k = 0; k < dateOrder.size(); k++) {
      auto mk = new TGraph(1);
      mk->SetMarkerStyle(20);
      mk->SetMarkerSize(1.6);
      mk->SetMarkerColor(dateColor[k]);
      dateLegend->AddEntry(mk, dateOrder[k].c_str(), "p");
    }
  }

  // nothing below works without at least one millepede.res file matched to an SSDAlign file
  if (names.empty() || ni == 0) {
    std::cout << "readAndDrawTrk3: read " << names.size() << " entries from " << list
              << " and matched " << ni << " of them in " << ssdlist << std::endl
              << "  each line of " << list << " must be the full path of a millepede.res file, and "
              << ssdlist << " must list an SSDAlign file whose name contains the same run number" << std::endl;
    return;
  }

  std::vector<Double_t> xline = {-200,2200};
  if (timeAxis) {   // the dashed zero line has to span the time axis too
    xline[0] = *std::min_element(runX.begin(), runX.end()) - 1e7;
    xline[1] = *std::max_element(runX.begin(), runX.end()) + 1e7;
  }
  std::vector<Double_t> yline = {0,0};
  TGraph *zero = new TGraph(2,xline.data(),yline.data());
  zero->SetLineStyle(2);
  zero->SetLineColor(16);

  auto c1 = new TCanvas("c1","A Simple Graph with error bars",1200,600);
  gStyle->SetLegendTextSize(0.035);

/*
  auto legend = new TLegend(0.15,0.6,0.37,0.9); //0.7,0.48,0.9);
  legend->SetHeader("Beam Momentum [GeV/c]","C");

  for (int i=0; i<tgphil.size(); i++){
    for (int j=0; j<tgphil[i].size(); j++){
      TGraphErrors* g = &tgphil[i][j];
      std::string namemarker = names[j];
      if (i==0) namemarker += " for X-plane";
      if (i==1) namemarker += " for Y-plane";
      if (i==2) namemarker += " for U-plane";
      legend->AddEntry(g,namemarker.c_str(),"lep"); //lep
    }
  }
  zero->Draw();
  legend->Draw();
  gPad->Modified();
  gPad->Update(); 
*/

  // a time axis gets a wider canvas, so that up to 18 date-and-time labels fit side by side
  auto c2 = new TCanvas("c2","A Simple Graph with error bars",timeAxis ? 1600 : 1200,600);
  gStyle->SetLegendTextSize(0.035);
  if (timeAxis) c2->SetBottomMargin(0.17);   // room for the two-line date and time labels
  // the titles name the sensor; left-aligned, they stay clear of the date legend on the right
  gStyle->SetTitleAlign(13);
  gStyle->SetTitleX(0.07);
  c2->cd();

  int n = names.size();
  auto hg = new TH1F("hg","hg",n,0,n);
  for (Int_t i = 0; i < n; i++) {
      hg->GetXaxis()->SetBinLabel(i + 1, names[i].c_str());
  }

  TMultiGraph *mgxr = new TMultiGraph("MultiGraph","X Shifts");
  std::vector<TGraphErrors> eachx;
  TMultiGraph *mgxrs = new TMultiGraph("MultiGraph","X Shifts (Errors x10)");
  std::vector<std::vector<std::vector<TMultiGraph*>>> mgxrv;
  mgxrv.resize(3);
  for (int i=0; i<mgxrv.size(); i++) mgxrv[i].resize(2);

  auto legend2 = new TLegend(0.15,0.69,0.55,0.89); //0.7,0.48,0.9);
  legend2->SetHeader("","C"); //"Stations and Sensors","C");
  legend2->SetNColumns(4);
  legend2->SetBorderSize(0);
  for (int i=0; i<11; i++){
      std::string namemarker = "";
      if (i<8) {
        namemarker += Form("Station %i",i);
        TLegendEntry* l = legend2->AddEntry(mgxr,namemarker.c_str(),"l"); //lep
        l->SetLineColor(pal8[i]);
      }
      if (i>=8) {
        if (i==8) namemarker += "X-plane";
        if (i==9) namemarker += "Y-plane";
        if (i==10) namemarker += "U-plane";
	TLegendEntry* l = legend2->AddEntry(mgxr,namemarker.c_str(),"p");
        l->SetMarkerStyle(24+i-8);
      }
  }

  for (int plane=0; plane<3; plane++){ // XYU
    for (int sensor=0; sensor<2; sensor++){ // 0 or 1
      for (int station=0; station<8; station++){ // 0 to 7
        TMultiGraph *mgxrv_js = new TMultiGraph("MultiGraph","X Shifts");
        TMultiGraph *mgdummy = new TMultiGraph("MultiGraph","X Shifts");
        for (int i=0; i<runsx[plane][sensor][station].size(); i++){
          TGraphErrors* g = &runsx[plane][sensor][station][i];
          if (g->GetN() != 0){
            //g->SetMarkerColor(pal8[station]);      
	    //g->SetLineColor(pal8[station]);
            g->SetMarkerStyle(24+plane); //x-plane is circle, y-plane is square, u-plane is triangle
            g->SetMarkerSize(2);
            colorByDate(g);
            mgxr->Add(g);
            mgxrv_js->Add(g);

            TGraph* gd = &runsxd[plane][sensor][station][i];
	    mgdummy->Add(g);
            //mgdummy->Add(gd);
          }
        }
        mgxrv[plane][sensor].push_back(mgxrv_js);
        if (mgdummy->GetListOfGraphs() != NULL && hasFreePoint(mgdummy)){
          TF1 *f1 = new TF1("f1", "[0]", 0, 10);
          mgdummy->Fit("f1","Q");   
          auto *params = f1->GetParameters();
          auto *errors = f1->GetParErrors();
          //std::cout<<"x shifts "<<plane<<station<<": "<<errors[0]<<std::endl;

          auto ge = new TGraphErrors(1);
          ge->SetPoint(0,(double)station,params[0]);
          ge->SetPointError(0,0.,errors[0]);
          //ge->SetMarkerColor(pal8[station]);
          //ge->SetLineColor(pal8[station]);
          ge->SetMarkerStyle(24+plane); //x-plane is circle, y-plane is square, u-plane is triangle
          ge->SetMarkerSize(2);
          eachx.push_back(*ge); 

          ge->Draw("AP");
          ge->SetTitle("X Shifts Fit to a Constant");
          ge->GetXaxis()->SetTitle("Station");
          ge->GetYaxis()->SetTitle("Shifts [mm]");
          ge->GetXaxis()->SetLimits(-1.,8.);
	  std::string planetype = "";
          if (plane == 0) planetype = "x";
          if (plane == 1) planetype = "y";
          if (plane == 2) planetype = "u";
	  //c2->SaveAs(Form("xshifts_avg_%i%s%i.png",station,planetype.c_str(),sensor));
        }
      }
    }
  }
  for (int i=0; i<eachx.size(); i++){
    TGraphErrors* gc = &eachx[i];
    mgxrs->Add(gc);
  }

  for (int plane=0; plane<3; plane++){
    for (int sensor=0; sensor<2; sensor++){
      for (int station=0; station<8; station++){
	if (mgxrv[plane][sensor][station]->GetListOfGraphs() != NULL){
          TExec *ex = new TExec("ex","DrawText();");
          mgxrv[plane][sensor][station]->GetListOfFunctions()->Add(ex);
          mgxrv[plane][sensor][station]->SetTitle(plotTitle("X Shifts", station, plane, sensor).c_str());
          mgxrv[plane][sensor][station]->Draw("AP");
          styleRunAxis(mgxrv[plane][sensor][station]->GetXaxis());
          noteIfFixed(mgxrv[plane][sensor][station]);
          mgxrv[plane][sensor][station]->GetYaxis()->SetTitle("Shifts [mm]");
          mgxrv[plane][sensor][station]->GetYaxis()->SetLabelSize(0.04);
          zero->Draw();
          if (dateLegend) dateLegend->Draw();
          //legend2->Draw();
          gPad->Modified();
          gPad->Update();
          std::string planetype = "";
          if (plane == 0) planetype = "x";
          if (plane == 1) planetype = "y";
          if (plane == 2) planetype = "u";
          c2->SaveAs(Form("xshifts_runs_%i%s%i.png",station,planetype.c_str(),sensor));
          //c2->SaveAs(Form("xshifts_runs_%i%i%i.png",station,plane,sensor));
	}
      }
    }
  }

  TExec *ex = new TExec("ex","DrawText();");

  TMultiGraph *mgyr = new TMultiGraph("MultiGraph","Y Shifts");
  std::vector<TGraphErrors> eachy;
  TMultiGraph *mgyrs = new TMultiGraph("MultiGraph","Y Shifts (Errors x10)");
  std::vector<std::vector<std::vector<TMultiGraph*>>> mgyrv;
  mgyrv.resize(3);
  for (int i=0; i<mgyrv.size(); i++) mgyrv[i].resize(2);

  for (int plane=0; plane<3; plane++){
    for (int sensor=0; sensor<2; sensor++){
      for (int station=0; station<8; station++){
        TMultiGraph *mgyrv_js = new TMultiGraph("MultiGraph","Y Shifts");
        TMultiGraph *mgdummy = new TMultiGraph("MultiGraph","Y Shifts");
        for (int i=0; i<runsy[plane][sensor][station].size(); i++){
          TGraphErrors* g = &runsy[plane][sensor][station][i];
          if (g->GetN() != 0){
            //g->SetMarkerColor(pal8[station]);
            //g->SetLineColor(pal8[station]);
            g->SetMarkerStyle(24+plane); //x-plane is circle, y-plane is square, u-plane is triangle
            g->SetMarkerSize(2);
            colorByDate(g);
            mgyr->Add(g);
            mgyrv_js->Add(g);

            TGraph* gd = &runsyd[plane][sensor][station][i];
            mgdummy->Add(g);
            //mgdummy->Add(gd);
          }
        }
        mgyrv[plane][sensor].push_back(mgyrv_js);
        if (mgdummy->GetListOfGraphs() != NULL && hasFreePoint(mgdummy)){
          TF1 *f1 = new TF1("f1", "[0]", 0, 10);
          mgdummy->Fit("f1","Q");
          auto *params = f1->GetParameters();
          auto *errors = f1->GetParErrors();
          //std::cout<<"y shifts "<<plane<<station<<": "<<errors[0]<<std::endl;

          auto ge = new TGraphErrors(1);
          ge->SetPoint(0,(double)station,params[0]);
          ge->SetPointError(0,0.,errors[0]);
          //ge->SetMarkerColor(pal8[station]);
          //ge->SetLineColor(pal8[station]);
          ge->SetMarkerStyle(24+plane); //x-plane is circle, y-plane is square, u-plane is triangle
          ge->SetMarkerSize(2);
          eachy.push_back(*ge);

	  ge->Draw("AP");
	  ge->SetTitle("Y Shifts Fit to a Constant");
          ge->GetXaxis()->SetTitle("Station");
          ge->GetYaxis()->SetTitle("Shifts [mm]");
          ge->GetXaxis()->SetLimits(-1.,8.);
          std::string planetype = "";
          if (plane == 0) planetype = "x";
          if (plane == 1) planetype = "y";
          if (plane == 2) planetype = "u";
          //c2->SaveAs(Form("yshifts_avg_%i%s%i.png",station,planetype.c_str(),sensor));
        }
      }
    }
  }
  for (int i=0; i<eachy.size(); i++){
    TGraphErrors* gc = &eachy[i];
    mgyrs->Add(gc);
  }

  for (int plane=0; plane<3; plane++){
    for (int sensor=0; sensor<2; sensor++){
      for (int station=0; station<8; station++){
        if (mgyrv[plane][sensor][station]->GetListOfGraphs() != NULL){
          TExec *ex = new TExec("ex","DrawText();");
          mgyrv[plane][sensor][station]->GetListOfFunctions()->Add(ex);
          mgyrv[plane][sensor][station]->SetTitle(plotTitle("Y Shifts", station, plane, sensor).c_str());
          mgyrv[plane][sensor][station]->Draw("AP");
          styleRunAxis(mgyrv[plane][sensor][station]->GetXaxis());
          noteIfFixed(mgyrv[plane][sensor][station]);
          mgyrv[plane][sensor][station]->GetYaxis()->SetTitle("Shifts [mm]");
          mgyrv[plane][sensor][station]->GetYaxis()->SetLabelSize(0.04);
          zero->Draw();
          if (dateLegend) dateLegend->Draw();
          //legend2->Draw();
          gPad->Modified();
          gPad->Update();
          std::string planetype = "";
          if (plane == 0) planetype = "x";
          if (plane == 1) planetype = "y";
          if (plane == 2) planetype = "u";
          c2->SaveAs(Form("yshifts_runs_%i%s%i.png",station,planetype.c_str(),sensor));
        } 
      }
    }
  }

  TMultiGraph *mgzr = new TMultiGraph("MultiGraph","Z Shifts");
  std::vector<TGraphErrors> eachz;
  TMultiGraph *mgzrs = new TMultiGraph("MultiGraph","Z Shifts (Errors x10)");
  std::vector<std::vector<std::vector<TMultiGraph*>>> mgzrv;
  mgzrv.resize(3);
  for (int i=0; i<mgzrv.size(); i++) mgzrv[i].resize(2);

  for (int plane=0; plane<3; plane++){
    for (int sensor=0; sensor<2; sensor++){
      for (int station=0; station<8; station++){
        TMultiGraph *mgzrv_js = new TMultiGraph("MultiGraph","Z Shifts");
        TMultiGraph *mgdummy = new TMultiGraph("MultiGraph","Z Shifts");
        for (int i=0; i<runsz[plane][sensor][station].size(); i++){
          TGraphErrors* g = &runsz[plane][sensor][station][i];
          if (g->GetN() != 0){
            //g->SetMarkerColor(pal8[station]);
            //g->SetLineColor(pal8[station]);
            g->SetMarkerStyle(24+plane); //x-plane is circle, y-plane is square, u-plane is triangle
            g->SetMarkerSize(2);
            colorByDate(g);
            mgzr->Add(g);
            mgzrv_js->Add(g);

            TGraph* gd = &runszd[plane][sensor][station][i];
            mgdummy->Add(g);
            //mgdummy->Add(gd);
          }
        }
        mgzrv[plane][sensor].push_back(mgzrv_js);
        if (mgdummy->GetListOfGraphs() != NULL && hasFreePoint(mgdummy)){
          TF1 *f1 = new TF1("f1", "[0]", 0, 10);
          mgdummy->Fit("f1","Q");
          auto *params = f1->GetParameters();
          auto *errors = f1->GetParErrors();
          //std::cout<<"z shifts "<<plane<<station<<": "<<errors[0]<<std::endl;

          auto ge = new TGraphErrors(1);
          ge->SetPoint(0,(double)station,params[0]);
          ge->SetPointError(0,0.,errors[0]);
          //ge->SetMarkerColor(pal8[s]);
          //ge->SetLineColor(pal8[s]);
          ge->SetMarkerStyle(24+plane); //x-plane is circle, y-plane is square, u-plane is triangle
          ge->SetMarkerSize(2);
          eachz.push_back(*ge);

          ge->Draw("AP");
          ge->SetTitle("Z Shifts Fit to a Constant");
          ge->GetXaxis()->SetTitle("Station");
          ge->GetYaxis()->SetTitle("Shifts [mm]");
          ge->GetXaxis()->SetLimits(-1.,8.);
          std::string planetype = "";
          if (plane == 0) planetype = "x";
          if (plane == 1) planetype = "y";
          if (plane == 2) planetype = "u";
          //c2->SaveAs(Form("zshifts_avg_%i%s%i.png",station,planetype.c_str(),sensor));
        }
      }
    }
  }
  for (int i=0; i<eachz.size(); i++){
    TGraphErrors* gc = &eachz[i];
    mgzrs->Add(gc);
  }

  for (int plane=0; plane<3; plane++){
    for (int sensor=0; sensor<2; sensor++){
      for (int station=0; station<8; station++){
        if (mgzrv[plane][sensor][station]->GetListOfGraphs() != NULL){
          TExec *ex = new TExec("ex","DrawText();");
          mgzrv[plane][sensor][station]->GetListOfFunctions()->Add(ex);
          mgzrv[plane][sensor][station]->SetTitle(plotTitle("Z Shifts", station, plane, sensor).c_str());
          mgzrv[plane][sensor][station]->Draw("AP");
          styleRunAxis(mgzrv[plane][sensor][station]->GetXaxis());
          noteIfFixed(mgzrv[plane][sensor][station]);
          mgzrv[plane][sensor][station]->GetYaxis()->SetTitle("Shifts [mm]");
          mgzrv[plane][sensor][station]->GetYaxis()->SetLabelSize(0.04);
          zero->Draw();
          if (dateLegend) dateLegend->Draw();
          //legend2->Draw();
          gPad->Modified();
          gPad->Update();
          std::string planetype = "";
          if (plane == 0) planetype = "x";
          if (plane == 1) planetype = "y";
          if (plane == 2) planetype = "u";
          c2->SaveAs(Form("zshifts_runs_%i%s%i.png",station,planetype.c_str(),sensor));
        }
      }
    }
  }

  TMultiGraph *mgphir = new TMultiGraph("MultiGraph","#phi Shifts");
  std::vector<TGraphErrors> eachphi;
  TMultiGraph *mgphirs = new TMultiGraph("MultiGraph","#phi Shifts (Errors x10)");
  std::vector<std::vector<std::vector<TMultiGraph*>>> mgphirv;
  mgphirv.resize(3);
  for (int i=0; i<mgphirv.size(); i++) mgphirv[i].resize(2);

  for (int plane=0; plane<3; plane++){
    for (int sensor=0; sensor<2; sensor++){
      for (int station=0; station<8; station++){
        TMultiGraph *mgphirv_js = new TMultiGraph("MultiGraph","#phi Shifts");
        TMultiGraph *mgdummy = new TMultiGraph("MultiGraph","#phi Shifts");
        for (int i=0; i<runsphi[plane][sensor][station].size(); i++){
          TGraphErrors* g = &runsphi[plane][sensor][station][i];
          if (g->GetN() != 0){
            //g->SetMarkerColor(pal8[station]);
            //g->SetLineColor(pal8[station]);
            g->SetMarkerStyle(24+plane); //x-plane is circle, y-plane is square, u-plane is triangle
            g->SetMarkerSize(2);
            colorByDate(g);
            mgphir->Add(g);
            mgphirv_js->Add(g);

            TGraph* gd = &runsphid[plane][sensor][station][i];
            mgdummy->Add(g);
            //mgdummy->Add(gd);
          }
        }
        mgphirv[plane][sensor].push_back(mgphirv_js);
        if (mgdummy->GetListOfGraphs() != NULL && hasFreePoint(mgdummy)){
          TF1 *f1 = new TF1("f1", "[0]", 0, 10);
          mgdummy->Fit("f1","Q");
          auto *params = f1->GetParameters();
          auto *errors = f1->GetParErrors();
  	  //std::cout<<"phi shifts "<<plane<<station<<": "<<errors[0]<<std::endl;	

          auto ge = new TGraphErrors(1);
          ge->SetPoint(0,(double)station,params[0]);
          ge->SetPointError(0,0.,errors[0]);
          //ge->SetMarkerColor(pal8[station]);
          //ge->SetLineColor(pal8[station]);
          ge->SetMarkerStyle(24+plane); //x-plane is circle, y-plane is square, u-plane is triangle
          ge->SetMarkerSize(2);
          eachphi.push_back(*ge);

          ge->Draw("AP");
          ge->SetTitle("#phi Shifts Fit to a Constant");
          ge->GetXaxis()->SetTitle("Station");
          ge->GetYaxis()->SetTitle("Shifts [mrad]");
          ge->GetXaxis()->SetLimits(-1.,8.);
          std::string planetype = "";
          if (plane == 0) planetype = "x";
          if (plane == 1) planetype = "y";
          if (plane == 2) planetype = "u";
          //c2->SaveAs(Form("phishifts_avg_%i%s%i.png",station,planetype.c_str(),sensor));
        }
      }
    }
  }
  for (int i=0; i<eachphi.size(); i++){
    TGraphErrors* gc = &eachphi[i];
    mgphirs->Add(gc);
  }

  for (int plane=0; plane<3; plane++){
    for (int sensor=0; sensor<2; sensor++){
      for (int station=0; station<8; station++){
        if (mgphirv[plane][sensor][station]->GetListOfGraphs() != NULL){
          TExec *ex = new TExec("ex","DrawText();");
          mgphirv[plane][sensor][station]->GetListOfFunctions()->Add(ex);
          mgphirv[plane][sensor][station]->SetTitle(plotTitle("#phi Shifts", station, plane, sensor).c_str());
          mgphirv[plane][sensor][station]->Draw("AP");
          styleRunAxis(mgphirv[plane][sensor][station]->GetXaxis());
          noteIfFixed(mgphirv[plane][sensor][station]);
          mgphirv[plane][sensor][station]->GetYaxis()->SetTitle("Shifts [mrad]");
          mgphirv[plane][sensor][station]->GetYaxis()->SetLabelSize(0.04);
          zero->Draw();
          if (dateLegend) dateLegend->Draw();
          //legend2->Draw();
          gPad->Modified();
          gPad->Update();
          std::string planetype = "";
          if (plane == 0) planetype = "x";
          if (plane == 1) planetype = "y";
          if (plane == 2) planetype = "u";
          c2->SaveAs(Form("phishifts_runs_%i%s%i.png",station,planetype.c_str(),sensor));
        }
      }
    }
  }

}
float getParam(std::vector<int> id, const char* entry2){
  ifstream f;
  f.open(entry2);

  std::string line;

  float finalparam = 999.;

  while (f.good())
  {
    std::getline(f, line); //skip first line i.e. the header
    while (getline(f, line)){
      std::stringstream ss(line);
      std::string element;
      std::vector<std::string> row;
      std::vector<string> n;

      while (std::getline(ss, element, ' ')) {
        if (!element.empty()) row.push_back(element);
      }
      if (row.size() > 0){
        for (const auto &elem : row) {
          n.push_back(elem);
        }
        if ( std::stoi(n[0]) == id[0] && std::stoi(n[1]) == id[1] && std::stoi(n[2]) == id[2] ){
	 if (id[3] == 1) finalparam = std::stof(n[3]);
         if (id[3] == 2) finalparam = std::stof(n[4]);
         if (id[3] == 3) finalparam = std::stof(n[5]);
         if (id[3] == 4) finalparam = std::stof(n[6]);
        }
      }
    }    
  }
  f.close();
  return finalparam;
}

void readMe(const char* entry, const char* entry2){
  ifstream f;
  f.open(entry);

  std::string line;

  vector<vector<vector<Double_t>>> xl, yl, zl, phil;
  vector<vector<vector<Double_t>>> xlz, ylz, zlz, philz;

  vector<vector<vector<Double_t>>> pxl, pyl, pzl, pphil;

  vector<vector<vector<int>>> sx,sy,sz,sphi;

  // 0 = x, 1 = y, 2 = u

  xl.resize(3);
  yl.resize(3);
  zl.resize(3);
  phil.resize(3);
  for (auto i=0; i<xl.size(); i++) xl[i].resize(2);
  for (auto i=0; i<yl.size(); i++) yl[i].resize(2);
  for (auto i=0; i<zl.size(); i++) zl[i].resize(2);
  for (auto i=0; i<phil.size(); i++) phil[i].resize(2);

  xlz.resize(3);
  ylz.resize(3);
  zlz.resize(3);
  philz.resize(3);
  for (auto i=0; i<xlz.size(); i++) xlz[i].resize(2);
  for (auto i=0; i<ylz.size(); i++) ylz[i].resize(2);
  for (auto i=0; i<zlz.size(); i++) zlz[i].resize(2);
  for (auto i=0; i<philz.size(); i++) philz[i].resize(2);

  pxl.resize(3);
  pyl.resize(3);
  pzl.resize(3);
  pphil.resize(3);
  for (auto i=0; i<pxl.size(); i++) pxl[i].resize(2);
  for (auto i=0; i<pyl.size(); i++) pyl[i].resize(2);
  for (auto i=0; i<pzl.size(); i++) pzl[i].resize(2);
  for (auto i=0; i<pphil.size(); i++) pphil[i].resize(2);

  sx.resize(3);
  sy.resize(3);
  sz.resize(3);
  sphi.resize(3);

  for (auto i=0; i<sx.size(); i++)  sx[i].resize(2);
  for (auto i=0; i<sy.size(); i++)  sy[i].resize(2);
  for (auto i=0; i<sz.size(); i++)  sz[i].resize(2);
  for (auto i=0; i<sphi.size(); i++)  sphi[i].resize(2);

  runsx.resize(3);
  runsy.resize(3);
  runsz.resize(3);
  runsphi.resize(3);

  for (auto i=0; i<runsx.size(); i++) {
    runsx[i].resize(2);
    for (auto j=0; j<runsx[i].size(); j++){
      runsx[i][j].resize(8);
    }
  }
  for (auto i=0; i<runsy.size(); i++) {
    runsy[i].resize(2);
    for (auto j=0; j<runsy[i].size(); j++){
      runsy[i][j].resize(8);
    }
  }
  for (auto i=0; i<runsz.size(); i++) {
    runsz[i].resize(2);
    for (auto j=0; j<runsz[i].size(); j++){
      runsz[i][j].resize(8);
    }
  }
  for (auto i=0; i<runsphi.size(); i++) {
    runsphi[i].resize(2);
    for (auto j=0; j<runsphi[i].size(); j++){
      runsphi[i][j].resize(8);
    }
  }

  runsxd.resize(3);
  runsyd.resize(3);
  runszd.resize(3);
  runsphid.resize(3);

  for (auto i=0; i<runsxd.size(); i++) {
    runsxd[i].resize(2);
    for (auto j=0; j<runsxd[i].size(); j++){
      runsxd[i][j].resize(8);
    }
  }
  for (auto i=0; i<runsyd.size(); i++) {
    runsyd[i].resize(2);
    for (auto j=0; j<runsyd[i].size(); j++){
      runsyd[i][j].resize(8);
    }
  }
  for (auto i=0; i<runszd.size(); i++) {
    runszd[i].resize(2);
    for (auto j=0; j<runszd[i].size(); j++){
      runszd[i][j].resize(8);
    }
  }
  for (auto i=0; i<runsphid.size(); i++) {
    runsphid[i].resize(2);
    for (auto j=0; j<runsphid[i].size(); j++){
      runsphid[i][j].resize(8);
    }
  }

  int ln = 0;
  int lc = 0;
  int nz = 0;
  int inc = 0;
  while (f.good())
  {
    while (getline(f, line)){
        std::stringstream ss(line);
        std::string element;
        std::vector<std::string> row;
        std::vector<string> n;

        while (std::getline(ss, element, ' ')) {
          if (!element.empty()) row.push_back(element);
        }
        // A parameter fixed in the steering file (presigma -1) is written without an error column. Keep it,
        // with error 0, when it is a measured direction (x of an X or U/W plane, y of a Y or U/W plane, or a
        // rotation), so the sensors that define the frame get their plots too. Along-strip shifts and z stay out.
        bool fixedRow = false;
        if (row.size() == 4 && std::stof(row[2]) < 0.) {
          char k = row[0].back();
          std::string v = viewOf(row[0]);
          if (k == '4' || (k == '1' && (v == "x" || v == "u")) || (k == '2' && (v == "y" || v == "u"))) {
            row = {row[0], row[1], row[2], "0", "0", "fixed"};
            fixedRow = true;
          }
        }
        if (row.size() == 6){
          for (const auto &elem : row) {
            n.push_back(elem);
          }
          int s = findStation(std::stoi(n[0]));
          // station, plane, sensor and parameter number from the label, padded to 4 digits
          // (101 -> 0,1,0,1; 4 -> 0,0,0,4 for station 0's first sensor)
          std::vector<int> id;
          std::string lab4 = std::string(4 - std::min<size_t>(4, n[0].size()), '0') + n[0];
          for (char c : lab4) id.push_back(c - '0');
          double zhere = (inc >= 1 && inc <= (int)zpos.size()) ? zpos[inc-1] : 0.;
	  if (n[0].back() == '4'){
	    float p4 = getParam(id,entry2);
 	    p4 *= 1000*TMath::Pi()/180.; //degrees to mrad 
	    makeMarkers(n,phil,pphil,philz,zhere,sphi,p4);
	  }
          if (n[0].back() == '3'){
            float p3 = getParam(id,entry2);
            makeMarkers(n,zl,pzl,zlz,zhere,sz,p3);
          }
          if (n[0].back() == '2'){
            float p2 = getParam(id,entry2);
            makeMarkers(n,yl,pyl,ylz,zhere,sy,p2);
          }
	  if (n[0].back() == '1'){
            float p1 = getParam(id,entry2);
            makeMarkers(n,xl,pxl,xlz,zhere,sx,p1);
	  }
        if (!fixedRow) {   // the z-position count follows the fitted parameters only, as before
          if (lc % 4 == 0) inc++;
          lc++;
        }
        ln++;
      }
    }
    f.close();

    for (int i=0; i<3; i++){
      for (int m=0; m<2; m++){
        for (Int_t k = 0; k < pxl[i][m].size(); k++){
          auto rx = new TGraphErrors(1);
          rx->SetPoint(0, curX, pxl[i][m][k]); // Set The point itself
          rx->SetPointError(0, 0., xl[i][m][k]);
          runsx[i][m][sx[i][m][k]].push_back(*rx);

          auto rxd = new TGraph(1);
          rxd->SetPoint(0, curX, pxl[i][m][k]); // Set The point itself
          runsxd[i][m][sx[i][m][k]].push_back(*rxd);
        }
      }
    }

    for (int i=0; i<3; i++){
      for (int m=0; m<2; m++){
        for (Int_t k = 0; k < pyl[i][m].size(); k++){
          auto ry = new TGraphErrors(1);
          ry->SetPoint(0, curX, pyl[i][m][k]); // Set The point itself
          ry->SetPointError(0, 0., yl[i][m][k]);
          runsy[i][m][sy[i][m][k]].push_back(*ry);

          auto ryd = new TGraph(1);
          ryd->SetPoint(0, curX, pyl[i][m][k]); // Set The point itself
          runsyd[i][m][sy[i][m][k]].push_back(*ryd);
        }
      }
    }
  
    for (int i=0; i<3; i++){
      for (int m=0; m<2; m++){
        for (Int_t k = 0; k < pzl[i][m].size(); k++){
          auto rz = new TGraphErrors(1);
          rz->SetPoint(0, curX, pzl[i][m][k]); // Set The point itself
          rz->SetPointError(0, 0., zl[i][m][k]);
          runsz[i][m][sz[i][m][k]].push_back(*rz);

          auto rzd = new TGraph(1);
          rzd->SetPoint(0, curX, pzl[i][m][k]); // Set The point itself
          runszd[i][m][sz[i][m][k]].push_back(*rzd);
        }
      }
    }

    for (int i=0; i<3; i++){
      for (int m=0; m<2; m++){
        for (Int_t k = 0; k < pphil[i][m].size(); k++){
          auto rphi = new TGraphErrors(1);
          rphi->SetPoint(0, curX, pphil[i][m][k]); // Set The point itself
          rphi->SetPointError(0, 0., phil[i][m][k]*1000);
          runsphi[i][m][sphi[i][m][k]].push_back(*rphi);

          auto rphid = new TGraph(1);
          rphid->SetPoint(0, curX, pphil[i][m][k]); // Set The point itself      
          runsphid[i][m][sphi[i][m][k]].push_back(*rphid);
        }
      }
    }
  }
}
int findStation(int n){
  int station = 10;
  if (n < 1000) station = 0;
  else if (n < 2000) station = 1;
  else if (n < 3000) station = 2;
  else if (n < 4000) station = 3;
  else if (n < 5000) station = 4;
  else if (n < 6000) station = 5;
  else if (n < 7000) station = 6;
  else if (n < 8000) station = 7;
  else station = 10;
  return station;
}
void makeMarkers(std::vector<string> n0, vector<vector<vector<Double_t>>> &t, vector<vector<vector<Double_t>>> &p, vector<vector<vector<Double_t>>> &tz, Double_t z, vector<vector<vector<int>>> &s, float pssd){
  for (int i=0; i<planeViews.size(); i++){
    int sensor = 0;
    if (n0[0].length() == 4){
      if (n0[0].find(planeViews[i].first) != std::string::npos){
        sensor = n0[0][2] - '0';
        if (planeViews[i].second == "x"){
          t[0][sensor].push_back(std::stof(n0[4]));
          p[0][sensor].push_back(pssd);
	  tz[0][sensor].push_back(z);
          s[0][sensor].push_back(findStation(std::stoi(n0[0])));
        }
        if (planeViews[i].second == "y"){
          t[1][sensor].push_back(std::stof(n0[4]));
          p[1][sensor].push_back(pssd);
          tz[1][sensor].push_back(z);
          s[1][sensor].push_back(findStation(std::stoi(n0[0])));
        }
        if (planeViews[i].second == "u"){
	  t[2][sensor].push_back(std::stof(n0[4]));
          p[2][sensor].push_back(pssd);
          tz[2][sensor].push_back(z);
          s[2][sensor].push_back(findStation(std::stoi(n0[0])));
        }
      }
    }
    if (n0[0].length() == 3){
      sensor = n0[0][1] - '0';
      t[0][sensor].push_back(std::stof(n0[4]));
      p[0][sensor].push_back(pssd);
      tz[0][sensor].push_back(z);
      s[0][sensor].push_back(findStation(std::stoi(n0[0])));
      break;
    }
    if (n0[0].length() == 1){
      sensor = 0;	
      t[1][sensor].push_back(std::stof(n0[4]));
      p[1][sensor].push_back(pssd);
      tz[1][sensor].push_back(z);
      s[1][sensor].push_back(findStation(std::stoi(n0[0]))); 
      break;
    }
  }
}
void DrawText()
{
   Int_t i,n;
   Double_t x,y;
   TLatex *t;
   TLine *l;

   if (timeAxis) { DrawTimeLabels(); return; }   // time axis: run numbers beside the points instead
   TMultiGraph *mg = (TMultiGraph*)gPad->GetListOfPrimitives()->FindObject("MultiGraph");
   TList* grlist;
   grlist = mg->GetListOfGraphs();
   TIter next(grlist);
   TObject *obj;
   TGraph *g;

   double ymin = mg->GetHistogram()->GetMinimum();
   double ymax= mg->GetHistogram()->GetMaximum();
   double dy = (ymax-ymin);

   while ((obj = next())) {
     g=(TGraph*)obj;
        
     n = g->GetN();
     for (i=0; i<n; i++) {
       g->GetPoint(i,x,y);
       int r = runAt(x);   // x is a position, not an index, once runs are grouped by date
       if (r < 0) continue;
       t = new TLatex(x, ymin-0.045*dy, names[r].c_str());
       //t->SetTextSize(0.025);  //(0.035);
       t->SetTextSize(0.04);
       t->SetTextFont(42);
       t->SetTextAlign(21);
       //t->SetTextAngle(60);
       t->Paint();
     }
   }
}
int runAt(double x){
  for (size_t i = 0; i < runX.size(); i++)
    if (fabs(runX[i] - x) < (timeAxis ? 1. : 0.25)) return i;   // seconds on a time axis
  return -1;
}
void colorByDate(TGraph* g){
  // marker and error-bar colour of a run's point from its date; nothing changes without a dates file
  if (dateOrder.empty() || g->GetN() == 0) return;
  int r = runAt(g->GetX()[0]);
  if (r < 0) return;
  for (size_t k = 0; k < dateOrder.size(); k++) {
    if (dateOrder[k] == runDate[r]) {
      g->SetMarkerColor(dateColor[k]);
      g->SetLineColor(dateColor[k]);
    }
  }
}
void styleRunAxis(TAxis* ax){
  // x axis of a per-sensor run plot: run order (no labels here; DrawText writes the run numbers),
  // or, with a times file, true date and time
  if (!timeAxis) {
    ax->SetLabelSize(0);
    ax->SetTickLength(0);
    ax->SetTitle("Run Number");
    ax->SetTitleOffset(1.5);
    return;
  }
  // a labelled tick every 1, 2, 3, 6, 12 or 24 hours: the shortest step that gives at most 18 labelled
  // intervals over the runs plotted (12 h for 1-9 July, 1 h for one day's runs), with smaller ticks in
  // between. The axis ends snap to that step, so every label falls on a round CDT time.
  const double steps[6]  = {3600., 7200., 10800., 21600., 43200., 86400.};
  const int    minors[6] = {4, 4, 3, 6, 4, 4};   // small ticks every 15 min, 30 min, 1 h, 1 h, 3 h, 6 h
  double lo = *std::min_element(runX.begin(), runX.end());
  double hi = *std::max_element(runX.begin(), runX.end());
  int k = 5;
  for (int i = 0; i < 6; i++) {
    if ((std::ceil(hi / steps[i]) - std::floor(lo / steps[i])) <= 18) { k = i; break; }
  }
  double step = steps[k];
  double a = std::floor(lo / step) * step, b = std::ceil(hi / step) * step;
  if (lo - a < 0.1 * step) a -= step;   // keep the first and last runs off the frame
  if (b - hi < 0.1 * step) b += step;
  int nlab = (int)std::lround((b - a) / step);
  ax->SetLimits(a, b);
  ax->SetTimeDisplay(1);
  ax->SetTimeFormat("#splitline{%d %b}{%H:%M}");
  ax->SetTimeOffset(0, "gmt");                       // x is already CDT, so show it as is
  ax->SetNdivisions(nlab + 100 * minors[k], kFALSE); // exactly one labelled tick per step, no re-rounding
  ax->SetLabelSize(0.03);
  ax->SetLabelOffset(0.02);
  ax->SetTitle("Run start, date and time (CDT, 2022)");
  ax->SetTitleOffset(2.0);
}
void DrawTimeLabels(){
  // time axis: the run number beside every point, in its date's colour. A label that would cover a point or
  // another label moves up or down one line at a time, with a thin line back to its point; near the right
  // edge it goes to the left of the point instead.
  TMultiGraph *mg = (TMultiGraph*)gPad->GetListOfPrimitives()->FindObject("MultiGraph");
  if (mg == nullptr || mg->GetListOfGraphs() == nullptr) return;
  struct Pt  { double x, y; int r; };
  struct Box { double xlo, xhi, ylo, yhi; };
  std::vector<Pt> pts;
  TIter next(mg->GetListOfGraphs());
  TObject *obj;
  while ((obj = next())) {
    TGraph *g = (TGraph*)obj;
    for (int i = 0; i < g->GetN(); i++) {
      double x, y;
      g->GetPoint(i, x, y);
      int r = runAt(x);
      if (r >= 0) pts.push_back({x, y, r});
    }
  }
  std::sort(pts.begin(), pts.end(), [](const Pt &a, const Pt &b) { return a.x < b.x; });
  double x0 = gPad->GetUxmin(), x1 = gPad->GetUxmax(), y0 = gPad->GetUymin(), y1 = gPad->GetUymax();
  double mw = 0.006 * (x1 - x0), mh = 0.022 * (y1 - y0);   // half-size of a marker as drawn
  std::vector<Box> taken;
  for (auto &p : pts) taken.push_back({p.x - mw, p.x + mw, p.y - mh, p.y + mh});
  for (auto &p : pts) {
    TLatex t(p.x, p.y, names[p.r].c_str());
    t.SetTextSize(0.024);
    t.SetTextFont(42);
    double w = t.GetXsize(), h = 1.15 * t.GetYsize();
    bool right = (p.x + mw + w < x1);
    double xlo = right ? p.x + mw : p.x - mw - w;
    double ybest = p.y;
    for (int k = 0; k < 15; k++) {
      double yc = p.y + ((k + 1) / 2) * h * (k % 2 == 1 ? 1. : -1.);   // 0, +1, -1, +2, -2 ... lines
      if (yc - 0.5 * h < y0 || yc + 0.5 * h > y1) continue;
      bool clear = true;
      for (auto &b : taken)
        if (xlo < b.xhi && xlo + w > b.xlo && yc - 0.5 * h < b.yhi && yc + 0.5 * h > b.ylo) { clear = false; break; }
      if (clear) { ybest = yc; break; }
    }
    taken.push_back({xlo, xlo + w, ybest - 0.5 * h, ybest + 0.5 * h});
    Int_t col = kBlack;
    for (size_t k = 0; k < dateOrder.size(); k++)
      if (dateOrder[k] == runDate[p.r]) col = dateColor[k];
    if (fabs(ybest - p.y) > 0.5 * h) {   // moved away from its point: a thin line back to it
      TLine l(p.x, p.y, right ? xlo : xlo + w, ybest);
      l.SetLineColor(col);
      l.SetLineWidth(1);
      l.Paint();
    }
    t.SetX(right ? xlo : xlo + w);
    t.SetY(ybest);
    t.SetTextAlign(right ? 12 : 32);
    t.SetTextColor(col);
    t.Paint();
  }
}
std::string viewOf(const std::string& lab){
  // view of the sensor a millepede label belongs to, matched as makeMarkers files it
  if (lab.length() == 1) return "y";   // station 0, plane 0
  if (lab.length() == 3) return "x";   // station 0, plane 1
  for (auto &pv : planeViews)
    if (lab.find(pv.first) != std::string::npos) return pv.second;
  return "";
}
bool hasFreePoint(TMultiGraph* mg){
  // true when at least one point has a pede error, i.e. the parameter was fitted
  if (mg == nullptr || mg->GetListOfGraphs() == nullptr) return false;
  TIter next(mg->GetListOfGraphs());
  TObject *obj;
  while ((obj = next())) {
    TGraphErrors *g = dynamic_cast<TGraphErrors*>(obj);
    if (g && g->GetN() > 0 && g->GetEY() && g->GetEY()[0] > 0.) return true;
  }
  return false;
}
void noteIfFixed(TMultiGraph* mg){
  // a parameter fixed in the steering file has no pede error: say so on its plot
  if (hasFreePoint(mg)) return;
  // every point is 0 by construction: centre the zero line rather than leave the points on the bottom edge
  // (applied by the gPad->Update() that follows)
  mg->SetMinimum(-1.);
  mg->SetMaximum(1.);
  TLatex *t = new TLatex();
  t->SetNDC();
  t->SetTextSize(0.035);
  t->SetTextFont(42);
  t->SetTextColor(kGray + 2);
  t->DrawLatex(0.13, 0.85, "Fixed in the alignment (frame reference): not fitted, no error bar");
}
std::string plotTitle(const char* what, int station, int view, int sensor){
  // "X Shifts: station 4, plane 0 (X), sensor 0". view is the macro's index (0 x, 1 y, 2 u), and the
  // plane number comes from the plane table (station 0: plane 0 is Y, plane 1 is X). Diagonal planes are U at
  // phase 1b stations 2-3 and W elsewhere. No underscores: in ROOT's TLatex "_" starts a subscript.
  std::string vl = view == 0 ? "x" : (view == 1 ? "y" : "u");
  std::string vn = view == 0 ? "X" : (view == 1 ? "Y" : ((phase1b && station <= 3) ? "U" : "W"));
  int pl = -1;
  if (station == 0) pl = (vl == "y") ? 0 : 1;
  else
    for (auto &pv : planeViews)
      if (pv.first.size() == 3 && pv.first[0] - '0' == station && pv.first[2] - '0' == sensor && pv.second == vl)
        pl = pv.first[1] - '0';
  if (pl < 0) return std::string(Form("%s: station %d, %s plane, sensor %d", what, station, vn.c_str(), sensor));
  return std::string(Form("%s: station %d, plane %d (%s), sensor %d", what, station, pl, vn.c_str(), sensor));
}
int main(int argc, const char* argv[]){
  readAndDrawTrk3(argv[1], argv[2], argc > 3 ? argv[3] : "1c", argc > 4 ? argv[4] : "", argc > 5 ? argv[5] : "");
  return 0;
}

// ============================================================================
// caf_signalinfo.C
//
// caf_arichinfo.C, split by the MC-truth signal definition (TrueSignalUtils.h):
// for every event the beam particle is classified as SIGNAL (reaches the
// aerogel tile, no interaction/decay before leaving the radiator) or one of the
// background categories (INT_UPSTREAM, INT_TARGET, INT_SPECTRO, INT_RADIATOR,
// DECAY, OUT_OF_ACC, LOST), and the reco is looked at per category:
//
//   * reco efficiency per category and species: vertex, exactly one secondary
//     track, ring found, track-seeded ring, and the caf_arichinfo selection
//     (1 secondary track + ring)
//   * purity: what the caf_arichinfo selection is made of, by category
//   * ring radius / nhit per category (stacked), radius vs true momentum
//   * track vs truth for SIGNAL: reco Pz vs true P, track position at the
//     ARICH vs true beam position at the same z, truth-matched PDG vs beam PDG
//   * LL PID confusion (argmin of scoresLL, as RecoSpecLL in caf_arichinfo)
//     for SIGNAL and for background separately
//
// MC only (data events are skipped).
//
// Output: <name_out>.root (histograms + tree "signalinfo", one row per event,
// join on evt), plots/<name_out>_*.pdf, tables on stdout.
//
// Run (locally, dictionary from build_srlib.sh):
//   root -l -b -q load_sr.C 'caf_signalinfo.C({"caf_mc7_ref_noise.root"},"sig_mc7")'
// On the cluster (emphaticsoft set up) drop load_sr.C.
//
// Args:
//   files     CAF files (TChain)
//   name_out  output name
//   arichX0, arichY0   aerogel tile centre [mm] (changed across productions:
//                      (-11,6) -> (-5,8) -> (-12.5,8))
//   nMax      max events (-1 = all)
// ============================================================================

#include "StandardRecord/StandardRecord.h"
#include "TrueSignalUtils.h"

#include "TChain.h"
#include "TCanvas.h"
#include "TFile.h"
#include "TH1D.h"
#include "TH2D.h"
#include "THStack.h"
#include "TLegend.h"
#include "TStyle.h"
#include "TSystem.h"
#include "TTree.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace csi {

using namespace tsd;

// reco steps for the efficiency table
enum Step { kAll = 0, kVtx, kOneSec, kRing, kRingTrk, kSel, kNStep };
const char* kStepName[kNStep] = {"all", "vertex", "1 sec.trk", "ring", "trk-seeded ring",
                                 "selected"};

const char* kPidName[3] = {"pi", "K", "p"};

// argmin of scoresLL over {pi,K,p}, values <= -1 are sentinels (as caf_arichinfo RecoSpecLL)
int RecoSpecLL(const caf::SRPID& a)
{
  if (a.trackID < 0 || a.scoresLL.size() < 3) return -1;
  int best = -1; double bv = 1e30;
  for (int s = 0; s < 3; ++s) {
    double v = a.scoresLL[s];
    if (v <= -1.0 || !std::isfinite(v)) continue;
    if (v < bv) { bv = v; best = s; }
  }
  return best;
}

TH2D* DrawConfusion(const char* name, const char* title, const double m[3][3], const char* pdf)
{
  TH2D* h = new TH2D(name, title, 3, 0, 3, 3, 0, 3);
  for (int t = 0; t < 3; ++t) {
    double n = m[t][0] + m[t][1] + m[t][2];
    for (int r = 0; r < 3; ++r) h->SetBinContent(t + 1, r + 1, n > 0 ? m[t][r] / n : 0);
    h->GetXaxis()->SetBinLabel(t + 1, Form("True %s", kPidName[t]));
    h->GetYaxis()->SetBinLabel(t + 1, Form("LL %s", kPidName[t]));
  }
  TCanvas c("", "", 800, 600);
  c.SetRightMargin(0.15);
  h->SetStats(0); h->SetMinimum(0); h->SetMaximum(1);
  gStyle->SetPaintTextFormat(".2f");
  h->Draw("text colz");
  c.SaveAs(pdf);
  return h;
}

// stack of one quantity, coloured by truth category
void DrawStack(TH1D* h[kNCat], const char* title, const char* pdf)
{
  THStack* st = new THStack(Form("st_%s", h[0]->GetName()), title);
  TLegend* lg = new TLegend(0.70, 0.55, 0.89, 0.89); lg->SetBorderSize(0);
  for (int c = kNCat - 1; c >= 0; --c) {
    if (h[c]->GetEntries() == 0) continue;
    h[c]->SetFillColor(kCatColor[c]); h[c]->SetLineColor(kCatColor[c]);
    st->Add(h[c]);
  }
  for (int c = 0; c < kNCat; ++c)
    if (h[c]->GetEntries() > 0) lg->AddEntry(h[c], Form("%s (%.0f)", kCatName[c], h[c]->GetEntries()), "f");
  TCanvas cv("", "", 800, 600);
  st->Draw("hist");
  lg->Draw();
  cv.SaveAs(pdf);
}

} // namespace csi

void caf_signalinfo(std::vector<const char*> files, std::string name_out,
                    double arichX0 = -12.5, double arichY0 = 8.0, long nMax = -1)
{
  using namespace csi;
  gStyle->SetOptStat(0);

  // --- input ---
  TChain chain("recTree");
  for (auto f : files) { std::cout << "Adding file: " << f << std::endl; chain.Add(f); }
  caf::StandardRecord* rec = nullptr;
  chain.SetBranchAddress("rec", &rec);
  const bool hasCrossFlag = HasCrossFlag(&chain);
  const long nEnt = chain.GetEntries();
  const long nRun = (nMax < 0 || nMax > nEnt) ? nEnt : nMax;
  printf("caf_signalinfo: %ld / %ld events, ARICH tile centre (%.1f, %.1f) mm, G4 fcrossedArich %s\n",
         nRun, nEnt, arichX0, arichY0, hasCrossFlag ? "present" : "absent");

  gSystem->mkdir("plots", true);
  TFile* fout = new TFile(Form("%s.root", name_out.c_str()), "RECREATE");

  // --- output tree ---
  TTree* tout = new TTree("signalinfo", "truth signal category + ARICH reco, one row per event");
  int    evt, pdg, species, category, isSignal, aeroFromFlag, intRegion;
  double p0, pAero, xAero, yAero, intZ;
  int    nvtx, nsectrk, hasRing, usedTrack, nhit, trkPdg, trkIsBeam, pidLL;
  double radius, pzReco, pReco, dxTrk, dyTrk;
  tout->Branch("evt", &evt);
  tout->Branch("pdg", &pdg);
  tout->Branch("species", &species);          // tsd::Species: 0 pi 1 K 2 p 3 e 4 mu 5 other
  tout->Branch("category", &category);        // tsd::Category, 0 = SIGNAL
  tout->Branch("isSignal", &isSignal);
  tout->Branch("aeroFromFlag", &aeroFromFlag);
  tout->Branch("p0", &p0);                    // true P at generation [GeV]
  tout->Branch("pAero", &pAero);              // true P at aerogel US face [GeV], -1 unknown
  tout->Branch("xAero", &xAero);              // true x,y at aerogel US face [mm]
  tout->Branch("yAero", &yAero);
  tout->Branch("intZ", &intZ);                // first inelastic/decay z [mm], -1e9 none
  tout->Branch("intRegion", &intRegion);      // tsd::Region
  tout->Branch("nvtx", &nvtx);
  tout->Branch("nsectrk", &nsectrk);
  tout->Branch("hasRing", &hasRing);          // ring.arich[0].radius > 0
  tout->Branch("usedTrack", &usedTrack);
  tout->Branch("radius", &radius);
  tout->Branch("nhit", &nhit);
  tout->Branch("pzReco", &pzReco);            // sectrk[0].mom.Z(), -1 if no track
  tout->Branch("pReco", &pReco);
  tout->Branch("trkPdg", &trkPdg);            // sectrk[0].truth[0].pdgCode, 0 if none
  tout->Branch("trkIsBeam", &trkIsBeam);      // trkPdg == beam PDG
  tout->Branch("pidLL", &pidLL);              // argmin scoresLL: 0 pi 1 K 2 p, -1 none
  tout->Branch("dxTrk", &dxTrk);              // track posARICH - true beam at same z [mm]
  tout->Branch("dyTrk", &dyTrk);

  // --- histograms ---
  TH1D *hR[kNSpec][kNCat], *hNhit[kNSpec][kNCat];
  TH2D *hRvsP[kNSpec], *hPzRes[kNSpec];
  for (int s = 0; s < kNSpec; ++s) {
    for (int c = 0; c < kNCat; ++c) {
      hR[s][c]    = new TH1D(Form("hR_%s_%s", kSpecName[s], kCatName[c]),
                             Form("%s, selected;ring radius [mm];events", kSpecName[s]), 70, 0, 70);
      hNhit[s][c] = new TH1D(Form("hNhit_%s_%s", kSpecName[s], kCatName[c]),
                             Form("%s, selected;ring nhit;events", kSpecName[s]), 80, 0, 80);
    }
    hRvsP[s]  = new TH2D(Form("hRvsP_%s", kSpecName[s]),
                         Form("%s SIGNAL, selected;true P at aerogel [GeV/c];ring radius [mm]", kSpecName[s]),
                         120, 0, 120, 70, 0, 70);
    hPzRes[s] = new TH2D(Form("hPzRes_%s", kSpecName[s]),
                         Form("%s SIGNAL, selected;true P [GeV/c];reco Pz [GeV/c]", kSpecName[s]),
                         280, 0, 140, 280, 0, 140);
  }
  TH1D* hDx = new TH1D("hDxTrk", "SIGNAL: track at ARICH - true beam;#Deltax [mm];tracks", 200, -50, 50);
  TH1D* hDy = new TH1D("hDyTrk", "SIGNAL: track at ARICH - true beam;#Deltay [mm];tracks", 200, -50, 50);
  TH1D* hCatAll = new TH1D("hCatAll", ";;events", kNCat, 0, kNCat);
  TH1D* hCatSel = new TH1D("hCatSel", ";;events", kNCat, 0, kNCat);
  for (int c = 0; c < kNCat; ++c) {
    hCatAll->GetXaxis()->SetBinLabel(c + 1, kCatName[c]);
    hCatSel->GetXaxis()->SetBinLabel(c + 1, kCatName[c]);
  }

  long   nStep[kNSpec][kNCat][kNStep] = {};
  double confSig[3][3] = {}, confBkg[3][3] = {};
  long   nTrkMatch[kNCat] = {}, nTrkBeam[kNCat] = {};
  long   nData = 0;

  // ==========================================================================
  // Event loop
  // ==========================================================================
  for (long i = 0; i < nRun; ++i) {
    if (i % 2000 == 0) std::cout << "Event " << i << std::endl;
    chain.GetEntry(i);
    if (!rec->hdr.ismc) { ++nData; continue; }

    // ---- truth
    const TruthSig ts = Classify(rec->truth.beam, arichX0, arichY0, hasCrossFlag);
    evt = rec->hdr.evt; pdg = ts.pdg; species = ts.species; category = ts.category;
    isSignal = ts.isSignal; aeroFromFlag = ts.aeroFromFlag; p0 = ts.p0; pAero = ts.pAero;
    xAero = ts.xAero; yAero = ts.yAero; intZ = ts.intZ; intRegion = ts.intRegion;
    const double pTrue = pAero > 0 ? pAero : p0;

    // ---- reco (one SRARing is always written; radius <= 0 = no ring)
    nvtx    = rec->vtxs.vtx.size();
    nsectrk = nvtx ? (int)rec->vtxs.vtx[0].sectrk.size() : 0;
    const caf::SRARing* ring = rec->ring.arich.empty() ? nullptr : &rec->ring.arich[0];
    hasRing   = ring && ring->radius > 0 && std::isfinite(ring->radius);
    usedTrack = hasRing ? (int)ring->used_track : 0;
    radius    = hasRing ? ring->radius : -1;
    nhit      = hasRing ? ring->nhit : 0;
    const bool sel = (nsectrk == 1 && hasRing);   // caf_arichinfo selection

    pzReco = pReco = -1; trkPdg = 0; trkIsBeam = 0; pidLL = -1; dxTrk = dyTrk = -999;
    if (nsectrk >= 1) {
      const caf::SRSecondaryTrack& t = rec->vtxs.vtx[0].sectrk[0];
      pzReco = t.mom.Z(); pReco = std::sqrt(t.mom.Mag2());
      if (!t.truth.empty()) { trkPdg = t.truth[0].pdgCode; trkIsBeam = (trkPdg == pdg); }
      pidLL = RecoSpecLL(t.arich);
      double x, y, p, tx, ty;
      if (CrossPlane(rec->truth.beam.ftrajectory, t.posARICH.Z(), x, y, p, tx, ty)) {
        dxTrk = t.posARICH.X() - x; dyTrk = t.posARICH.Y() - y;
      }
    }

    // ---- fill
    long* st = nStep[species][category];
    st[kAll]++;
    if (nvtx)                st[kVtx]++;
    if (nsectrk == 1)        st[kOneSec]++;
    if (hasRing)             st[kRing]++;
    if (hasRing && usedTrack) st[kRingTrk]++;
    if (sel)                 st[kSel]++;
    hCatAll->Fill(category);

    if (sel) {
      hCatSel->Fill(category);
      hR[species][category]->Fill(radius);
      hNhit[species][category]->Fill(nhit);
      if (trkPdg != 0) { nTrkMatch[category]++; if (trkIsBeam) nTrkBeam[category]++; }
      if (isSignal) {
        if (pAero > 0) hRvsP[species]->Fill(pAero, radius);
        hPzRes[species]->Fill(pTrue, pzReco);
        if (dxTrk > -900) { hDx->Fill(dxTrk); hDy->Fill(dyTrk); }
      }
      if (species <= kP && pidLL >= 0) (isSignal ? confSig : confBkg)[species][pidLL]++;
    }
    tout->Fill();
  }
  if (nData) printf("Skipped %ld data events (truth needed)\n", nData);

  // ==========================================================================
  // Tables
  // ==========================================================================
  long nSpecTot[kNSpec] = {};
  for (int s = 0; s < kNSpec; ++s) for (int c = 0; c < kNCat; ++c) nSpecTot[s] += nStep[s][c][kAll];

  printf("\n=== Truth category per species (all events) ===\n%-14s", "");
  for (int s = 0; s < kNSpec; ++s) if (nSpecTot[s]) printf("%10s", kSpecName[s]);
  printf("\n");
  for (int c = 0; c < kNCat; ++c) {
    printf("%-14s", kCatName[c]);
    for (int s = 0; s < kNSpec; ++s) if (nSpecTot[s])
      printf("%9.2f%%", 100. * nStep[s][c][kAll] / nSpecTot[s]);
    printf("\n");
  }

  printf("\n=== Reco efficiency per truth category (all species summed) ===\n%-14s%8s", "", "N");
  for (int k = 1; k < kNStep; ++k) printf("%17s", kStepName[k]);
  printf("\n");
  for (int c = 0; c < kNCat; ++c) {
    long n[kNStep] = {};
    for (int s = 0; s < kNSpec; ++s) for (int k = 0; k < kNStep; ++k) n[k] += nStep[s][c][k];
    if (!n[kAll]) continue;
    printf("%-14s%8ld", kCatName[c], n[kAll]);
    for (int k = 1; k < kNStep; ++k) printf("%16.1f%%", 100. * n[k] / n[kAll]);
    printf("\n");
  }

  printf("\n=== SIGNAL reco efficiency per species ===\n%-8s%8s", "", "N");
  for (int k = 1; k < kNStep; ++k) printf("%17s", kStepName[k]);
  printf("\n");
  for (int s = 0; s < kNSpec; ++s) {
    const long* n = nStep[s][kSignal];
    if (!n[kAll]) continue;
    printf("%-8s%8ld", kSpecName[s], n[kAll]);
    for (int k = 1; k < kNStep; ++k) printf("%16.1f%%", 100. * n[k] / n[kAll]);
    printf("\n");
  }

  printf("\n=== Composition of the selection (1 sec. track + ring) ===\n%-14s", "");
  for (int s = 0; s < kNSpec; ++s) if (nSpecTot[s]) printf("%10s", kSpecName[s]);
  printf("%10s%22s\n", "all", "trk truth = beam PDG");
  for (int c = 0; c < kNCat; ++c) {
    long all = 0, allSel = 0;
    for (int s = 0; s < kNSpec; ++s) allSel += nStep[s][c][kSel];
    printf("%-14s", kCatName[c]);
    for (int s = 0; s < kNSpec; ++s) if (nSpecTot[s]) {
      long tot = 0; for (int cc = 0; cc < kNCat; ++cc) tot += nStep[s][cc][kSel];
      printf("%9.2f%%", tot ? 100. * nStep[s][c][kSel] / tot : 0.);
    }
    for (int s = 0; s < kNSpec; ++s) for (int cc = 0; cc < kNCat; ++cc) all += nStep[s][cc][kSel];
    printf("%9.2f%%", all ? 100. * allSel / all : 0.);
    if (nTrkMatch[c]) printf("%15.1f%% of %ld", 100. * nTrkBeam[c] / nTrkMatch[c], nTrkMatch[c]);
    printf("\n");
  }

  printf("\nSIGNAL track - true beam at the ARICH: dx mean %.2f rms %.2f, dy mean %.2f rms %.2f mm (%.0f tracks)\n",
         hDx->GetMean(), hDx->GetRMS(), hDy->GetMean(), hDy->GetRMS(), hDx->GetEntries());

  auto printConf = [](const char* tag, const double m[3][3]) {
    printf("LL PID, %s (rows true, cols LL pick):\n", tag);
    for (int t = 0; t < 3; ++t) {
      double n = m[t][0] + m[t][1] + m[t][2];
      if (n == 0) continue;
      printf("  true %-3s N %6.0f :", kPidName[t], n);
      for (int r = 0; r < 3; ++r) printf("  %s %5.1f%%", kPidName[r], 100. * m[t][r] / n);
      printf("\n");
    }
  };
  printf("\n"); printConf("SIGNAL", confSig); printConf("background categories", confBkg);

  // ==========================================================================
  // Plots + output
  // ==========================================================================
  const std::string pre = "plots/" + name_out;
  for (int s = 0; s < kNSpec; ++s) {
    if (!nSpecTot[s]) continue;
    DrawStack(hR[s],    Form("%s, selected;ring radius [mm];events", kSpecName[s]),
              Form("%s_radius_%s.pdf", pre.c_str(), kSpecName[s]));
    DrawStack(hNhit[s], Form("%s, selected;ring nhit;events", kSpecName[s]),
              Form("%s_nhit_%s.pdf", pre.c_str(), kSpecName[s]));
  }
  {
    TCanvas c("", "", 1500, 500); c.Divide(3, 1);
    for (int s = 0; s < 3; ++s) { c.cd(s + 1); hRvsP[s]->Draw("colz"); }
    c.SaveAs(Form("%s_RvsP_signal.pdf", pre.c_str()));
  }
  {
    TCanvas c("", "", 1100, 500); c.Divide(2, 1);
    c.cd(1); hDx->Draw("hist"); c.cd(2); hDy->Draw("hist");
    c.SaveAs(Form("%s_trackVsTruth.pdf", pre.c_str()));
  }
  {
    TCanvas c("", "", 900, 600);
    TH1D* a = (TH1D*)hCatAll->Clone("hCatAllN"); TH1D* b = (TH1D*)hCatSel->Clone("hCatSelN");
    if (a->Integral() > 0) a->Scale(1. / a->Integral());
    if (b->Integral() > 0) b->Scale(1. / b->Integral());
    a->SetLineWidth(2); b->SetLineWidth(2); b->SetLineColor(kRed + 1);
    a->SetMaximum(1.05); a->SetMinimum(0); a->GetYaxis()->SetTitle("fraction");
    a->Draw("hist"); b->Draw("hist same");
    TLegend lg(0.6, 0.75, 0.88, 0.88); lg.SetBorderSize(0);
    lg.AddEntry(a, "all events", "l"); lg.AddEntry(b, "selected (1 trk + ring)", "l"); lg.Draw();
    c.SaveAs(Form("%s_categories.pdf", pre.c_str()));
  }
  TH2D* cS = DrawConfusion("confLL_signal", "LL PID, SIGNAL", confSig, Form("%s_LL_signal.pdf", pre.c_str()));
  TH2D* cB = DrawConfusion("confLL_bkg", "LL PID, background", confBkg, Form("%s_LL_bkg.pdf", pre.c_str()));

  fout->cd();
  tout->Write();
  for (int s = 0; s < kNSpec; ++s) {
    if (!nSpecTot[s]) continue;
    for (int c = 0; c < kNCat; ++c) { hR[s][c]->Write(); hNhit[s][c]->Write(); }
    hRvsP[s]->Write(); hPzRes[s]->Write();
  }
  hDx->Write(); hDy->Write(); hCatAll->Write(); hCatSel->Write(); cS->Write(); cB->Write();
  fout->Close();
  printf("\nWrote %s.root (tree 'signalinfo', join on evt) and %s_*.pdf\n", name_out.c_str(), pre.c_str());
}

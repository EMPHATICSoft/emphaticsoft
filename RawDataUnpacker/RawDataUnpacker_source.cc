///////////////////////////////////////////////////////////////////////
// Class:       RawDataUnpacker
// Module Type: input source
// Author:      jpaley@fnal.gov, eflumerf@fnal.gov
// Description: start with an artdaq RawInput source, and create art::Events
//              based on the fragments stored there.
////////////////////////////////////////////////////////////////////////

#include "artdaq/ArtModules/ArtdaqFragmentNamingService.h"
#include "art/Framework/Core/InputSourceMacros.h"
#include "art/Framework/IO/Sources/Source.h"
#include "art/Framework/IO/Sources/put_product_in_principal.h"
#include "artdaq-core/Data/ContainerFragment.hh"
#include "canvas/Persistency/Provenance/FileFormatVersion.h"
#include "canvas/Persistency/Provenance/RunAuxiliary.h"
#include "canvas/Persistency/Provenance/SubRunAuxiliary.h"
#include "canvas/Utilities/Exception.h"
#include "canvas/Persistency/Common/Wrapper.h"
#include "messagefacility/MessageLogger/MessageLogger.h"

#include "emphatic-artdaq/Overlays/TRB3Fragment.hh"
#include "emphatic-artdaq/Overlays/CAENV1720Fragment.hh"
#include "emphatic-artdaq/Overlays/FragmentType.hh"

#include "RawData/WaveForm.h"
#include "RawData/TRB3RawDigit.h"
#include "RawData/SSDRawDigit.h"

#include "RawDataUnpacker/Unpacker.h"
#include "RawDataUnpacker/SSDUnpacker.h"
#include "RawDataUnpacker/RawDataUnpacker_source.h"

//#include "ChannelMap/ChannelMapService.h"

#include "TFile.h"
#include "TBranch.h"
#include "TTree.h"
#include "TString.h"
#include "TF1.h"
#include "TFitResult.h"
#include "TFitResultPtr.h"
#include "cetlib_except/exception.h"
#include "TGraph.h"
#include "TVector.h"

#include <iostream>
#include <fstream>

#include <cmath>
#include <iterator>
#include <algorithm>
#include <limits>
#include <dirent.h>

#include "TimeSync.h"

namespace {
  // Read product for given type T
  template <typename T>
  T const* readProduct(TTree& events, std::string const& branchName)
  {
    art::EDProduct* p = nullptr;
    TBranch* branch = events.GetBranch(branchName.c_str());
    if (!branch) return nullptr;
    events.SetBranchAddress(branchName.c_str(), &p);
    // Read only this branch: TTree::GetEntry would also re-read the branches of earlier calls,
    // whose addresses point at those calls' (gone) local pointers
    branch->GetEntry(0);

    auto wrapped_product = dynamic_cast<art::Wrapper<T> const*>(p);
    if (!wrapped_product) {
      return nullptr;
    }
    if (!wrapped_product->isPresent()) {
      return nullptr;
    }

    return wrapped_product->product();
  }
}

namespace emph {

namespace rawdata {

  /***************************************************************************/

  Unpacker::Unpacker(fhicl::ParameterSet const& ps, art::ProductRegistryHelper& help, art::SourceHelper const& pm) :
    fSourceHelper(pm)
  {
    // One art file (one spill) per job: the time sync, the event stack and previousFile/nextFile
    // belong to that spill. A second file used to be skipped without a word.
    auto fileNames = ps.get<std::vector<std::string> >("fileNames", {});
    if (fileNames.size() > 1)
      throw art::Exception(art::errors::Configuration)
	<< "RawDataUnpacker: one input file per job (got " << fileNames.size() << "); run one job per subrun file\n";

    fDAQDataLabel = ps.get<std::string>("daqLabel","daq");
    fCreateArtEvents = ps.get<bool>("createArtEvents",true);
    fNumWaveFormPlots = ps.get<int>("numWaveFormPlots",100);
    fTimeWindow = ps.get<uint64_t>("timeWindow",20000);
    fNEvents    = ps.get<uint64_t>("nEvents",-1);
    fVerbosity  = ps.get<int>("verbosity",0);
    fSSDFilePrefix = ps.get<std::string>("SSDFilePrefix",
					 "RawDataSaver0FER1_Run");
    fReadSSDData = ps.get<bool>("readSSDData",false);
    fReadCAENData = ps.get<bool>("readCAENData",false);
    fReadTRB3Data = ps.get<bool>("readTRB3Data",false);
    fNFER = ps.get<int>("NFER",0); // Number of Front End Readouts: used for merging SSD data
    fBCOx = ps.get<double>("BCOx",151.1515152); // Scales SSD timestamps (related to clock freq of SSD)
    fSeedTimeSync = ps.get<bool>("seedTimeSync",true); // seed TWCorr0/1 from inter-trigger gaps (see seedSync in TimeSync.h)
    fSeedMinMatchFraction = ps.get<double>("seedMinMatchFraction",0.5); // a seed counts only if this fraction of the child's events match
    fMinCoverage = ps.get<double>("minCoverage",0.5); // synced readout with entries in fewer of the grandfather's events: flag kLowCoverage (data not recorded)
    fMinMatchFraction = ps.get<double>("minMatchFraction",0.2); // a board (or the SSDs) with fewer matched events after calibration is left out of the events
    fGlobalSyncFallback = ps.get<bool>("globalSyncFallback",true); // seed failed: try the whole-stream histogram (globalSync in TimeSync.h)
    fSSDFromRun = ps.get<bool>("SSDFromRun",false); // SSD file misnumbered (doesn't seed, empty or missing): take the spill's SSD events from the run's SSD files by time (seedTimeSync)
    fMatchOnLine = ps.get<bool>("matchOnLine",true); // a seeded / fitted board is paired directly on its line, not by the windowed cross-correlation
    // centring check (flag only): [SSD, CAEN/TRB3] limits in ns for the residual peak's distance from the line; [] = off
    auto centring = ps.get<std::vector<double> >("centringCheckLimits",{150,25});
    fCentringCheck = centring.size() == 2;
    if(!centring.empty() && !fCentringCheck) throw cet::exception("RawDataUnpacker") << "centringCheckLimits must be [] or [SSD, board]";
    fCentringLimitSSD = fCentringCheck ? centring[0] : 0; fCentringLimitBoard = fCentringCheck ? centring[1] : 0;
    // event building: an entry joins a trigger's event when lo <= t_trigger - t_entry <= hi (ns, on the grandfather time)
    auto ssdAttach = ps.get<std::vector<int64_t> >("ssdAttachWindow",{-350,200}); // SSD frames: late (negative) to early edge
    if(ssdAttach.size() != 2 || ssdAttach[0] > ssdAttach[1]) throw cet::exception("RawDataUnpacker") << "ssdAttachWindow must be [low, high] with low <= high";
    fSSDAttachLow = ssdAttach[0]; fSSDAttachHigh = ssdAttach[1];
    auto ssdAligned = ps.get<std::vector<int64_t> >("ssdAlignedWindow",{-75,75}); // event time - SSD time inside: aligned; below: late shelf, above: early shelf (EventSync flags)
    if(ssdAligned.size() != 2 || ssdAligned[0] > ssdAligned[1]) throw cet::exception("RawDataUnpacker") << "ssdAlignedWindow must be [low, high] with low <= high";
    fSSDAlignedLow = ssdAligned[0]; fSSDAlignedHigh = ssdAligned[1];
    fPrevEventTime = 0; fHavePrevEvent = false;
    fEventFlagCounts.assign(16, 0); fEventSyncCount = 0; fEventMissingSSD = 0; fEventMissingAny = 0;
    fBoardAttachWindow = ps.get<int64_t>("boardAttachWindow",50); // CAEN and TRB3: +-
    fAmbiguousSSDDistance = ps.get<int64_t>("ambiguousSSDDistance",1000); // another trigger this close: the SSD frame's owner is not certain
    fAmbiguousSSDMode = ps.get<std::string>("ambiguousSSDMode","flag"); // "flag" (attach, mark the event's SSD degraded), "drop" (not attached), "none"
    if(fAmbiguousSSDMode != "flag" && fAmbiguousSSDMode != "drop" && fAmbiguousSSDMode != "none")
      throw cet::exception("RawDataUnpacker") << "ambiguousSSDMode must be flag, drop or none, not " << fAmbiguousSSDMode;
    fSSDSynced = true;
    // neighbouring art files (same run, subrun -1 and +1) for misfiled TRB3 data; empty = not used
    for (int fileOffset : {-1, +1}) {
      std::string label = fileOffset < 0 ? "previous" : "next";
      auto fileName = ps.get<std::string>(label + "File", "");
      if (fReadTRB3Data && !fileName.empty())
	fTRB3Neighbours.push_back({label, fileOffset, fileName});
    }
    help.reconstitutes<emph::dq::SyncQuality, art::InSubRun>("raw","TimeSync");
    help.reconstitutes<emph::dq::EventSync, art::InEvent>("raw","TimeSync");
    fLostDetectors = 0;
    fPartialDetectors = 0;
    fMakeTDiffHistos = ps.get<bool>("makeTDiffHistos",false);
    fMakeTimeWalkHistos = ps.get<bool>("makeTimeWalkHistos",false);

    std::string detStr;
    for (int idet=0; idet<emph::geo::NDetectors; ++idet) {
      if (idet == int(emph::geo::SSD)) continue;
      if (idet == int(emph::geo::RPC)) continue;
      if (idet == int(emph::geo::ARICH)) continue;
      detStr = emph::geo::DetInfo::Name(emph::geo::DetectorType(idet));
      help.reconstitutes<std::vector<emph::rawdata::WaveForm>, art::InEvent>("raw",detStr);
    }

    detStr = emph::geo::DetInfo::Name(emph::geo::DetectorType(emph::geo::ARICH));
    help.reconstitutes<std::vector<emph::rawdata::TRB3RawDigit>, art::InEvent>("raw",detStr);
    detStr = emph::geo::DetInfo::Name(emph::geo::DetectorType(emph::geo::T0));
    help.reconstitutes<std::vector<emph::rawdata::TRB3RawDigit>, art::InEvent>("raw",detStr);
    detStr = emph::geo::DetInfo::Name(emph::geo::DetectorType(emph::geo::RPC));
    help.reconstitutes<std::vector<emph::rawdata::TRB3RawDigit>, art::InEvent>("raw",detStr);
    detStr = emph::geo::DetInfo::Name(emph::geo::DetectorType(emph::geo::SSD));
    help.reconstitutes<std::vector<emph::rawdata::SSDRawDigit>, art::InEvent>("raw",detStr);

    fCurrentFilename = "";

    fIsFirst = true;

    fTimeOffset = 0;

    fEvtCount = 0;

    fSpillTime = 0;

    // create TTree for TRB3RawDigits
    art::ServiceHandle<art::TFileService> tfs;

    fTRB3Tree = tfs->make<TTree>("TRB3Tree","");
    fTRB3Tree->Branch("headerWord",&fTRB3_HeaderWord);
    fTRB3Tree->Branch("measurement",&fTRB3_Measurement);
    fTRB3Tree->Branch("channel",&fTRB3_Channel);
    fTRB3Tree->Branch("finetime",&fTRB3_FineTime);
    fTRB3Tree->Branch("epochtime",&fTRB3_EpochTime);
    fTRB3Tree->Branch("coarsetime",&fTRB3_CoarseTime);

  }

  /***************************************************************************/

  void Unpacker::closeCurrentFile()
  {

  }

  /***************************************************************************/

  void Unpacker::readFile(std::string const &name,
			 art::FileBlock* &fb)
  {
    fCurrentFilename = name;
    fb = new art::FileBlock(art::FileFormatVersion{1, "RawEvent2022"},
			    fCurrentFilename);
  }

  /***************************************************************************/

  namespace {
    // all SSD events of one merged SSD file, in file order (as createSSDDigits always read them); false if it can't be opened
    bool readSSDFile(const std::string& fileName, std::vector<std::pair<uint64_t, std::vector<emph::rawdata::SSDRawDigit> > >& events)
    {
      std::ifstream ssdFile(fileName);
      if (!ssdFile.is_open()) return false;
      events.push_back(SSDUnpack::readSSDHitsFromFileStream(ssdFile,true));
      while (!ssdFile.eof())
	events.push_back(SSDUnpack::readSSDHitsFromFileStream(ssdFile,false));
      return true;
    }
  }

  bool Unpacker::createSSDDigits()
  {
    char fileName[256];
    sprintf(fileName,"%sRun%d_%d.dat",fSSDFilePrefix.c_str(),fRun,fSubrun);
    if (!readSSDFile(fileName, fSSDRawDigits)) {
      std::cerr << "Error: cannot open " << fileName << std::endl;
      // misnumbered SSD files can leave a subrun without its own file: with SSDFromRun its SSD events come from the run's other files;
      // no SSD file of the run there at all is a wrong SSDFilePrefix (or missing data), so stop as without SSDFromRun
      if (!fSSDFromRun) return false;
      if (runSSDFiles().empty()) {
	std::cerr << "Error: no SSD file of run " << fRun << " under " << fSSDFilePrefix << " (SSDFromRun): check SSDFilePrefix" << std::endl;
	return false;
      }
      std::cout << "SSD file missing: SSD events from the run's other SSD files (SSDFromRun)" << std::endl;
    }
    std::cout <<  "Found " << fSSDRawDigits.size() << " SSD events"
	      << std::endl;
    return true;
  }

  std::vector<std::pair<int, std::string> > Unpacker::runSSDFiles()
  {
    // SSDFilePrefix is "<dir>/" or "<dir>/<name start>"; the subrun's file is <prefix>Run<run>_<subrun>.dat
    auto slash = fSSDFilePrefix.rfind('/');
    std::string dirPart = slash == std::string::npos ? "" : fSSDFilePrefix.substr(0, slash + 1);
    std::string base = slash == std::string::npos ? fSSDFilePrefix : fSSDFilePrefix.substr(slash + 1);
    const std::string head = base + "Run" + std::to_string(fRun) + "_";
    std::vector<std::pair<int, std::string> > files;
    DIR* dir = opendir(dirPart.empty() ? "." : dirPart.c_str());
    if (!dir) return files;
    while (dirent* entry = readdir(dir)) {
      std::string name = entry->d_name;
      if (name.size() <= head.size() + 4 || name.compare(0, head.size(), head) != 0 || name.compare(name.size() - 4, 4, ".dat") != 0) continue;
      std::string number = name.substr(head.size(), name.size() - head.size() - 4);
      if (number.empty() || number.size() > 6 || number.find_first_not_of("0123456789") != std::string::npos) continue;
      files.push_back({std::stoi(number), dirPart + name});
    }
    closedir(dir);
    std::sort(files.begin(), files.end());
    return files;
  }

  /***************************************************************************/

  void Unpacker::readTRB3Containers(TTree& events,
				    std::unordered_map<artdaq::Fragment::fragment_id_t,std::vector<std::vector<emph::rawdata::TRB3RawDigit> > >& digits,
				    std::unordered_map<artdaq::Fragment::fragment_id_t,std::vector<uint64_t> >& timestamps,
				    std::vector<artdaq::Fragment::fragment_id_t>& boards)
  {
    // TRB3 digits and timestamps per board from one art file's Events tree; boards in container order
    std::unordered_map<artdaq::Fragment::fragment_id_t,artdaq::FragmentPtrs> TRB3ContainerFragments;
    auto TRB3CFrag = readProduct<std::vector<artdaq::Fragment> >(events, "artdaq::Fragments_daq_ContainerTRB3_DAQEventBuilder.");
    if (!TRB3CFrag) return;
    for (const auto& cont : *TRB3CFrag) {
      artdaq::ContainerFragment contf(cont);
      if (contf.fragment_type() != ots::detail::FragmentType::TRB3) {
	std::cout << "oh oh" << std::endl;
	break;
      }
      for (size_t ifrag=0; ifrag < contf.block_count(); ++ifrag) {
	TRB3ContainerFragments[cont.fragmentID()].emplace_back(std::move(contf[ifrag]));
	if (std::find(boards.begin(),boards.end(),cont.fragmentID()) == boards.end())
	  boards.push_back(cont.fragmentID());
      }
    }
    std::cout << "TRB3 block count: " << TRB3CFrag->size()
	      << std::endl;

    for (auto& [cfragId, cfrags] : TRB3ContainerFragments) {
      while (!cfrags.empty()) {
	auto& cfrag = *(cfrags.front());
	emphaticdaq::TRB3Fragment trb3frag(cfrag);
	digits[cfragId].push_back(Unpack::GetTRB3RawDigitsFromFragment(trb3frag));
	timestamps[cfragId].push_back(cfrag.timestamp());
	cfrags.pop_front();
      }
      std::cout << "Made " << digits[cfragId].size()
		<< " vectors of TRB3 digits for Frag Id "
		<< cfragId << std::endl;
    }
  }

  /***************************************************************************/

  bool Unpacker::readNeighbourTRB3(size_t ineighbour)
  {
    auto& neighbour = fTRB3Neighbours[ineighbour];
    if (neighbour.isRead) return !neighbour.boards.empty();
    neighbour.isRead = true;
    std::unique_ptr<TFile> input_file{TFile::Open(neighbour.fileName.c_str())};
    if (!input_file || input_file->IsZombie()) {
      std::cerr << "TRB3: cannot open " << neighbour.label << " file " << neighbour.fileName << std::endl;
      return false;
    }
    std::unique_ptr<TTree> events{input_file->Get<TTree>("Events")};
    if (!events) {
      std::cerr << "TRB3: no Events tree in " << neighbour.label << " file " << neighbour.fileName << std::endl;
      return false;
    }
    std::cout << "TRB3: reading the " << neighbour.label << " file " << neighbour.fileName << std::endl;
    readTRB3Containers(*events, neighbour.digits, neighbour.timestamps, neighbour.boards);
    neighbour.shifted = fixTRB3Timestamps(neighbour.timestamps, neighbour.boards);
    return !neighbour.boards.empty();
  }

  std::vector<uint64_t> Unpacker::readNextCAENTimes()
  {
    // header timestamps of the next art file's CAEN V1720 board with the most triggers, to check whether this
    // file's TRB3 data are the next spill's (kTRB3ToNeighbour); unwrapped like fixCAENTimestamps (31 bit x 8 ns)
    std::vector<uint64_t> best;
    for (auto& neighbour : fTRB3Neighbours) {
      if (neighbour.fileOffset != +1) continue;
      std::unique_ptr<TFile> input_file{TFile::Open(neighbour.fileName.c_str())};
      if (!input_file) { std::cerr << "CAEN: cannot open the next file " << neighbour.fileName << std::endl; return best; }
      std::unique_ptr<TTree> events{input_file->Get<TTree>("Events")};
      if (!events) return best;
      auto V1720CFrag = readProduct<std::vector<artdaq::Fragment> >(*events, "artdaq::Fragments_daq_ContainerCAENV1720_DAQEventBuilder.");
      if (!V1720CFrag) return best;
      std::unordered_map<artdaq::Fragment::fragment_id_t, std::vector<uint64_t> > times;
      for (const auto& cont : *V1720CFrag) {
        artdaq::ContainerFragment contf(cont);
        for (size_t ifrag = 0; ifrag < contf.block_count(); ++ifrag) times[cont.fragmentID()].push_back(contf.at(ifrag)->timestamp());
      }
      for (auto& [id, t] : times) if (t.size() > best.size()) best = t;
      if (!best.empty()) best.erase(best.begin()); // spill-start marker
      const uint64_t wrap = (uint64_t(1) << 31) * 8;
      uint64_t add = 0;
      for (size_t i = 1; i < best.size(); ++i) {
        if (best[i] + add + 10000000000ULL < best[i-1]) add += wrap; // step back > 10 s: wrap
        best[i] += add;
      }
      std::cout << "CAEN: " << best.size() << " triggers read from the next file " << neighbour.fileName << std::endl;
    }
    return best;
  }

  /***************************************************************************/

  bool Unpacker::createDigitsFromArtdaqEvent()
  {
    std::unordered_map<artdaq::Fragment::fragment_id_t,artdaq::FragmentPtrs> C1720ContainerFragments;

    std::unique_ptr<TFile> input_file{TFile::Open(fCurrentFilename.c_str())};
    if (!input_file) {
      std::cerr << "Could not open file.\n" << std::endl;
      return false;
    }
    std::cout << "opened file" << std::endl;
    std::unique_ptr<TTree> events{input_file->Get<TTree>("Events")};
    if (!events) {
      std::cerr << "Could not find Events tree.\n";
      return false;
    }
    std::cout << "tree size = " << events->GetEntries() << std::endl;

    auto V1720CFrag = readProduct<std::vector<artdaq::Fragment> >(*events, "artdaq::Fragments_daq_ContainerCAENV1720_DAQEventBuilder.");

    art::ServiceHandle<art::TFileService> tfs;
    art::TFileDirectory tdir2 = tfs->mkdir("TimeDiffs","");
    char hname[256];
    char htitle[256];

    if (fReadCAENData) {
      if (V1720CFrag) {
	for (const auto& cont : *V1720CFrag) {
	  artdaq::ContainerFragment contf(cont);
	  if (contf.fragment_type() != ots::detail::FragmentType::CAENV1720) {
	    std::cout << "oh oh" << std::endl;
	    break;
	  }
	  for (size_t ifrag=0; ifrag < contf.block_count(); ++ifrag) {
	    C1720ContainerFragments[cont.fragmentID()].emplace_back(std::move(contf[ifrag]));
	    if (std::find(fFragId.begin(),fFragId.end(),cont.fragmentID()) == fFragId.end())
	      fFragId.push_back(cont.fragmentID());
	  }
	}
	std::cout << "V1720 block count: " << V1720CFrag->size()
		  << std::endl;
      }
    }

    if (fReadTRB3Data) {
      std::vector<artdaq::Fragment::fragment_id_t> trb3Boards;
      readTRB3Containers(*events, fTRB3RawDigits, fFragTimestamps, trb3Boards);
      for (auto fragId : trb3Boards) {
	fFragCounter[fragId] = 0;
	if (std::find(fFragId.begin(),fFragId.end(),fragId) == fFragId.end())
	  fFragId.push_back(fragId);
	if (std::find(fTRB3FragIds.begin(),fTRB3FragIds.end(),fragId) == fTRB3FragIds.end())
	  fTRB3FragIds.push_back(fragId);
      }

      // now fill TRB3 TTree
      for (const auto & trb3digMap : fTRB3RawDigits) { // loop over map
	for (auto & digVec : trb3digMap.second) { // loop over vector of vectors
	  fTRB3_HeaderWord.clear();
	  fTRB3_Measurement.clear();
	  fTRB3_Channel.clear();
	  fTRB3_FineTime.clear();
	  fTRB3_EpochTime.clear();
	  fTRB3_CoarseTime.clear();
	  for (auto & dig : digVec) { // loop over vector
	    fTRB3_HeaderWord.push_back(dig.GetFPGAHeaderWord());
	    fTRB3_Measurement.push_back(dig.GetMeasurement());
	    fTRB3_Channel.push_back(dig.GetChannel());
	    fTRB3_FineTime.push_back(dig.GetFineTime());
	    fTRB3_EpochTime.push_back(dig.GetEpochCounter());
	    fTRB3_CoarseTime.push_back(dig.GetCoarseTime());
	  }
	  fTRB3Tree->Fill();
	}
      }
    }

    auto cfragIter = C1720ContainerFragments.begin();

    while (cfragIter != C1720ContainerFragments.end()) {
      // initialize counter
      fFragCounter[(*cfragIter).first] = 0;
      if (std::find(fCAENFragIds.begin(),fCAENFragIds.end(),(*cfragIter).first) == fCAENFragIds.end())
	fCAENFragIds.push_back((*cfragIter).first);

      // now make digits
      while (! ((*cfragIter).second.empty())) {
	auto& cfrag = *((*cfragIter).second.front());
	auto cfragId = (*cfragIter).first;
	emphaticdaq::CAENV1720Fragment caenfrag(cfrag);
	fWaveForms[cfragId].push_back(Unpack::GetWaveFormsFrom1720Fragment(caenfrag,cfragId));
	fFragTimestamps[cfragId].push_back(cfrag.timestamp());
	fCAENEventCounter[cfragId].push_back(caenfrag.Event()->Header.eventCounter);
	fCAENHostTime[cfragId].push_back(caenfrag.Metadata() ? uint64_t(caenfrag.Metadata()->timeStampSec) * 1000000000ULL + caenfrag.Metadata()->timeStampNSec : 0);
	(*cfragIter).second.pop_front();
      }
      std::cout << "Made " << fWaveForms[(*cfragIter).first].size()
		<< " vectors of WaveForms for Frag Id " << (*cfragIter).first
		<< std::endl;
      ++cfragIter;
   }

    // now fill C1720 TTree
    for (const auto & wvfmMap : fWaveForms) { // loop over map
      for (auto & wvfmVec : wvfmMap.second) { // loop over vector of vectors=
	for (auto & wvfm : wvfmVec) { // loop over vector
	  int ichan = wvfm.Board()*100 + wvfm.Channel();
	  sprintf(hname,"C1720_%d_%d",wvfm.Board(),wvfm.Channel());
	  art::TFileDirectory tdir = tfs->mkdir(hname,"");
	  if ( ! fC1720_HistCount.count(ichan))
	    fC1720_HistCount[ichan] = 0;
	  int ih = fC1720_HistCount[ichan];
	  if (ih < fNumWaveFormPlots) {
	    sprintf(hname,"C1720_%d_%d_h%03d",wvfm.Board(),wvfm.Channel(),ih);
	    sprintf(htitle,"Integrated Waveforms for CAEN 1720 Board %d, Channel %d, Fragment %d, Run %d, Subrun %d",wvfm.Board(),wvfm.Channel(), ih, fRun, fSubrun);
	    std::vector<uint16_t> adc = wvfm.AllADC();
	    int nsamp = adc.size();
	    TH1I* h1 = tdir.make<TH1I>(hname,htitle,nsamp,0.,float(nsamp));
	    for (size_t i=0; i<adc.size() && int(i)<nsamp; ++i)
	      h1->SetBinContent(i+1,adc[i]);
	    fC1720_HistCount[ichan] += 1;
	  }
	}
      }
    }

    return true;
  }

  /***************************************************************************/

  void Unpacker::makeTDiffHistos()
  {
    art::ServiceHandle<art::TFileService> tfs;
    art::TFileDirectory tdir2 = tfs->mkdir("TimeDiffs","");
    std::vector<TH1I*> tdiffHist;
    char hname[256];
    char htitle[256];
    for (size_t ifrag=0; ifrag<fFragId.size(); ++ifrag) {
      auto fragId = fFragId[ifrag];
      sprintf(hname,"tDiff_%d",fragId);
      sprintf(htitle,"Fragment Time Differences, Board %d;Time differences (ns);# of Occurrences",fragId);
      tdiffHist.push_back(tdir2.make<TH1I>(hname,htitle,250,0,500000));
      for (size_t i=1; i<fFragTimestamps[fragId].size(); ++i) {
	uint64_t tdiff = fFragTimestamps[fragId][i]-fFragTimestamps[fragId][i-1];
	tdiffHist[ifrag]->Fill(tdiff);
      }
    }
  }

  /***************************************************************************/

	void Unpacker::makeDiffDiffHistos(artdaq::Fragment::fragment_id_t idA, artdaq::Fragment::fragment_id_t idB) {
		const auto ssdId = 773; // ssd fragId equivalent
		art::ServiceHandle<art::TFileService> tfs;
		art::TFileDirectory tdir2 = tfs->mkdir("DiffOfDiff","");
		//std::vector<TH1I*> DiffOfDiff;
		char hname[256];
		char htitle[256];
		sprintf(hname,"diff_%d__wrt_%d", idA, idB);
		sprintf(htitle,"Fragment Time Differences of Differences, Boards (%d,%d);Difference of Time Differences (ns);# of Occurrences", idA, idB);
		TH1I* diffDiff = tdir2.make<TH1I>(hname,htitle,200,-200,200);

		int64_t timeBuffer[2] = {0,0};
		bool isFirst = true;
		for(auto event : eventStack) {
			int gotBoth = 0;
			// Check if next event has both
			for(auto attendee : event.second) {
				auto fragId = attendee.first;
				if(fragId == idA || fragId == idB) {
					if(gotBoth > 0) { // break on second time through this check
						gotBoth++;
						break;
					} else // first time through this check
						gotBoth++;
				}
			}

			if(gotBoth != 2) continue; // check next event

			int64_t difference = timeBuffer[0] - timeBuffer[1];
			for(auto attendee : event.second) {
				auto fragId = attendee.first;
				auto index = attendee.second;

				int64_t time = 0;
				if(fragId == ssdId) // SSD
					time = std::round(fTWCorr0[fragIdGrandfather] + fTWCorr1[fragIdGrandfather] * fBCOx * fSSDRawDigits[index].first);
				else if(fragId != fragIdGrandfather) // CAEN and TRB3 children
					time = std::round(fTWCorr0[fragId] + fTWCorr1[fragId]*fFragTimestamps[fragId][index]);
				else // grandfather
					time = fFragTimestamps[fragIdGrandfather][index];
				if(fragId == idA) {
					difference -= time;
					timeBuffer[0] = time;
				}
				if(fragId == idB) {
					difference += time;
					timeBuffer[1] = time;
				}
			}

			if(!isFirst) {
				diffDiff->Fill(difference);
			} else {
				isFirst = false;
			}
		}
	}

  /***************************************************************************/
	void Unpacker::calcTimeWalkCorr(artdaq::Fragment::fragment_id_t idChild) {
		if(idChild == fragIdGrandfather) {
			std::cout << "Calculating linear fit for (" << fragIdGrandfather <<", SSDs)"<< std::endl;
		} else {
			std::cout << "Calculating linear fit for (" << fragIdGrandfather << ", " <<idChild << ")" << std::endl;
		}

		// Set up names
		art::ServiceHandle<art::TFileService> tfs;
		art::TFileDirectory tdir2 = tfs->mkdir("TimeWalk","");
		char hname[256];
		char htitle[256];
		if(idChild == fragIdGrandfather) {
			// store SSDs graph in the grandfather part of the array
			sprintf(hname,"twSSD");
			sprintf(htitle,"Event Time Walk SSD; Board %d Timestamp (ns); SSD (ns)", fragIdGrandfather);
		} else {
			sprintf(hname,"tw_%d",idChild);
			sprintf(htitle,"Event Time Walk, Board %d; Board %d Timestamp (ns); Board %d (ns)",
				idChild, fragIdGrandfather, idChild);
		}
		if(fMakeTimeWalkHistos)
			fTvsT[idChild] = tdir2.make<TGraph>();
		else
			fTvsT[idChild] = new TGraph();
		fTvsT[idChild]->SetTitle(htitle);

		if(masks[idChild].empty()) return;

		// iG = index of grandfather
		auto counter = 0;
		for(size_t iG = 0; iG < fFragTimestamps[fragIdGrandfather].size(); ++iG) {
			// iC = index of child
			auto iC = masks[idChild][iG];
			if(iC != -1) {
				auto timeStamp = fFragTimestamps[idChild][iC];
				if(idChild == fragIdGrandfather)
					timeStamp = fBCOx*fSSDRawDigits[iC].first;
				// Make grandfather Y-Axis to make conversion easier
				fTvsT[idChild]->SetPoint(counter++, timeStamp, fFragTimestamps[fragIdGrandfather][iG]);
			}
		}

		char graph[256];

		if(counter < 3) { // no line through fewer points; dropUnsyncedBoards() leaves such a board out
			std::cout << "Too few matches (" << counter << ") for a linear fit, correction unchanged" << std::endl;
			return;
		}
		TFitResultPtr fitResult = fTvsT[idChild]->Fit("pol1", "S");

		// save fits
		TF1* f1 = fTvsT[idChild]->GetFunction("pol1");
		if(!f1) return;
		if(idChild == fragIdGrandfather) sprintf(graph,"tw_SSD_Fit");
		else sprintf(graph,"tw_%d_Fit", idChild);

		if(fMakeTimeWalkHistos) {
			fTvsT[idChild]->Write(hname);
			//f1->Write(graph);
		}
#ifdef VERBOSE
		if(idChild == idChild) {
			printf("Board SSD: twcorr intercept = %16.16f\n", f1->GetParameter(0));
			printf("Board SSD: twcorr slope = %16.16f\n", f1->GetParameter(1));
		} else {
			printf("Board %d: twcorr intercept = %16.16f\n", idChild, f1->GetParameter(0));
			printf("Board %d: twcorr slope = %16.16f\n", idChild, f1->GetParameter(1));
		}
#endif

		if(fTWErr0[idChild] < 1.1*f1->GetParError(0) || fTWErr1[idChild] < 1.1*f1->GetParError(1)) {
			// if fit is worse, don't update parameters
			return;
		}

		fTWCorr0[idChild] = f1->GetParameter(0);
		fTWCorr1[idChild] = f1->GetParameter(1);

		fTWErr0[idChild] = f1->GetParError(0);
		fTWErr1[idChild] = f1->GetParError(1);

		// error of the corrected time at the first and last matched event (largest there):
		// var(t) = var(p0) + 2 t cov(p0,p1) + t^2 var(p1)
		fTWEdgeErr[idChild] = INT_MAX;
		if(fitResult.Get() && fitResult->IsValid()) {
			const double* x = fTvsT[idChild]->GetX();
			const double edges[2] = {*std::min_element(x, x + fTvsT[idChild]->GetN()), *std::max_element(x, x + fTvsT[idChild]->GetN())};
			double edgeErr = 0;
			for(double time : edges)
				edgeErr = std::max(edgeErr, std::sqrt(std::max(0., fitResult->CovMatrix(0,0) + 2*time*fitResult->CovMatrix(0,1) + time*time*fitResult->CovMatrix(1,1))));
			fTWEdgeErr[idChild] = edgeErr;
		}
	}

	void Unpacker::calcTimeWalkCorr() {
		for (auto fragId : fFragId) {
			calcTimeWalkCorr(fragId);
		}
	}

	bool Unpacker::fixSSDTimestamps() {
		// The first SSD event is usually the trigger ~1.4 s before the beam, the same trigger as the CAEN
		// boards' first event (timestamp 0); like theirs, it is kept and skipped in the matching (index 0).
		// Some SSD files start with SSD-only triggers from between the spills (no hits; e.g. 2426 s75: 27
		// over the 41 s before the beam); they match nothing.
		bool isJittery = false;
		fSSDMasked.assign(fSSDRawDigits.size(), false);
		if(fSSDRawDigits.empty()) return false;
		// Zero to first event
		const uint64_t firstTime = fSSDRawDigits[0].first;
		fSSDRawDigits[0].first = 0;
		// Check that clock doesn't have a weird jump
		for(size_t index = 1; index < fSSDRawDigits.size(); ++index) {
			fSSDRawDigits[index].first = fSSDRawDigits[index].first - firstTime;
			if(fSSDRawDigits[index].first - fSSDRawDigits[index-1].first >= 0xFFFFFFFF) {
				fSSDRawDigits[index].first = fSSDRawDigits[index].first & 0xFFFFFFFF;
				fSSDMasked[index] = true;
				isJittery = true;
			}
		}
		return isJittery;
	}
	std::vector<artdaq::Fragment::fragment_id_t> Unpacker::fixTRB3Timestamps(std::unordered_map<artdaq::Fragment::fragment_id_t,std::vector<uint64_t> >& timestamps,
									     const std::vector<artdaq::Fragment::fragment_id_t>& boards) {
		// The TRB3 boards record the same triggers, so per trigger the difference of two boards' timestamps changes
		// only slowly (offset + few-ppm drift). A board whose clock steps mid-spill (2598 s91 board 104: right for 546
		// triggers, then from trigger 547 on -2 748 786 050 041 ticks, below zero, so its uint64 times wrap to ~1.8e19, where a double
		// resolves only 2048 ns and the seed fails) is found as a jump of that difference against its sisters; each
		// jump is taken out where it happens, so the board's clock runs on (a board off from the start is put onto
		// the sister's clock). Needs >= 3 boards with data (the reference is the board with
		// the fewest jumps against the others), the same number of triggers, and gaps equal within 200 ns + 10 ppm
		// in >= 90 % of them. Everything in integers: the offsets can be ~1e19.
		std::vector<artdaq::Fragment::fragment_id_t> shifted;
		const int64_t maxStep = 1000000;     // a jump of the per-trigger difference: > 1 ms
		const int64_t maxApart = 1000000000; // a piece on the sister's clock: within 1 s
		std::vector<artdaq::Fragment::fragment_id_t> withData;
		for(auto b : boards) if(timestamps.count(b) && timestamps[b].size() > 2) withData.push_back(b);
		if(withData.size() < 3) return shifted;
		auto diffs = [&](artdaq::Fragment::fragment_id_t b, artdaq::Fragment::fragment_id_t c) {
			std::vector<int64_t> d; // [0] is a marker
			for(size_t i = 1; i < timestamps[b].size(); ++i) d.push_back(int64_t(timestamps[b][i] - timestamps[c][i]));
			return d;
		};
		auto nJumps = [&](const std::vector<int64_t>& d) {
			size_t n = 0;
			for(size_t i = 1; i < d.size(); ++i) if(std::abs(d[i] - d[i-1]) > maxStep) ++n;
			return n;
		};
		auto isOff = [&](const std::vector<int64_t>& d) { return nJumps(d) > 0 || std::abs(d[d.size() / 2]) > maxApart; };
		// reference: fewest sisters it is off from (same trigger count only)
		artdaq::Fragment::fragment_id_t ref = withData[0];
		size_t refOff = SIZE_MAX, refSame = 0;
		for(auto b : withData) {
			size_t nOff = 0, nSame = 0;
			for(auto c : withData)
				if(c != b && timestamps[c].size() == timestamps[b].size()) { ++nSame; if(isOff(diffs(b, c))) ++nOff; }
			if(nSame >= 2 && nOff < refOff) { ref = b; refOff = nOff; refSame = nSame; }
		}
		if(refSame < 2 || 2 * refOff >= refSame) return shifted; // no board most sisters agree with
		const auto& tRef = timestamps[ref];
		for(auto b : withData) {
			if(b == ref) continue;
			auto& t = timestamps[b];
			if(t.size() != tRef.size()) {
				if(std::abs(int64_t(t[1] - tRef[1])) > maxApart)
					printf("TRB3 board %d: clock off board %d's, but %zu vs %zu triggers: not moved\n", b, ref, t.size() - 1, tRef.size() - 1);
				continue;
			}
			auto d = diffs(b, ref);
			if(!isOff(d)) continue;
			// pieces between jumps: [begin, end) in d (d[k] belongs to t[k+1])
			std::vector<std::pair<size_t, size_t> > pieces;
			for(size_t begin = 0; begin < d.size(); ) {
				size_t end = begin + 1;
				while(end < d.size() && std::abs(d[end] - d[end-1]) <= maxStep) ++end;
				pieces.push_back({begin, end});
				begin = end;
			}
			size_t nGaps = 0, nAgree = 0;
			for(size_t i = 2; i < t.size(); ++i) {
				if(std::abs(d[i-1] - d[i-2]) > maxStep) continue; // the jumps themselves
				const int64_t gap = int64_t(t[i] - t[i-1]), gapRef = int64_t(tRef[i] - tRef[i-1]);
				++nGaps;
				if(std::abs(gap - gapRef) <= 200 + std::abs(gapRef) / 100000) ++nAgree;
			}
			if(nAgree < 0.9 * nGaps) {
				printf("TRB3 board %d: %zu clock jumps vs board %d, but gaps agree in only %zu of %zu: not moved\n", b, pieces.size() - 1, ref, nAgree, nGaps);
				continue;
			}
			auto median = [&](size_t begin, size_t end) {
				std::vector<int64_t> v(d.begin() + begin, d.begin() + end);
				std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
				return v[v.size() / 2];
			};
			// each jump measured where it happens (10 triggers on each side), so the board's clock runs on without a
			// break; a median over whole pieces would leave their relative drift (2598 s91: 1280 ticks) at the jump
			size_t nMoved = 0;
			int64_t total = 0; // sum of the jumps so far
			for(size_t ipiece = 1; ipiece < pieces.size(); ++ipiece) {
				auto [begin, end] = pieces[ipiece];
				const size_t prevBegin = pieces[ipiece-1].first;
				const int64_t step = median(begin, std::min(end, begin + 10)) - median(std::max(prevBegin, begin - std::min<size_t>(begin, 10)), begin);
				total += step;
				for(size_t k = begin; k < end; ++k) { t[k+1] -= uint64_t(total); d[k] -= total; }
				printf("TRB3 board %d: clock jumped %lld ticks at trigger %zu (vs board %d), triggers %zu-%zu moved back\n", b, (long long)step, begin + 1, ref, begin + 1, end);
				++nMoved;
			}
			// off from the start (no piece on the sister's clock): onto the sister's clock
			const int64_t rest = median(0, d.size());
			if(std::abs(rest) > maxApart) {
				for(size_t k = 0; k < d.size(); ++k) t[k+1] -= uint64_t(rest);
				printf("TRB3 board %d: clock %lld ticks off board %d's, put onto it\n", b, (long long)rest, ref);
				++nMoved;
			}
			if(nMoved == 0) continue;
			printf("TRB3 board %d: %zu clock jumps vs board %d repaired (gaps agree in %zu of %zu)\n", b, pieces.size() - 1, ref, nAgree, nGaps);
			shifted.push_back(b);
		}
		return shifted;
	}

	bool Unpacker::fixCAENTimestamps() {
		// The V1720 timestamps come from a 31-bit counter with 8 ns ticks, so they wrap every
		// 2^31 * 8 ns = 17.18 s, which can fall inside a spill (e.g. run 2126 subrun 50: every
		// board steps back by 17.147 s at the same trigger). Unwrap each board in file order:
		// a wrap shows up as a step back of 17.18 s minus the gap to the next trigger (gaps are
		// at most ~5.3 s, after the spill), so a step back of more than 10 s is a wrap.
		//
		// Board resets: in some spills (e.g. 2128 s33, 2118 s46, 2126 s10) the boards are reset
		// mid-spill: the header event counter starts again at 1 and the trigger time tag restarts
		// from 0, so every event after a reset is labelled "spill start + time since the reset"
		// (blocks of events seconds off, overlapping each other). Each block after a reset is put
		// back in two steps:
		//  - coarse: the readout PC's clock (fragment metadata) runs through the reset; the block's
		//    median (host time - timestamp) against the clean block's gives the shift to ~1 ms;
		//  - fine: first against a CAEN board without resets (the anchor: the one with most events;
		//    same trigger, ~10 ns agreement, an entry for nearly every trigger): line anchor = p0 + p1 *
		//    CAEN from the clean block, then per block the densest 100 ns window of (anchor - predicted)
		//    within +-3 ms, accepted only if it is clearly better than any other offset (a block of one
		//    or two events can fit anywhere among the anchor's triggers), searched within +-20 ms (the readout
		//    PC stamps fragments when it reads them, so the host-clock placement can be off by more than 1 ms);
		//    if every CAEN board resets, the TRB3 board with most fragments the same way (own clock, line
		//    fitted; skipped when under half the clean block finds a partner, e.g. misfiled TRB3); then blocks
		//    still unplaced against the SSDs (they never reset either): 2 us window within +-3 ms.
		// Blocks that anchor to neither keep the coarse shift. Spills without resets are
		// unchanged. The first timestamp of a spill is always 0 (a marker, skipped in the matching).
		const uint64_t wrap = (uint64_t(1) << 31) * 8;
		const uint64_t maxBackStep = 10000000000ULL; // 10 s in ns
		bool wrapped = false;

		std::vector<int64_t> ssdTimes;
		if(fReadSSDData)
			for(size_t index = 1; index < fSSDRawDigits.size(); ++index)
				ssdTimes.push_back(std::round(fBCOx * fSSDRawDigits[index].first));

		// anchor for the fine step: the CAEN board without resets with most events (times unwrapped); if every CAEN
		// board resets, the TRB3 board with most fragments (own clock, line fitted); blocks still unplaced then go to
		// the SSDs. Chosen here only: the sync's grandfather (determineGrandfather, after this repair) is unchanged.
		auto countResets = [&](artdaq::Fragment::fragment_id_t id) {
			const auto& c = fCAENEventCounter[id];
			size_t n = 0;
			for(size_t index = 2; index < c.size(); ++index)
				if(c[index] < c[index-1] && !(c[index-1] > 0xFFFF00 && c[index] < 0x100)) ++n;
			return n;
		};
		artdaq::Fragment::fragment_id_t anchorId = 0;
		bool haveAnchor = false;
		{
			size_t most = 1;
			for(auto id : fCAENFragIds)
				if(fCAENEventCounter[id].size() == fFragTimestamps[id].size() && countResets(id) == 0 && fFragTimestamps[id].size() > most) {
					most = fFragTimestamps[id].size(); anchorId = id; haveAnchor = true;
				}
		}
		std::vector<int64_t> anchorTimes;
		std::vector<uint32_t> anchorCounters; // the anchor's trigger counters, same order as anchorTimes (counter check of placements)
		if(haveAnchor) {
			const auto& a = fFragTimestamps[anchorId];
			for(size_t index = 1; index < a.size(); ++index) { // index 0: the spill's marker
				anchorTimes.push_back(int64_t(a[index]));
				anchorCounters.push_back(index < fCAENEventCounter[anchorId].size() ? fCAENEventCounter[anchorId][index] : 0);
			}
			uint64_t addW = 0; // unwrap (as below for each block)
			for(size_t k = 1; k < anchorTimes.size(); ++k) {
				if(uint64_t(anchorTimes[k]) + addW + maxBackStep < uint64_t(anchorTimes[k-1])) addW += wrap;
				anchorTimes[k] += int64_t(addW);
			}
			if(!std::is_sorted(anchorTimes.begin(), anchorTimes.end())) { std::sort(anchorTimes.begin(), anchorTimes.end()); anchorCounters.clear(); }
		}
		artdaq::Fragment::fragment_id_t trb3AnchorId = 0;
		std::vector<int64_t> trb3AnchorTimes;
		if(!haveAnchor) {
			size_t most = 0;
			for(auto id : fTRB3FragIds)
				if(fFragTimestamps.count(id) && fFragTimestamps[id].size() > most) { most = fFragTimestamps[id].size(); trb3AnchorId = id; }
			if(fFragTimestamps.count(trb3AnchorId) && fFragTimestamps[trb3AnchorId].size() > 1) {
				const auto& t = fFragTimestamps[trb3AnchorId];
				for(size_t index = 1; index < t.size(); ++index) trb3AnchorTimes.push_back(int64_t(t[index]));
				std::sort(trb3AnchorTimes.begin(), trb3AnchorTimes.end());
			}
		}

		for(auto fragId : fCAENFragIds) {
			auto& ts = fFragTimestamps[fragId];
			const auto& counter = fCAENEventCounter[fragId];
			const auto& host = fCAENHostTime[fragId];

			// blocks: a new block starts where the event counter goes back (board reset); the 24-bit
			// counter's own wrap (0xFFFFFF -> 0) is not a reset
			std::vector<size_t> blockStart = {1};
			if(counter.size() == ts.size())
				for(size_t index = 2; index < ts.size(); ++index) {
					bool counterWrap = counter[index-1] > 0xFFFF00 && counter[index] < 0x100;
					if(counter[index] < counter[index-1] && !counterWrap) blockStart.push_back(index);
				}
			blockStart.push_back(ts.size());
			const size_t N_blocks = blockStart.size() - 1;

			// unwrap each block on its own
			for(size_t iblock = 0; iblock < N_blocks; ++iblock) {
				uint64_t add = 0;
				for(size_t index = blockStart[iblock] + 1; index < blockStart[iblock+1]; ++index) {
					if(ts[index] + add + maxBackStep < ts[index-1]) {
						add += wrap;
						wrapped = true;
					}
					ts[index] += add;
				}
			}
			if(N_blocks < 2) continue;

			// reference block for the fine step (the one block fitted to the anchor; all others are placed on its
			// line): the blocks of >= 3 events in order (a line needs 3), block 0 (the clean block before the first
			// reset) first; the first whose anchor fit holds is used, else the first candidate for the SSDs. Not the
			// longest: a big block is easy to place on a small reference's line, a small block on a big one is not
			// (2126 s50 board 4: block 0 of 9 events unplaced with the 346-event block as reference; 2533 s7 board 4
			// with its last block, 42 203 events, as reference: half the SSD-placed blocks 2.69 ms off the anchor-placed
			// ones). Before: block 0 only, none if it held < 3 events (2126 s50 board 5: 2, 11, 337 -> block 1). The frame stays block 0's: the coarse step uses its host-clock baseline, and a
			// block placed before 0 moves the board up.
			auto blockSize = [&](size_t iblock) { return blockStart[iblock+1] - blockStart[iblock]; };
			std::vector<size_t> refCandidates;
			for(size_t iblock = 0; iblock < N_blocks; ++iblock)
				if(blockSize(iblock) >= 3) refCandidates.push_back(iblock);
			if(host.size() != ts.size() || refCandidates.empty()) {
				std::cout << "CAEN board " << fragId << ": " << N_blocks - 1 << " board resets, not repaired (no host times or no clean block)" << std::endl;
				fSyncQuality.board(fragId).nResets = N_blocks - 1;
				fSyncQuality.board(fragId).nUnpinned = N_blocks - 1;
				fSyncQuality.flags |= emph::dq::SyncQuality::kCAENReset | emph::dq::SyncQuality::kCAENResetUnpinned;
				fSuspectSpans[fragId].push_back({std::numeric_limits<int64_t>::min(), std::numeric_limits<int64_t>::max(), emph::dq::EventSync::kCAENUnpinned}); // the whole spill
				continue;
			}

			// coarse: readout PC clock
			auto medianHostOffset = [&](size_t first, size_t last) {
				std::vector<int64_t> dt;
				for(size_t index = first; index < last; ++index)
					dt.push_back(int64_t(host[index]) - int64_t(ts[index]));
				std::nth_element(dt.begin(), dt.begin() + dt.size()/2, dt.end());
				return dt[dt.size()/2];
			};
			const int64_t baseline = medianHostOffset(blockStart[0], blockStart[1]);
			for(size_t iblock = 1; iblock < N_blocks; ++iblock) {
				int64_t shift = medianHostOffset(blockStart[iblock], blockStart[iblock+1]) - baseline;
				for(size_t index = blockStart[iblock]; index < blockStart[iblock+1]; ++index)
					ts[index] = uint64_t(int64_t(ts[index]) + shift);
			}

			// fine: first the anchor CAEN board, then the SSDs; line ref = p0 + p1 * CAEN from the clean block
			size_t N_fine = 0, N_matched = 0, N_fineAnchor = 0, N_whole = 0;
			size_t refBlock = refCandidates[0];
			std::vector<bool> isPinned(N_blocks, false); // block placed by the anchor or the SSDs (the reference block counts as placed)
			bool fitHeld = false; // the reference's line fit against the dense anchor held
			double denseP0 = 0, denseP1 = 1; // that line (anchor time = p0 + p1 * board time)
			std::vector<char> placedBy(N_blocks, '-'); // log only: H whole-spill histogram, A anchor window, S SSDs
			std::vector<std::string> placedNote(N_blocks); // log only: SSD step best / runner-up window counts
			std::string refFit; // log only: reference events matched to the dense anchor at 300 ns
			// a block placed against the CAEN anchor must also agree on the trigger counters (independent of time): its
			// events within win of an anchor trigger hit distinct triggers, >= 2 of them, all with the same (anchor counter
			// - board counter) step. Without it, blocks of 2-4 events with one stuck timestamp were placed on two anchor
			// triggers 50-80 ns apart (9 reset spills: all 41 anchor-window placements failed the counter check)
			auto countersAgree = [&](size_t iblock, const std::vector<int64_t>& ref, double a0, double a1, double win) {
				if(&ref != &anchorTimes || anchorCounters.size() != anchorTimes.size()) return true; // TRB3 / SSDs: no counters
				std::vector<size_t> hit;
				int64_t step = 0;
				for(size_t index = blockStart[iblock]; index < blockStart[iblock+1]; ++index) {
					const double t = a0 + a1 * double(int64_t(ts[index]));
					size_t above = std::lower_bound(ref.begin(), ref.end(), t) - ref.begin();
					above = std::min(std::max(above, size_t(1)), ref.size() - 1);
					const size_t n = (std::abs(ref[above-1] - t) < std::abs(ref[above] - t)) ? above - 1 : above;
					if(std::abs(ref[n] - t) > win || index >= counter.size()) continue;
					if(std::find(hit.begin(), hit.end(), n) != hit.end()) return false;
					const int64_t d = (int64_t(anchorCounters[n]) - int64_t(counter[index])) & 0xFFFFFF;
					if(!hit.empty() && d != step) return false;
					step = d;
					hit.push_back(n);
				}
				return hit.size() >= 2;
			};
			auto pinBlocks = [&](const std::vector<int64_t>& ref, double window, bool needUnique, double search) {
				size_t pinned = 0;
				fitHeld = false;
				if(ref.size() < 20) return pinned;
				std::vector<int64_t> clean(ts.begin() + blockStart[refBlock], ts.begin() + blockStart[refBlock+1]);
				std::vector<int64_t> cleanCalibrate(clean.begin(), clean.begin() + std::min<size_t>(clean.size(), 400));
				std::vector<int64_t> dt = calcDifferences<int64_t>(ref, cleanCalibrate);
				auto [N_occur, timeOffset] = findOffset(dt, 2500);
				if(needUnique) {
					// a reference against a dense anchor needs >= 10 events and one clear offset: the densest window of all
					// (anchor - reference) pairs must hold twice any window more than 2 windows away (a short block lines up
					// with some anchor triggers anywhere). Window 300 ns against a CAEN anchor (same clock); 5 us against a
					// TRB3 anchor, whose few-ppm drift smears the pairs of a long block over us (2128 s33 board 0: 97 / 68 at 300 ns)
					const int64_t peakWindow = (&ref == &anchorTimes) ? 300 : 5000;
					if(clean.size() < 10) { refFit = "< 10 events"; return pinned; }
					std::vector<int64_t> sorted(dt.begin(), dt.end());
					std::sort(sorted.begin(), sorted.end());
					size_t best = 0, bestStart = 0, second = 0;
					for(size_t k = 0, j = 0; k < sorted.size(); ++k) {
						if(j < k) j = k;
						while(j < sorted.size() && sorted[j] - sorted[k] <= peakWindow) ++j;
						if(j - k > best) { best = j - k; bestStart = k; }
					}
					for(size_t k = 0, j = 0; k < sorted.size(); ++k) {
						if(j < k) j = k;
						while(j < sorted.size() && sorted[j] - sorted[k] <= peakWindow) ++j;
						if(std::llabs(sorted[k] - sorted[bestStart]) > 2 * peakWindow) second = std::max(second, j - k);
					}
					refFit = "peak " + std::to_string(best) + "/" + std::to_string(second);
					if(second * 2 > best) return pinned;
				}
				double p0 = timeOffset, p1 = 1;
				const bool unitSlope = needUnique && &ref == &anchorTimes;
				for(double matchWindow : {5e3, 1e3, 300.0}) {
					std::vector<double> fitCAEN, fitRef;
					for(auto time : clean) {
						double predicted = p0 + p1 * time;
						size_t above = std::lower_bound(ref.begin(), ref.end(), predicted) - ref.begin();
						above = std::min(std::max(above, size_t(1)), ref.size() - 1);
						size_t nearest = (std::abs(ref[above-1] - predicted) < std::abs(ref[above] - predicted)) ? above - 1 : above;
						if(std::abs(ref[nearest] - predicted) < matchWindow) {
							fitCAEN.push_back(time);
							fitRef.push_back(ref[nearest]);
						}
					}
					// against a CAEN anchor (same clock: 0.000 ppm in every seed) only the offset is fitted; a free slope
					// from a short reference (2126 s50 board 4: 9 events over a few ms) is unconstrained and misplaces
					// every block seconds away
					if(unitSlope && !fitCAEN.empty()) {
						double sum = 0;
						for(size_t k = 0; k < fitCAEN.size(); ++k) sum += fitRef[k] - fitCAEN[k];
						p0 = sum / fitCAEN.size(); p1 = 1;
					}
					else if(fitCAEN.size() > 2) fitLine(fitCAEN, fitRef, p0, p1);
					// a dense anchor (CAEN, TRB3) must hold a partner for at least half the clean block's events
					if(needUnique && matchWindow == 300.0) {
						std::vector<double> absRes;
						for(size_t k = 0; k < fitCAEN.size(); ++k) absRes.push_back(std::abs(fitRef[k] - (p0 + p1 * fitCAEN[k])));
						std::sort(absRes.begin(), absRes.end());
						auto q = [&](double f) { return absRes.empty() ? 0. : absRes[std::min(absRes.size() - 1, size_t(f * absRes.size()))]; };
						char buf[128];
						snprintf(buf, sizeof buf, ", matched %zu/%zu, |residual| 50%% %.0f 90%% %.0f 99%% %.0f max %.0f ns", fitCAEN.size(), clean.size(), q(0.5), q(0.9), q(0.99), absRes.empty() ? 0. : absRes.back());
						refFit += buf;
					}
					if(needUnique && matchWindow == 300.0 && fitCAEN.size() * 2 < clean.size()) return pinned;
				}
				fitHeld = true;
				if(needUnique) { denseP0 = p0; denseP1 = p1; }
				// whole-spill histogram (dense anchors): blocks of >= 4 events, their first 20 events against every anchor
				// entry; the best bin must hold >= 4 and twice the next best (smaller blocks: the windowed search below)
				if(needUnique)
					for(size_t iblock = 0; iblock < N_blocks; ++iblock) {
						size_t N_block = blockStart[iblock+1] - blockStart[iblock];
						if(isPinned[iblock] || N_block < 4) continue;
						std::vector<double> diffs;
						for(size_t index = blockStart[iblock]; index < blockStart[iblock] + std::min<size_t>(N_block, 20); ++index) {
							double predicted = p0 + p1 * ts[index];
							for(auto r : ref) diffs.push_back(r - predicted);
						}
						std::sort(diffs.begin(), diffs.end());
						size_t bestCount = 0, bestStart = 0;
						for(size_t k = 0, j = 0; k < diffs.size(); ++k) {
							if(j < k) j = k;
							while(j < diffs.size() && diffs[j] - diffs[k] <= window) ++j;
							if(j - k > bestCount) { bestCount = j - k; bestStart = k; }
						}
						if(bestCount < 4) continue;
						size_t second = 0;
						for(size_t k = 0, j = 0; k < diffs.size(); ++k) {
							if(j < k) j = k;
							while(j < diffs.size() && diffs[j] - diffs[k] <= window) ++j;
							if(std::abs(diffs[k] - diffs[bestStart]) > 2 * window) second = std::max(second, j - k);
						}
						if(second * 2 > bestCount) continue;
						double shift = 0;
						for(size_t k = bestStart; k < bestStart + bestCount; ++k) shift += diffs[k];
						shift /= bestCount;
						for(size_t index = blockStart[iblock]; index < blockStart[iblock+1]; ++index)
							ts[index] = uint64_t(int64_t(ts[index]) + std::llround(shift / p1));
						if(!countersAgree(iblock, ref, p0, p1, window)) {
							for(size_t index = blockStart[iblock]; index < blockStart[iblock+1]; ++index)
								ts[index] = uint64_t(int64_t(ts[index]) - std::llround(shift / p1));
							placedNote[iblock] = "hist counters disagree";
							continue;
						}
						++pinned;
						++N_whole;
						N_matched += bestCount;
						isPinned[iblock] = true;
						placedBy[iblock] = 'H';
					}
				for(size_t iblock = 0; iblock < N_blocks; ++iblock) {
					if(isPinned[iblock]) continue;
					// ref - predicted within +-search (the host-clock placement), densest window
					std::vector<double> diffs;
					for(size_t index = blockStart[iblock]; index < blockStart[iblock+1]; ++index) {
						double predicted = p0 + p1 * ts[index];
						auto first = std::lower_bound(ref.begin(), ref.end(), predicted - search);
						auto last = std::upper_bound(ref.begin(), ref.end(), predicted + search);
						for(auto it = first; it != last; ++it) diffs.push_back(*it - predicted);
					}
					if(diffs.empty()) continue;
					std::sort(diffs.begin(), diffs.end());
					size_t bestCount = 0, bestStart = 0;
					for(size_t k = 0, j = 0; k < diffs.size(); ++k) {
						if(j < k) j = k;
						while(j < diffs.size() && diffs[j] - diffs[k] <= window) ++j;
						if(j - k > bestCount) { bestCount = j - k; bestStart = k; }
					}
					size_t N_block = blockStart[iblock+1] - blockStart[iblock];
					// the best window must hold at least two events (and 3 of blocks of >= 3) and beat every window more
					// than 2 windows away by 2x, for the anchors and the SSDs alike: a block of one or two events lines up
					// with some SSD trigger anywhere within +-3 ms (before: the SSD step took the densest window unchecked)
					size_t second = 0;
					for(size_t k = 0, j = 0; k < diffs.size(); ++k) {
						if(j < k) j = k;
						while(j < diffs.size() && diffs[j] - diffs[k] <= window) ++j;
						if(std::abs(diffs[k] - diffs[bestStart]) > 2 * window) second = std::max(second, j - k);
					}
					if(!needUnique) placedNote[iblock] += (placedNote[iblock].empty() ? "" : ", ") + std::string("ssd ") + std::to_string(bestCount) + "/" + std::to_string(second);
					// against a TRB3 anchor (no trigger counter to check) a block needs 3 matched events
					if(bestCount < std::max<size_t>((needUnique && &ref != &anchorTimes) ? 3 : 2, std::min<size_t>(3, N_block))) continue;
					if(second * 2 > bestCount) continue;
					double fine = 0;
					for(size_t k = bestStart; k < bestStart + bestCount; ++k) fine += diffs[k];
					fine /= bestCount;
					for(size_t index = blockStart[iblock]; index < blockStart[iblock+1]; ++index)
						ts[index] = uint64_t(int64_t(ts[index]) + std::llround(fine / p1));
					if(needUnique && !countersAgree(iblock, ref, p0, p1, window)) {
						for(size_t index = blockStart[iblock]; index < blockStart[iblock+1]; ++index)
							ts[index] = uint64_t(int64_t(ts[index]) - std::llround(fine / p1));
						placedNote[iblock] += (placedNote[iblock].empty() ? "" : ", ") + std::string("anchor counters disagree");
						continue;
					}
					++pinned;
					N_matched += bestCount;
					isPinned[iblock] = true;
					placedBy[iblock] = needUnique ? 'A' : 'S';
				}
				return pinned;
			};
			// order (user): a CAEN board without resets; if every CAEN board resets, the TRB3; then the SSDs for blocks still unplaced
			// a failed anchor fit changes no times: the next candidate is tried; none holds -> the first, for the SSDs
			size_t N_fineTRB3 = 0;
			const bool caenAnchor = haveAnchor && anchorId != fragId;
			const auto& denseAnchor = caenAnchor ? anchorTimes : trb3AnchorTimes;
			for(size_t candidate : refCandidates) {
				refBlock = candidate;
				std::fill(isPinned.begin(), isPinned.end(), false);
				std::fill(placedBy.begin(), placedBy.end(), '-');
				isPinned[refBlock] = true;
				// window: CAEN anchor 16 ns (same clock; reference residuals of 104 691 pairs: 99.99 % within 16 ns, 92 % within
				// 12, 72 % within 8: whole 8 ns ticks); TRB3 anchor 100 ns (own clock; its line is fitted on the reference and
				// drifts away from it: at 24 ns 2128 s33 lost its 336-event block from the histogram); there >= 3 matched
				// events instead of a counter check
				size_t N_dense = pinBlocks(denseAnchor, caenAnchor ? 16 : 100, true, 20e6);
				(caenAnchor ? N_fineAnchor : N_fineTRB3) = N_dense;
				if(fitHeld) break;
			}
			if(!fitHeld) {
				refBlock = refCandidates[0];
				std::fill(isPinned.begin(), isPinned.end(), false);
				isPinned[refBlock] = true;
			}
			const bool denseHeld = fitHeld;

			// neighbour bounds (dense anchor, blocks still unplaced): a block lies after the last event of the nearest
			// placed block before it and before the first event of the nearest placed block after it, on anchor
			// triggers no placed block of this board uses. Each free trigger in that gap is tried for the block's
			// first event; placed only if exactly one shift puts every event on a free trigger within a tight window
			// (CAEN anchor, same clock: 16 ns = 2 ticks; TRB3: 100 ns), so a one-event block only when one free
			// trigger is left. Repeated until nothing more is placed (each placement narrows its neighbours' gaps).
			size_t N_neighbour = 0;
			if(denseHeld && denseAnchor.size() >= 20) {
				const double tight = caenAnchor ? 16.0 : 100.0;
				auto toAnchor = [&](size_t index) { return denseP0 + denseP1 * double(int64_t(ts[index])); };
				auto nearestAnchor = [&](double t) {
					size_t above = std::lower_bound(denseAnchor.begin(), denseAnchor.end(), t) - denseAnchor.begin();
					above = std::min(std::max(above, size_t(1)), denseAnchor.size() - 1);
					return (std::abs(denseAnchor[above-1] - t) < std::abs(denseAnchor[above] - t)) ? above - 1 : above;
				};
				std::vector<bool> used(denseAnchor.size(), false);
				for(size_t iblock = 0; iblock < N_blocks; ++iblock)
					if(isPinned[iblock])
						for(size_t index = blockStart[iblock]; index < blockStart[iblock+1]; ++index) {
							size_t n = nearestAnchor(toAnchor(index));
							if(std::abs(denseAnchor[n] - toAnchor(index)) < tight) used[n] = true;
						}
				for(bool progress = true; progress; ) {
					progress = false;
					for(size_t iblock = 0; iblock < N_blocks; ++iblock) {
						if(isPinned[iblock]) continue;
						const size_t first = blockStart[iblock], N_block = blockStart[iblock+1] - first;
						if(!caenAnchor && N_block < 3) continue; // TRB3 anchor: no trigger counter to check a 1-2 event block
						double lo = -std::numeric_limits<double>::infinity(), hi = std::numeric_limits<double>::infinity();
						for(size_t k = iblock; k-- > 0; ) if(isPinned[k]) { lo = toAnchor(blockStart[k+1] - 1) + tight; break; }
						for(size_t k = iblock + 1; k < N_blocks; ++k) if(isPinned[k]) { hi = toAnchor(blockStart[k]) - tight; break; }
						const double pred0 = toAnchor(first), span = toAnchor(first + N_block - 1) - pred0;
						const double from = std::max(lo, pred0 - 20e6), to = std::min(hi, pred0 + 20e6) - span;
						if(to < from) {
							auto us = [](double x) { return std::isinf(x) ? std::string(x < 0 ? "-inf" : "inf") : std::to_string(std::llround(x / 1e3)); };
							placedNote[iblock] = "nb skip lo " + us(lo - pred0) + " hi " + us(hi - pred0) + " span " + us(span) + " us";
							continue;
						}
						size_t N_free = 0, N_full = 0;
						double fullShift = 0;
						for(auto it = std::lower_bound(denseAnchor.begin(), denseAnchor.end(), from); it != denseAnchor.end() && *it <= to; ++it) {
							if(used[it - denseAnchor.begin()]) continue;
							++N_free;
							const double shift = *it - pred0;
							bool all = true;
							for(size_t index = first + 1; index < first + N_block && all; ++index) {
								const double t = toAnchor(index) + shift;
								const size_t n = nearestAnchor(t);
								if(used[n] || std::abs(denseAnchor[n] - t) > tight) all = false;
							}
							if(all) { ++N_full; fullShift = shift; }
						}
						placedNote[iblock] = "nb " + std::to_string(N_full) + "/" + std::to_string(N_free);
						if(N_full != 1) continue;
						for(size_t index = first; index < first + N_block; ++index)
							ts[index] = uint64_t(int64_t(ts[index]) + std::llround(fullShift / denseP1));
						if(N_block >= 2 && !countersAgree(iblock, denseAnchor, denseP0, denseP1, tight)) {
							for(size_t index = first; index < first + N_block; ++index)
								ts[index] = uint64_t(int64_t(ts[index]) - std::llround(fullShift / denseP1));
							placedNote[iblock] += ", counters disagree";
							continue;
						}
						for(size_t index = first; index < first + N_block; ++index) used[nearestAnchor(toAnchor(index))] = true;
						isPinned[iblock] = true;
						placedBy[iblock] = 'N';
						N_matched += N_block;
						++N_neighbour;
						progress = true;
					}
				}
			}
			N_fine = N_fineAnchor + N_fineTRB3 + N_neighbour + pinBlocks(ssdTimes, 2000, false, 3e6);
			{
				std::string sizes;
				for(size_t iblock = 0; iblock < N_blocks; ++iblock) sizes += (iblock ? " " : "") + std::to_string(blockSize(iblock)) + (iblock == refBlock ? "(ref " + refFit + ")" : "(" + std::string(1, placedBy[iblock]) + (placedNote[iblock].empty() ? "" : " " + placedNote[iblock]) + ")");
				std::cout << "CAEN board " << fragId << ": reference = block " << refBlock << (denseHeld ? "" : " (no anchor fit held)")
				          << ", block sizes " << sizes << std::endl;
			}
			if(refBlock != 0) {
				// block 0 placed against the reference may land before 0 (times are unsigned): move the board up
				int64_t minTime = 0;
				for(size_t index = 1; index < ts.size(); ++index) minTime = std::min(minTime, int64_t(ts[index]));
				if(minTime < 0)
					for(size_t index = 1; index < ts.size(); ++index) ts[index] = uint64_t(int64_t(ts[index]) - minTime);
				if(minTime < 0) std::cout << "CAEN board " << fragId << ": moved up " << minTime * -1 << " ns (block 0 placed before 0)" << std::endl;
			}

			// suspect spans for the events' sync record: the gap at each reset (the board lost triggers
			// there), and every block placed by the readout PC clock only (+-1 ms)
			const int64_t coarseUncertainty = 1000000; // 1 ms in ns
			auto blockRange = [&](size_t iblock) {
				auto first = ts.begin() + blockStart[iblock], last = ts.begin() + blockStart[iblock+1];
				return std::make_pair(int64_t(*std::min_element(first, last)), int64_t(*std::max_element(first, last)));
			};
			for(size_t iblock = 1; iblock < N_blocks; ++iblock) {
				auto [previousMin, previousMax] = blockRange(iblock - 1);
				auto [blockMin, blockMax] = blockRange(iblock);
				fSuspectSpans[fragId].push_back({std::min(previousMax, blockMin), std::max(previousMax, blockMin), emph::dq::EventSync::kCAENResetGap});
				if(!isPinned[iblock])
					fSuspectSpans[fragId].push_back({blockMin - coarseUncertainty, blockMax + coarseUncertainty, emph::dq::EventSync::kCAENUnpinned});
			}
			if(!isPinned[0]) {
				auto [blockMin, blockMax] = blockRange(0);
				fSuspectSpans[fragId].push_back({blockMin - coarseUncertainty, blockMax + coarseUncertainty, emph::dq::EventSync::kCAENUnpinned});
			}
			std::cout << "CAEN board " << fragId << ": " << N_blocks - 1 << " board resets repaired (host clock), "
			          << N_fine << " blocks fixed (" << N_fineAnchor << " to CAEN board " << (haveAnchor && anchorId != fragId ? std::to_string(anchorId) : std::string("-"))
			          << ", " << N_fineTRB3 << " to TRB3 board " << (trb3AnchorTimes.empty() ? std::string("-") : std::to_string(trb3AnchorId))
			          << ", " << N_neighbour << " by neighbour bounds, " << N_fine - N_fineAnchor - N_fineTRB3 - N_neighbour << " to the SSDs; " << N_whole << " by the whole-spill histogram; " << N_matched << " events)" << std::endl;
			fSyncQuality.board(fragId).nResets = N_blocks - 1;
			fSyncQuality.board(fragId).nUnpinned = N_blocks - 1 - N_fine;
			fSyncQuality.flags |= emph::dq::SyncQuality::kCAENReset;
			if(N_fine < N_blocks - 1) fSyncQuality.flags |= emph::dq::SyncQuality::kCAENResetUnpinned;
		}
		return wrapped;
	}
	bool Unpacker::determineGrandfather() {
		// determine grandfather clock
		fragIdGrandfather = fFragId[0];
		auto samplesGrandfather = fFragTimestamps[fragIdGrandfather].size();
		for(auto fragId : fFragId) {
			if(fFragTimestamps[fragId].size() > samplesGrandfather) {
				fragIdGrandfather = fragId;
				samplesGrandfather = fFragTimestamps[fragId].size();
			}
		}
// No need to check SSDs (usually less than the others)
//		if(fSSDRawDigits.size() > samplesGrandfather) {
//			fragIdGrandfather = 773;
//			samplesGrandfather = fSSDRawDigits.size();
//		}
		return true;
	}

	bool Unpacker::seedTimeSync() {
		const uint32_t ssdId = 773; // SSDs' entry in the sync status
		// Initial TWCorr0/TWCorr1 for every clock from the gaps between consecutive triggers
		// (seedSync in TimeSync.h), so the first matching pass starts with the right offset and drift.
		// The grandfather from determineGrandfather() is kept if the SSDs seed against it; if they
		// don't (e.g. its data belong to another spill, or are scrambled), the next board by number
		// of events is tried. Without SSD data a board must seed at least half of the others.
		// Boards that don't seed keep the identity start (TWCorr0 = 0, TWCorr1 = 1).
		auto boardTimes = [&](artdaq::Fragment::fragment_id_t fragId) {
			// first timestamp of a spill is a marker
			return std::vector<uint64_t>(fFragTimestamps[fragId].begin() + std::min<size_t>(1, fFragTimestamps[fragId].size()), fFragTimestamps[fragId].end());
		};
		std::vector<double> ssdTimes;
		if(fReadSSDData)
			for(size_t index = 1; index < fSSDRawDigits.size(); ++index)
				ssdTimes.push_back(fBCOx * fSSDRawDigits[index].first);

		auto isGood = [&](uint64_t N_matched, size_t N_child) {
			return N_matched > 0 && N_matched >= fSeedMinMatchFraction * N_child;
		};
		auto report = [&](const std::string& childName, artdaq::Fragment::fragment_id_t grandId, uint64_t N_matched, double timeOffset, double scale, size_t N_child) {
			if(N_matched == 0)
				printf("Seed %s vs board %d: failed\n", childName.c_str(), grandId);
			else
				printf("Seed %s vs board %d: drift %.3f ppm, offset %.0f ns, matched %lu of %zu%s\n", childName.c_str(), grandId,
				       (scale - 1) * 1e6, timeOffset, (unsigned long)N_matched, N_child, isGood(N_matched, N_child) ? "" : ": too few matched, not used");
		};
		// seed from the trigger gaps; if that finds no usable line, the whole-stream histogram (globalSync) as fallback
		auto seed = [&](const std::string& childName, auto grand, auto child) -> std::tuple<uint64_t, double, double> {
			auto result = seedSync(grand, child);
			if(!fGlobalSyncFallback || isGood(std::get<0>(result), child.size())) return result;
			GlobalSyncInfo info;
			auto global = globalSync(grand, child, info);
			printf("Global sync %s (seed fallback): drift %.3f ppm, offset %.0f ns, matched %lu of %zu | peak %.0f, background %.1f, significance %.1f\n",
			       childName.c_str(), (std::get<2>(global) - 1) * 1e6, std::get<1>(global), (unsigned long)std::get<0>(global), child.size(),
			       info.peak, info.background, info.significance);
			return isGood(std::get<0>(global), child.size()) ? global : result;
		};

		// candidates: most events first; ties keep fFragId order, so the first is determineGrandfather's choice
		std::vector<artdaq::Fragment::fragment_id_t> candidates(fFragId);
		std::stable_sort(candidates.begin(), candidates.end(), [&](auto a, auto b) { return fFragTimestamps[a].size() > fFragTimestamps[b].size(); });

		bool found = false;
		double ssdOffset = 0, ssdScale = 1;
		for(auto candidate : candidates) {
			auto grandTimes = boardTimes(candidate);
			if(!ssdTimes.empty()) {
				auto [N_matched, timeOffset, scale] = seed("SSD vs board " + std::to_string(candidate), std::vector<double>(grandTimes.begin(), grandTimes.end()), ssdTimes);
				report("SSD", candidate, N_matched, timeOffset, scale, ssdTimes.size());
				if(!isGood(N_matched, ssdTimes.size())) continue;
				ssdOffset = timeOffset;
				ssdScale = scale;
			} else {
				size_t N_good = 0, N_other = 0;
				for(auto fragId : fFragId) {
					if(fragId == candidate) continue;
					++N_other;
					auto childTimes = boardTimes(fragId);
					auto [N_matched, timeOffset, scale] = seed("board " + std::to_string(fragId) + " vs candidate " + std::to_string(candidate), grandTimes, childTimes);
					if(isGood(N_matched, childTimes.size())) ++N_good;
				}
				if(2 * N_good < N_other) {
					printf("Seed: board %d seeds only %zu of %zu boards\n", candidate, N_good, N_other);
					continue;
				}
			}
			if(candidate != fragIdGrandfather) {
				std::cout << "Seed: grandfather board " << fragIdGrandfather << " replaced by board " << candidate << std::endl;
				fSyncQuality.flags |= emph::dq::SyncQuality::kGrandfatherReplaced;
			}
			fragIdGrandfather = candidate;
			found = true;
			break;
		}
		// Misnumbered SSD files (DAQ; e.g. low-rate runs 1013-1024: one spill over several SSD files, or one file
		// for the whole run): this subrun's SSD events seed against no board, or there are none. With SSDFromRun
		// the run's SSD files (every Run<run>_<k>.dat next to this subrun's) are read as one stream (the SSD clock
		// counts on through the run), cut at beam gaps (>= 1 s, or a step back), and each piece is seeded against
		// the board. The best piece that seeds, with the SSD events from 2 s before it (the pre-beam trigger) to
		// 1 s after it, replaces this subrun's SSD events, which are then seeded as usual. Timestamps are read
		// first; only the chosen events keep their hits.
		// No CAEN data in this spill but a spill of TRB3 data (2159 s13, 2160 s27, 2163 s50: the subrun before is near-empty):
		// after a beamless spill the DAQ files the next spill's TRB3 data here, and the next subrun takes them
		// (kTRB3FromNeighbour). Checked here: this file's TRB3 board with most triggers is seeded against the next
		// file's CAEN. If it seeds, the TRB3 data are the next spill's (kTRB3ToNeighbour): no SSD from run (it would
		// take the next subrun's own SSD file and build that spill a second time), no events. If it doesn't, or there
		// is no next file, nothing is assumed. "No CAEN data": fewer CAEN triggers than 1 % of the TRB3's.
		size_t nCAEN = 0, nTRB3 = 0;
		artdaq::Fragment::fragment_id_t trb3Most = 0;
		for(auto fragId : fCAENFragIds) nCAEN = std::max(nCAEN, boardTimes(fragId).size());
		for(auto fragId : fTRB3FragIds) if(boardTimes(fragId).size() > nTRB3) { nTRB3 = boardTimes(fragId).size(); trb3Most = fragId; }
		bool isTRB3ToNeighbour = false;
		if(fReadCAENData && fReadTRB3Data && nTRB3 > 0 && 100 * nCAEN < nTRB3) {
			auto nextCAEN = readNextCAENTimes();
			if(nextCAEN.size() > 1) {
				auto trb3Times = boardTimes(trb3Most);
				auto [N_matched, timeOffset, scale] = seed("TRB3 board " + std::to_string(trb3Most) + " vs the next file's CAEN", nextCAEN, trb3Times);
				isTRB3ToNeighbour = isGood(N_matched, trb3Times.size());
				printf("No CAEN data: %zu CAEN vs %zu TRB3 triggers; TRB3 board %d vs the next file's CAEN (%zu triggers): matched %lu of %zu%s\n", nCAEN, nTRB3, trb3Most,
				       nextCAEN.size(), (unsigned long)N_matched, trb3Times.size(), isTRB3ToNeighbour ? ": the TRB3 data are the next spill's, no events written here" : ": not the next spill's, kept");
			} else
				printf("No CAEN data: %zu CAEN vs %zu TRB3 triggers; no next file to check against, kept\n", nCAEN, nTRB3);
		}
		if(isTRB3ToNeighbour) {
			fSyncQuality.flags |= emph::dq::SyncQuality::kTRB3ToNeighbour;
			for(auto fragId : fTRB3FragIds) fSyncQuality.board(fragId).fileOffsetTo = +1;
		}
		if(fReadSSDData && fSSDFromRun && !isTRB3ToNeighbour && (ssdTimes.empty() || !found)) {
			auto files = runSSDFiles();
			struct RunEvent { uint64_t time; size_t file; size_t index; };
			std::vector<RunEvent> runEvents;
			for(size_t ifile = 0; ifile < files.size(); ++ifile) {
				std::vector<std::pair<uint64_t, std::vector<emph::rawdata::SSDRawDigit> > > events;
				if(!readSSDFile(files[ifile].second, events)) continue;
				for(size_t index = 0; index < events.size(); ++index) // the reader already skips the file's own marker
					runEvents.push_back({events[index].first, ifile, index});
			}
			printf("SSD from run: %zu SSD files of run %d, %zu events\n", files.size(), fRun, runEvents.size());
			const double beamGap = 1e9 / fBCOx; // ticks
			// High BCO glitches: in late files of runs 1014 and 1022 some events seen only by FER1-3 carry a High BCO
			// one off from FER0's, i.e. exactly 2^32 ticks (644.2 s) late or early (Run1022_37.dat: 11 events). Cutting
			// at them would split a spill; an event whose step from the previous one is +-2^32 plus less than a beam gap
			// is put back here (fixSSDTimestamps masks the same events in the chosen piece: kMaskedSSDTime).
			const int64_t highBCOStep = int64_t(1) << 32;
			size_t nUnwrapped = 0;
			for(size_t i = 1; i < runEvents.size(); ++i) {
				const int64_t step = int64_t(runEvents[i].time - runEvents[i-1].time);
				for(int64_t w : {highBCOStep, -highBCOStep})
					if(step - w >= 0 && step - w < beamGap) { runEvents[i].time = uint64_t(int64_t(runEvents[i].time) - w); ++nUnwrapped; break; }
			}
			if(nUnwrapped > 0) printf("SSD from run: %zu events with a High BCO step of +-2^32 ticks put back\n", nUnwrapped);
			std::vector<std::pair<size_t, size_t> > pieces; // [begin, end) in runEvents
			for(size_t begin = 0; begin < runEvents.size(); ) {
				size_t end = begin + 1;
				while(end < runEvents.size() && runEvents[end].time >= runEvents[end-1].time && runEvents[end].time - runEvents[end-1].time < beamGap) ++end;
				pieces.push_back({begin, end});
				begin = end;
			}
			std::vector<artdaq::Fragment::fragment_id_t> boards = found ? std::vector<artdaq::Fragment::fragment_id_t>{fragIdGrandfather} : candidates;
			for(auto candidate : boards) {
				auto grand = boardTimes(candidate);
				std::vector<double> grandTimes(grand.begin(), grand.end());
				size_t best = pieces.size();
				uint64_t bestMatched = 0;
				for(size_t ipiece = 0; ipiece < pieces.size(); ++ipiece) {
					auto [begin, end] = pieces[ipiece];
					if(end - begin < 18) continue; // seedSync needs more than a 16-gap window
					std::vector<double> piece;
					for(size_t i = begin; i < end; ++i) piece.push_back(fBCOx * (runEvents[i].time - runEvents[begin].time));
					auto [N_matched, timeOffset, scale] = seedSync(grandTimes, piece);
					if(fVerbosity > 0) printf("SSD from run: piece %zu (SSD file %d, %zu events) vs board %d: matched %lu\n", ipiece, files[runEvents[begin].file].first, piece.size(), candidate, (unsigned long)N_matched);
					if(isGood(N_matched, piece.size()) && N_matched > bestMatched) { best = ipiece; bestMatched = N_matched; }
				}
				if(best == pieces.size()) {
					printf("SSD from run: no piece of the run's SSD stream seeds against board %d\n", candidate);
					continue;
				}
				// the chosen piece, widened to 2 s before and 1 s after (same stream, no beam gap rule)
				size_t begin = pieces[best].first, end = pieces[best].second;
				const uint64_t firstTime = runEvents[begin].time, lastTime = runEvents[end-1].time;
				while(begin > 0 && runEvents[begin-1].time <= runEvents[begin].time && firstTime - runEvents[begin-1].time <= 2e9 / fBCOx) --begin;
				while(end < runEvents.size() && runEvents[end].time >= runEvents[end-1].time && runEvents[end].time - lastTime <= 1e9 / fBCOx) ++end;
				// read the hits of the chosen events
				std::vector<std::pair<uint64_t, std::vector<emph::rawdata::SSDRawDigit> > > chosen;
				for(size_t i = begin; i < end; ) {
					size_t ifile = runEvents[i].file;
					std::vector<std::pair<uint64_t, std::vector<emph::rawdata::SSDRawDigit> > > events;
					readSSDFile(files[ifile].second, events);
					for(; i < end && runEvents[i].file == ifile; ++i)
						if(runEvents[i].index < events.size()) chosen.push_back(std::move(events[runEvents[i].index]));
				}
				auto oldDigits = std::move(fSSDRawDigits);
				auto oldMasked = fSSDMasked;
				fSSDRawDigits = std::move(chosen);
				bool isJittery = fixSSDTimestamps();
				std::vector<double> times;
				for(size_t index = 1; index < fSSDRawDigits.size(); ++index)
					times.push_back(fBCOx * fSSDRawDigits[index].first);
				auto [N_matched, timeOffset, scale] = seed("SSD (from run) vs board " + std::to_string(candidate), grandTimes, times);
				report("SSD (from run)", candidate, N_matched, timeOffset, scale, times.size());
				if(!isGood(N_matched, times.size())) {
					fSSDRawDigits = std::move(oldDigits);
					fSSDMasked = std::move(oldMasked);
					continue;
				}
				printf("SSD from run: this spill's SSD events (%zu) taken from SSD files %d-%d of run %d\n", fSSDRawDigits.size(),
				       files[runEvents[begin].file].first, files[runEvents[end-1].file].first, fRun);
				fSyncQuality.flags &= ~uint32_t(emph::dq::SyncQuality::kSSDTimestampMasked); // set for this subrun's own SSD events
				if(isJittery) fSyncQuality.flags |= emph::dq::SyncQuality::kSSDTimestampMasked;
				fSyncQuality.flags |= emph::dq::SyncQuality::kSSDFromRun;
				fSyncQuality.board(ssdId).fileOffsetFrom = files[runEvents[pieces[best].first].file].first - fSubrun;
				ssdTimes = std::move(times);
				ssdOffset = timeOffset;
				ssdScale = scale;
				if(!found) {
					if(candidate != fragIdGrandfather) {
						std::cout << "Seed: grandfather board " << fragIdGrandfather << " replaced by board " << candidate << std::endl;
						fSyncQuality.flags |= emph::dq::SyncQuality::kGrandfatherReplaced;
					}
					fragIdGrandfather = candidate;
					found = true;
				}
				break;
			}
		}
		if(!found) {
			std::cout << "Seed: no board works as grandfather, keeping board " << fragIdGrandfather << " unseeded" << std::endl;
			fSyncQuality.flags |= emph::dq::SyncQuality::kSeedFailed;
			return false;
		}

		fSyncQuality.board(fragIdGrandfather).isSeeded = true;
		if(!ssdTimes.empty()) { // the SSD correction is stored under the grandfather's id
			fTWCorr0[fragIdGrandfather] = ssdOffset;
			fTWCorr1[fragIdGrandfather] = ssdScale;
			fSyncQuality.board(ssdId).isSeeded = true;
		}
		auto grandTimes = boardTimes(fragIdGrandfather);
		std::vector<artdaq::Fragment::fragment_id_t> unseededTRB3;
		for(auto fragId : fFragId) {
			if(fragId == fragIdGrandfather) continue;
			auto childTimes = boardTimes(fragId);
			auto [N_matched, timeOffset, scale] = seed("board " + std::to_string(fragId) + " vs board " + std::to_string(fragIdGrandfather), grandTimes, childTimes);
			report("board " + std::to_string(fragId), fragIdGrandfather, N_matched, timeOffset, scale, childTimes.size());
			if(!isGood(N_matched, childTimes.size())) {
				if(std::find(fTRB3FragIds.begin(), fTRB3FragIds.end(), fragId) != fTRB3FragIds.end())
					unseededTRB3.push_back(fragId);
				continue;
			}
			fTWCorr0[fragId] = timeOffset;
			fTWCorr1[fragId] = scale;
			fSyncQuality.board(fragId).isSeeded = true;
		}

		// Misfiled TRB3 data (DAQ): after beamless spills a subrun's file can hold the next spill's TRB3
		// data, so this spill's are in the previous file (e.g. 2118 s32-s56), or none at all. A TRB3 board
		// that doesn't seed here, or is missing here, takes the data of the first neighbouring file
		// (previous, then next) that seeds against the grandfather.
		bool needNeighbours = !unseededTRB3.empty() || fTRB3FragIds.empty();
		for(size_t ineighbour = 0; needNeighbours && ineighbour < fTRB3Neighbours.size(); ++ineighbour) {
			if(!readNeighbourTRB3(ineighbour)) continue;
			auto& neighbour = fTRB3Neighbours[ineighbour];
			for(auto fragId : neighbour.boards) {
				bool isUnseeded = std::find(unseededTRB3.begin(), unseededTRB3.end(), fragId) != unseededTRB3.end();
				bool isMissing = std::find(fFragId.begin(), fFragId.end(), fragId) == fFragId.end();
				if(!isUnseeded && !isMissing) continue;
				auto& neighbourTimes = neighbour.timestamps[fragId];
				std::vector<uint64_t> childTimes(neighbourTimes.begin() + std::min<size_t>(1, neighbourTimes.size()), neighbourTimes.end());
				auto [N_matched, timeOffset, scale] = seed("board " + std::to_string(fragId) + " (" + neighbour.label + " file)", grandTimes, childTimes);
				report("board " + std::to_string(fragId) + " (" + neighbour.label + " file)", fragIdGrandfather, N_matched, timeOffset, scale, childTimes.size());
				if(!isGood(N_matched, childTimes.size())) continue;

				std::cout << "TRB3 board " << fragId << ": this spill's data taken from the " << neighbour.label << " file" << std::endl;
				fTRB3RawDigits[fragId] = std::move(neighbour.digits[fragId]);
				fFragTimestamps[fragId] = std::move(neighbourTimes);
				if(isMissing) {
					fFragId.push_back(fragId);
					fTRB3FragIds.push_back(fragId);
					fFragCounter[fragId] = 0;
					fTWErr0[fragId] = INT_MAX;
					fTWErr1[fragId] = INT_MAX;
					fTWEdgeErr[fragId] = INT_MAX;
				}
				fTWCorr0[fragId] = timeOffset;
				fTWCorr1[fragId] = scale;
				fSyncQuality.board(fragId).isSeeded = true;
				fSyncQuality.board(fragId).fileOffsetFrom = neighbour.fileOffset;
				fSyncQuality.flags |= emph::dq::SyncQuality::kTRB3FromNeighbour;
				if(std::find(neighbour.shifted.begin(), neighbour.shifted.end(), fragId) != neighbour.shifted.end())
					fSyncQuality.flags |= emph::dq::SyncQuality::kTRB3ClockShifted;
				if(isUnseeded)
					unseededTRB3.erase(std::find(unseededTRB3.begin(), unseededTRB3.end(), fragId));
			}
		}

		for(auto fragId : fFragId)
			if(!fSyncQuality.board(fragId).isSeeded)
				fSyncQuality.flags |= emph::dq::SyncQuality::kSeedFailed;
		return true;
	}

	void Unpacker::setBoardDetectors() {
		// Which detectors each board reads out (channel map), so that the data quality can say per
		// event which detectors a dropped or degraded board takes with it. The first events are enough.
		const size_t N_look = 50;
		emph::cmap::EChannel echan;
		for(auto fragId : fCAENFragIds) {
			auto& status = fSyncQuality.board(fragId);
			echan.SetBoardType(emph::cmap::V1720);
			echan.SetBoard(fragId);
			const auto& events = fWaveForms[fragId];
			for(size_t index = 0; index < std::min(N_look, events.size()); ++index)
				for(const auto& waveForm : events[index]) {
					echan.SetChannel(waveForm.Channel());
					if(!fChannelMap->IsValidEChan(echan)) continue;
					auto detId = fChannelMap->DetChan(echan).DetId();
					if(detId != emph::geo::NDetectors) status.detectors |= 1u << detId;
				}
		}
		for(auto fragId : fTRB3FragIds) {
			auto& status = fSyncQuality.board(fragId);
			echan.SetBoardType(emph::cmap::TRB3);
			const auto& events = fTRB3RawDigits[fragId];
			for(size_t index = 0; index < std::min(N_look, events.size()); ++index)
				for(const auto& digit : events[index]) {
					echan.SetBoard(digit.GetBoardId());
					echan.SetChannel(digit.GetChannel());
					auto detId = fChannelMap->DetChan(echan).DetId();
					if(detId != emph::geo::NDetectors) status.detectors |= 1u << detId;
				}
		}
		if(fReadSSDData)
			fSyncQuality.board(773).detectors = 1u << emph::geo::SSD;
		// no TRB3 data at all: its detectors from the channel map
		if(fSyncQuality.hasFlag(emph::dq::SyncQuality::kTRB3Missing))
			for(const auto& entry : fChannelMap->EChanMap()) {
				emph::cmap::EChannel echannel = entry.first; // copies: EChannel/DChannel getters aren't const
				emph::cmap::DChannel dchannel = entry.second;
				if(echannel.BoardType() == emph::cmap::TRB3 && dchannel.DetId() != emph::geo::NDetectors)
					fSyncQuality.missingDetectors |= 1u << dchannel.DetId();
			}
	}

	void Unpacker::prepareEventSync() {
		// Spill-wide masks, and the suspect spans of each used board in grandfather time (the events' time)
		fLostDetectors = fSyncQuality.lostDetectors();
		fPartialDetectors = fSyncQuality.partialDetectors();
		fUsedDetectors = 0;
		for(const auto& status : fSyncQuality.boards)
			if(status.isUsed && (status.fragId != 773 || fSSDSynced)) fUsedDetectors |= status.detectors; // 773: the SSDs
		fSuspectWindows.clear();
		for(auto& [fragId, spans] : fSuspectSpans) {
			const auto& status = fSyncQuality.board(fragId);
			if(!status.isUsed) continue; // lost anyway
			for(auto [start, end, flag] : spans) {
				if(start == std::numeric_limits<int64_t>::min()) { // the whole spill
					fSuspectWindows.emplace_back(start, end, status.detectors, flag);
					continue;
				}
				auto toGrandfather = [&](int64_t time) {
					return fragId == fragIdGrandfather ? time : int64_t(std::llround(fTWCorr0[fragId] + fTWCorr1[fragId] * time));
				};
				fSuspectWindows.emplace_back(toGrandfather(start), toGrandfather(end), status.detectors, flag);
			}
		}
		// summary per board: number of windows and the time they cover (ms, grandfather time)
		std::map<uint32_t, std::pair<size_t, double> > summary;
		for(const auto& [start, end, detectors, flag] : fSuspectWindows) {
			auto& [N_windows, covered] = summary[detectors];
			++N_windows;
			covered += start == std::numeric_limits<int64_t>::min() ? -1 : (end - start) * 1e-6;
		}
		for(const auto& [detectors, entry] : summary)
			std::cout << "Sync windows for detectors 0x" << std::hex << detectors << std::dec << ": " << entry.first
			          << " windows, " << entry.second << " ms" << std::endl;
		if(fVerbosity > 0)
			for(const auto& [start, end, detectors, flag] : fSuspectWindows)
				std::cout << "  window 0x" << std::hex << detectors << std::dec << ": " << start * 1e-6 << " - " << end * 1e-6 << " ms" << std::endl;
	}

	void Unpacker::dropUnsyncedBoards() {
		const uint32_t ssdId = 773; // SSDs' entry in the sync status
		// After calibration, a board whose events mostly don't match the grandfather (data of another
		// spill, broken timestamps) would only put wrong hits into the events: it is left out of the
		// event building, with a message. The same for the SSDs (matched under the grandfather's id).
		// Without this the fit of such a board has no points ("Fit data is empty") and the job crashes.
		auto countMatched = [&](artdaq::Fragment::fragment_id_t idChild) {
			return size_t(std::count_if(masks[idChild].begin(), masks[idChild].end(), [](int index) { return index != -1; }));
		};
		auto isSynced = [&](size_t N_matched, size_t N_child) {
			return N_matched >= 3 && N_matched >= fMinMatchFraction * N_child;
		};
		std::vector<artdaq::Fragment::fragment_id_t> keptFragIds;
		for(auto fragId : fFragId) {
			size_t N_child = fFragTimestamps[fragId].size() > 1 ? fFragTimestamps[fragId].size() - 1 : 0; // first is a marker
			size_t N_matched = fragId == fragIdGrandfather ? N_child : countMatched(fragId);
			auto& status = fSyncQuality.board(fragId);
			status.nEvents = N_child;
			status.nMatched = N_matched;
			if(fragId != fragIdGrandfather && !isSynced(N_matched, N_child)) {
				std::cout << "Board " << fragId << " not synced (" << N_matched << " of " << N_child
				          << " events matched to board " << fragIdGrandfather << "): left out of the events" << std::endl;
				status.isUsed = false;
				fSyncQuality.flags |= emph::dq::SyncQuality::kBoardDropped;
				continue;
			}
			keptFragIds.push_back(fragId);
		}
		fFragId = keptFragIds;

		if(fReadSSDData) {
			size_t N_child = fSSDRawDigits.size() > 1 ? fSSDRawDigits.size() - 1 : 0;
			size_t N_matched = countMatched(fragIdGrandfather);
			auto& status = fSyncQuality.board(ssdId);
			status.nEvents = N_child;
			status.nMatched = N_matched;
			if(!isSynced(N_matched, N_child)) {
				fSSDSynced = false;
				status.isUsed = false;
				fSyncQuality.flags |= emph::dq::SyncQuality::kSSDNotSynced;
				std::cout << "SSDs not synced (" << N_matched << " of " << N_child
				          << " events matched to board " << fragIdGrandfather << "): left out of the events" << std::endl;
			}
		}

		// Coverage: share of the grandfather's events each synced readout has an entry for. Low coverage = data not
		// recorded (dead time, a full buffer, recording stopped), unlike a readout left out above (data not placed).
		const size_t N_grand = fSyncQuality.board(fragIdGrandfather).nEvents;
		if(N_grand > 0) {
			std::vector<uint32_t> readouts(fFragId.begin(), fFragId.end());
			if(fReadSSDData && fSSDSynced) readouts.push_back(ssdId);
			std::cout << "Coverage (of " << N_grand << " events of board " << fragIdGrandfather << "):";
			for(auto id : readouts) {
				if(id == fragIdGrandfather) continue;
				const double coverage = double(fSyncQuality.board(id).nMatched) / N_grand;
				std::cout << " " << (id == ssdId ? std::string("SSDs") : std::to_string(id)) << " " << std::round(1000 * coverage) / 10 << " %";
				if(coverage < fMinCoverage) {
					std::cout << " (low)";
					fSyncQuality.flags |= emph::dq::SyncQuality::kLowCoverage;
				}
			}
			std::cout << std::endl;
		}
	}

  /***************************************************************************/
	// individual routine
	bool Unpacker::findMatches(artdaq::Fragment::fragment_id_t idChild, int timeUncertainty) {
		if(idChild == fragIdGrandfather) {
			std::cout << "Finding matches for (" << fragIdGrandfather <<", SSDs)"<< std::endl;
		} else {
			std::cout << "Finding matches for (" << fragIdGrandfather << ", " << idChild << ")" << std::endl;
		}
		// Prepare local copy of timestamps
		std::vector<uint64_t> tsGrand = fFragTimestamps[fragIdGrandfather];
		std::vector<uint64_t> tsChild; tsChild.reserve(fFragTimestamps[idChild].size());
		// Configure local copy of child
		if(idChild == fragIdGrandfather) { // SSDs
			// Scale clock with linear fit parameters and BCOx
			for(auto time : fSSDRawDigits)
				tsChild.push_back(std::round(fTWCorr0[idChild] + fTWCorr1[idChild] * fBCOx * time.first));
		} else { // Not SSDs
			tsChild = fFragTimestamps[idChild];
			// Scale clock with linear fit parameters
			for(auto& time : tsChild)
				time = std::round(fTWCorr0[idChild] + fTWCorr1[idChild] * time);
		}

		// Too few events to match (e.g. a beamless spill, a few triggers): compareGrandfather works on
		// windows of 30 events and needs more on each side. No matches; dropUnsyncedBoards() leaves the
		// board (or the SSDs) out
		const size_t N_minEvents = 31 + 1; // + the spill-start marker
		if(tsGrand.size() < N_minEvents || tsChild.size() < N_minEvents) {
			std::cout << "Too few events to match (" << tsGrand.size() << " and " << tsChild.size() << " with the marker)" << std::endl;
			masks[idChild].assign(fFragTimestamps[fragIdGrandfather].size(), -1);
			return false;
		}

		// Ignore first event
		tsGrand.erase(tsGrand.begin());
		tsChild.erase(tsChild.begin());

		masks[idChild].clear();
		masks[idChild].push_back(-1);
		// Find matches. A board (or the SSDs) with a line from the seed or an accepted fit is paired directly on that line:
		// nearest grandfather event within +-timeUncertainty. The windowed cross-correlation (compareGrandfather) can lock
		// onto false offsets in windows inside CAEN dead periods (high-rate spills), so it is used only without a line.
		const bool hasLine = fSyncQuality.board(idChild == fragIdGrandfather ? uint32_t(773) : uint32_t(idChild)).isSeeded || fTWErr0[idChild] < INT_MAX;
		std::vector<int> remainder;
		if(fMatchOnLine && hasLine) {
			// Centring check: residual-peak histograms per spill half (nothing applied); flag kCentringShift if the peak lies
			// further from the line than the limit at spill start or end. Start / end = 0.5 % / 99.5 % of the child times:
			// stray timestamps far outside the spill (or wrapped negative ones) would extrapolate the slope to nonsense.
			if(fCentringCheck && !tsChild.empty()) {
				double tRef = 0;
				std::string log;
				auto [delta, slope] = histCentre(tsGrand, tsChild, tRef, log);
				std::vector<uint64_t> sorted(tsChild.begin(), tsChild.end());
				const size_t iLo = sorted.size() / 200, iHi = sorted.size() - 1 - sorted.size() / 200;
				std::nth_element(sorted.begin(), sorted.begin() + iLo, sorted.end()); const double tFirst = double(sorted[iLo]);
				std::nth_element(sorted.begin(), sorted.begin() + iHi, sorted.end()); const double tLast = double(sorted[iHi]);
				const double shiftFirst = delta + slope * (tFirst - tRef), shiftLast = delta + slope * (tLast - tRef);
				const bool isSSD = idChild == fragIdGrandfather;
				const double limit = isSSD ? fCentringLimitSSD : fCentringLimitBoard;
				const bool flag = std::max(std::abs(shiftFirst), std::abs(shiftLast)) > limit;
				printf("Centring check (%s): peak vs line %.1f ns at spill start, %.1f ns at end (limit %.0f ns)%s\n", isSSD ? "SSDs" : ("board " + std::to_string(idChild)).c_str(),
				       shiftFirst, shiftLast, limit, flag ? ": FLAG CentringShift" : "");
				if(fVerbosity > 0) std::cout << "  centring histograms:" << log << std::endl;
				if(flag) fSyncQuality.flags |= emph::dq::SyncQuality::kCentringShift;
			}
			remainder = indexOfMatch(tsGrand, tsChild, timeUncertainty);
		} else
			remainder = compareGrandfather(tsGrand, tsChild, timeUncertainty);
		masks[idChild].insert(masks[idChild].end(), remainder.begin(), remainder.end());

		// because we ignored the first event, we need to +1 each matched index
		for(auto &index : masks[idChild]) {
			if(index != -1)
				index+=1;
		}
		return !masks[idChild].empty();
	}

	bool Unpacker::findMatches(int timeUncertainty)	{
		for(auto fragId : fFragId) {
			findMatches(fragId, timeUncertainty);
		}
		return !masks.empty(); // returns true if masks has matches
	}
  /***************************************************************************/

  bool Unpacker::readNext(art::RunPrincipal* const& ,//inR,
				art::SubRunPrincipal* const& ,//inSR,
				art::RunPrincipal* & outR,
				art::SubRunPrincipal* & outSR,
				art::EventPrincipal* &outE)
	{
		//    if (!inR) std::cout << "inR is empty" << std::endl;
		//    if (!inSR) std::cout << "inSR is empty" << std::endl;

		// this id functions as a fragID for SSDs later
		const auto ssdId = 773;

		// Structure:
		//		Overall: < <time, event>, <time, event> , ... >
		//			Event:  < <fragId, index>, <fragId, index>, ... >

		if(fIsFirst) {
			std::unique_ptr<TFile> input_file{TFile::Open(fCurrentFilename.c_str())};
			if (!input_file) {
				std::cerr << "Could not open file.\n" << std::endl;
				return false;
			}
			std::unique_ptr<TTree> runs{input_file->Get<TTree>("Runs")};
			if (!runs) {
				std::cerr << "Could not find Runs tree.\n";
				return false;
			}

			std::unique_ptr<TTree> subruns{input_file->Get<TTree>("SubRuns")};
			if (!subruns) {
				std::cerr << "Could not find SubRuns tree.\n";
				return false;
			}

			art::RunAuxiliary runAux;
			art::RunAuxiliary* runAuxPtr = &runAux;
			art::SubRunAuxiliary subrunAux;
			art::SubRunAuxiliary* subrunAuxPtr = &subrunAux;
			runs->SetBranchAddress("RunAuxiliary",&runAuxPtr);
			subruns->SetBranchAddress("SubRunAuxiliary",&subrunAuxPtr);
			runs->GetEvent(0);
			subruns->GetEvent(0);

			// deal with creating Run and Subrun objects
			fRun = runAux.run();
			fSubrun = subrunAux.subRun();
			outR = fSourceHelper.makeRunPrincipal(fRun,runAux.beginTime());
			outSR = fSourceHelper.makeSubRunPrincipal(fRun, fSubrun,
							subrunAux.beginTime());
			fSpillTime = subrunAux.beginTime();

			// initialize channel map
			fChannelMap = new emph::cmap::ChannelMap();
			fRunHistory = new runhist::RunHistory(fRun);
			fChannelMap->LoadMap(fRunHistory->ChanFile());

			// get all of the digits if this is the first event
			// get all of the fragments out and create waveforms and digits
			if (! createDigitsFromArtdaqEvent()) return false;

			// create all of the SSD digits for this spill
			if (fReadSSDData)
				if (! createSSDDigits())
					return false;

			if (fMakeTDiffHistos)
				makeTDiffHistos();

			// determine t0s for each board
			for (auto fragId : fFragId) {
				fTWCorr0[fragId] = 0;
				fTWCorr1[fragId] = 1;
				fTWErr0[fragId] = INT_MAX;
				fTWErr1[fragId] = INT_MAX;
				fTWEdgeErr[fragId] = INT_MAX;
			}

			if(fixSSDTimestamps()) {
				std::cout << "SSDs are jittery: " << std::count(fSSDMasked.begin(), fSSDMasked.end(), true) << " timestamps kept only their lower 32 bits" << std::endl;
				fSyncQuality.flags |= emph::dq::SyncQuality::kSSDTimestampMasked;
			}

			if(fixCAENTimestamps()) {
				std::cout << "CAEN timestamps wrapped (31 bit x 8 ns), unwrapped" << std::endl;
				fSyncQuality.flags |= emph::dq::SyncQuality::kCAENWrapped;
			}

			if(fReadTRB3Data && !fixTRB3Timestamps(fFragTimestamps, fTRB3FragIds).empty())
				fSyncQuality.flags |= emph::dq::SyncQuality::kTRB3ClockShifted;

			if(!determineGrandfather())
				std::cout << "Unable to determine grandfather clock" << std::endl;

			if(fSeedTimeSync)
				seedTimeSync();
			if(fReadTRB3Data && fTRB3FragIds.empty()) {
				std::cout << "TRB3: no data for this spill" << (fTRB3Neighbours.empty() ? "" : " (also not in the neighbouring files)") << std::endl;
				fSyncQuality.flags |= emph::dq::SyncQuality::kTRB3Missing;
			}

			if (!findMatches(100)) abort();
			calcTimeWalkCorr();

			// do the SSDs twice
			findMatches(fragIdGrandfather, 100);
			calcTimeWalkCorr(fragIdGrandfather);

			// Noah's metric (checking precision of linear fit params): retry until the corrected time is
			// known to within maxEdgeError at both ends of the spill (a tenth of the 100 ns match window).
			// It used to ask for intercept error < 10 ns and slope error < 1e-9, which the SSDs never reach
			// (43 ns jitter: slope error ~3e-9 at ~300 events; intercept taken at t = 0, far outside the
			// spill when the SSD clock starts at a stray trigger) although they are known to < 7 ns.
			const double maxEdgeError = 10; // ns
			size_t maxTries = 10;
			for(auto fragId : fFragId) {
				size_t tries = 0;
				while(fTWEdgeErr[fragId] > maxEdgeError) {
					auto reportFailed = [&](const char* reason) {
						if(fTWErr0[fragId] >= INT_MAX) { // never fitted (e.g. beamless spill, too few matched events): no errors to show
							std::cout << "Close Enough Metric: " << (fragId == fragIdGrandfather ? std::string("SSDs") : "board " + std::to_string(fragId))
							          << (fragId == fragIdGrandfather ? " have" : " has") << " no time-walk fit (too few matched events)" << std::endl;
							return;
						}
						std::cout << "Close Enough Metric: failed for " << (fragId == fragIdGrandfather ? std::string("SSDs") : "board " + std::to_string(fragId))
						          << " (" << reason << "): time error at the spill edges " << fTWEdgeErr[fragId] << " ns (limit " << maxEdgeError
						          << "), intercept error " << fTWErr0[fragId] << " ns, slope error " << fTWErr1[fragId] << ", after " << tries << " passes" << std::endl;
					};
					if(tries >= maxTries){ reportFailed("too many passes"); break; }
					++tries;
					const double previousCorr0 = fTWCorr0[fragId], previousCorr1 = fTWCorr1[fragId];
					findMatches(fragId, 100);
					calcTimeWalkCorr(fragId);
					// a pass that leaves the correction unchanged (no better fit) would only be repeated
					// with identical inputs and results: stop (e.g. a board of another spill: 10 identical passes)
					if(fTWCorr0[fragId] == previousCorr0 && fTWCorr1[fragId] == previousCorr1
					   && fTWEdgeErr[fragId] > maxEdgeError) {
						reportFailed("fit no longer improves");
						break;
					}
				}
			}

			dropUnsyncedBoards();
			setBoardDetectors();
			fSyncQuality.grandfather = fragIdGrandfather;
			prepareEventSync();
			// Every entry's timestamp projected to the grandfather. The event building takes each board's entries in this
			// time order; entries that are out of time order in the DAQ order are counted and flagged before sorting.
			std::vector<std::vector<int64_t>> projTime(fFragId.size() + 1);
			for (size_t ifrag=0; ifrag <= fFragId.size(); ++ifrag) {
				const auto fragId = ifrag < fFragId.size() ? fFragId[ifrag] : ssdId;
				const size_t size = ifrag < fFragId.size() ? fFragTimestamps[fragId].size() : (fSSDSynced ? fSSDRawDigits.size() : 0);
				auto& t = projTime[ifrag];
				t.resize(size);
				for(size_t i = 0; i < size; ++i) {
					if(fragId == ssdId) // SSD
						t[i] = std::round(fTWCorr0[fragIdGrandfather] + fTWCorr1[fragIdGrandfather]*fBCOx*fSSDRawDigits[i].first);
					else if(fragId != fragIdGrandfather) // CAEN and TRB3 children
						t[i] = std::round(fTWCorr0[fragId] + fTWCorr1[fragId]*fFragTimestamps[fragId][i]);
					else // grandfather
						t[i] = fFragTimestamps[fragId][i];
				}
				size_t nUnordered = 0;
				for(size_t i = 1; i < size; ++i)
					if(t[i] < t[i-1]) ++nUnordered;
				if(nUnordered > 0) {
					std::cout << "Board " << fragId << ": " << nUnordered << " of " << size
					          << " timestamps earlier than the one before them; taken in time order for the event building" << std::endl;
					fSyncQuality.flags |= emph::dq::SyncQuality::kBoardTimesUnordered;
				}
			}
			// a spill whose TRB3 data went to the next subrun recorded nothing of its own: that flag alone (no loss
			// flags: nothing of this spill was dropped), every detector missing; the board entries keep what was read
			if(fSyncQuality.hasFlag(emph::dq::SyncQuality::kTRB3ToNeighbour)) {
				fSyncQuality.flags = emph::dq::SyncQuality::kTRB3ToNeighbour;
				fSyncQuality.missingDetectors = 1u << emph::geo::SSD;
				for(const auto& b : fSyncQuality.boards) fSyncQuality.missingDetectors |= b.detectors;
			}
			std::cout << fSyncQuality << std::endl;
			art::put_product_in_principal(std::make_unique<emph::dq::SyncQuality>(fSyncQuality), *outSR, "raw", "TimeSync");

			{// limit scope of punch card
				std::cout << "Preparing punch card" << std::endl;
				// Punch card of each CAEN, TRB3 and the SSDs: indices of the entries not yet in an event, in time order
				std::vector<std::list<size_t>> punchCards(fFragId.size() + 1);
				for (size_t ifrag=0; ifrag <= fFragId.size(); ++ifrag) {
					const auto& t = projTime[ifrag];
					for(size_t index = 0; index < t.size(); ++index)
						punchCards[ifrag].push_back(index);
					punchCards[ifrag].sort([&t](size_t a, size_t b) { return t[a] < t[b]; }); // stable
				}
				// Attach windows: an entry B joins the event of A when lo <= tA - tB <= hi (ns). SSD frames come up to
				// ~2 BCO ticks late (and some early) at high rate, so their window is asymmetric (SSD late = negative).
				// SSD frames attached to a trigger with another trigger within fAmbiguousSSDDistance: owner not certain;
				// "flag" = attach and mark the event's SSD degraded (EventSync), "drop" = leave the frame unattached.
				fSSDAmbiguous.assign(fSSDSynced ? fSSDRawDigits.size() : 0, false);
				size_t nAmbiguous = 0;
				const bool ambigFlag = fAmbiguousSSDMode == "flag", ambigDrop = fAmbiguousSSDMode == "drop";

				std::cout << "Time to stack the events" << std::endl;
				for (size_t ifrag=0; ifrag <= fFragId.size(); ++ifrag) {
					const auto fragA = ifrag < fFragId.size() ? fFragId[ifrag] : ssdId;
					// per board: first entry that can still match (A goes up in time, so entries before it never can)
					std::vector<std::list<size_t>::iterator> first(fFragId.size() + 1);
					std::vector<int64_t> timesA(projTime[ifrag]); std::sort(timesA.begin(), timesA.end()); // neighbours of A
					for (size_t jfrag=0; jfrag <= fFragId.size(); ++jfrag) first[jfrag] = punchCards[jfrag].begin();

					for(auto it = punchCards[ifrag].begin(); it != punchCards[ifrag].end(); ++it) {
						const auto iA = *it;
						const int64_t tsA = projTime[ifrag][iA];
						std::vector<std::pair<uint64_t,uint64_t>> event;
						event.push_back(std::make_pair(fragA, iA));

						for (size_t jfrag=ifrag + 1; jfrag <= fFragId.size(); ++jfrag) {
							const auto fragB = jfrag < fFragId.size() ? fFragId[jfrag] : ssdId;
							const int64_t lo = fragB == ssdId ? fSSDAttachLow : -fBoardAttachWindow, hi = fragB == ssdId ? fSSDAttachHigh : fBoardAttachWindow;
							auto& card = punchCards[jfrag];
							const auto& tB = projTime[jfrag];
							while(first[jfrag] != card.end() && tsA - tB[*first[jfrag]] > hi) ++first[jfrag];
							// closest entry inside the window
							auto closest = card.end();
							int64_t bestAbs = INT64_MAX;
							for(auto jt = first[jfrag]; jt != card.end(); ++jt) {
								const int64_t d = tsA - tB[*jt];
								if(d < lo) break; // later entries are even further away
								if(std::llabs(d) < bestAbs) { bestAbs = std::llabs(d); closest = jt; }
							}
							if(closest != card.end() && fragB == ssdId && (ambigFlag || ambigDrop)) {
								auto lo2 = std::lower_bound(timesA.begin(), timesA.end(), tsA - fAmbiguousSSDDistance);
								auto hi2 = std::upper_bound(timesA.begin(), timesA.end(), tsA + fAmbiguousSSDDistance);
								if(hi2 - lo2 > 1) { // another trigger (entry of board A) within the distance
									++nAmbiguous;
									if(ambigDrop) continue;
									fSSDAmbiguous[*closest] = true;
								}
							}
							if(closest != card.end()) {
								event.push_back(std::make_pair(fragB, *closest));
								// remove it from the punch card: this entry is in an event now
								if(closest == first[jfrag]) first[jfrag] = card.erase(closest);
								else card.erase(closest);
							}
						}
						// After checking all other fragID's, push this event on the stack
						eventStack.push_back(std::make_pair(tsA, event));
					}
				}
				if(ambigFlag || ambigDrop)
					printf("SSD frames with another trigger within %ld ns: %zu (%s)\n", (long)fAmbiguousSSDDistance, nAmbiguous, fAmbiguousSSDMode.c_str());
			}
			// Difference of Differences Metric
			for(auto fragId: fFragId) {
				if(fragId == fragIdGrandfather) fragId = ssdId;
				makeDiffDiffHistos(fragIdGrandfather, fragId);
			}
			// Now we have our event stack for packing events (hard part is over?)
			{// Getting some stats for events
				size_t gotSSD = 0;
				size_t gotSSDHits = 0; // SSD readout with at least one hit (many triggers have an empty one)
				size_t gotALL = 0;
				size_t eventCount = 0;
				for(auto event : eventStack) {
					//std::cout << "Event:\t" << event.first << "\twith these attendees:\t";
					eventCount++;
					bool triple[3] = {false,false,false};
					for(const auto& attendee : event.second) {
						//std::cout << attendee.first << "\t";
						if(attendee.first == ssdId) {
							triple[0] = true;
							if(!fSSDRawDigits[attendee.second].second.empty()) gotSSDHits++;
						}
						else if(attendee.first < 10)
							triple[1] = true;
						else
							triple[2] = true;
					}
					if(triple[0] && triple[1] && triple[2])
						gotALL++;
					if(triple[0])
						gotSSD++;

					//std::cout << std::endl;
				}
				std::cout << "Percentage events with SSD: " << 1.0*gotSSD/eventCount << std::endl;
				std::cout << "Percentage events with SSD hits: " << 1.0*gotSSDHits/eventCount << std::endl;
				std::cout << "Percentage events with All: " << 1.0*gotALL/eventCount << std::endl;

				// Independent check of the sync: the V1720 header event counter numbers the triggers on every
				// board (constant offset between boards), so the CAEN boards in one event must carry the same
				// trigger once their offsets are taken out. (Boards reset mid-spill restart their counter.)
				if(fCAENFragIds.size() > 1) {
					auto counterDiff = [](uint64_t a, uint64_t b) { return int32_t(uint32_t((a - b) & 0xFFFFFF) << 8) >> 8; }; // 24-bit counter
					artdaq::Fragment::fragment_id_t refBoard = fCAENFragIds[0];
					for(auto fragId : fCAENFragIds)
						if(fCAENEventCounter[fragId].size() > fCAENEventCounter[refBoard].size()) refBoard = fragId;
					// each board's counter offset to the reference board, from the events with both
					std::unordered_map<artdaq::Fragment::fragment_id_t, std::vector<int32_t> > counterDiffs;
					for(const auto& event : eventStack) {
						int64_t refIndex = -1;
						for(const auto& attendee : event.second)
							if(attendee.first == refBoard) refIndex = attendee.second;
						if(refIndex < 0) continue;
						for(const auto& attendee : event.second)
							if(attendee.first != refBoard && fCAENEventCounter.count(attendee.first))
								counterDiffs[attendee.first].push_back(counterDiff(fCAENEventCounter[attendee.first][attendee.second], fCAENEventCounter[refBoard][refIndex]));
					}
					std::unordered_map<artdaq::Fragment::fragment_id_t, int32_t> counterOffset = {{refBoard, 0}};
					for(auto& [fragId, diffs] : counterDiffs) counterOffset[fragId] = std::lround(findMedian(diffs));
					size_t N_checked = 0, N_agree = 0;
					for(const auto& event : eventStack) {
						std::vector<std::pair<uint64_t, int32_t> > caen; // counter, offset
						for(const auto& attendee : event.second)
							if(counterOffset.count(attendee.first))
								caen.emplace_back(fCAENEventCounter[attendee.first][attendee.second], counterOffset[attendee.first]);
						if(caen.size() < 2) continue;
						++N_checked;
						bool agree = true;
						for(size_t k = 1; k < caen.size(); ++k)
							if(counterDiff(caen[k].first, caen[0].first) != caen[k].second - caen[0].second) agree = false;
						if(agree) ++N_agree;
						else if(N_checked - N_agree <= 5) {
							std::cout << "CAEN trigger-counter check: event " << event.first << " disagrees:";
							for(const auto& attendee : event.second)
								if(counterOffset.count(attendee.first))
									std::cout << " board " << attendee.first << " hit " << attendee.second << " counter " << fCAENEventCounter[attendee.first][attendee.second] << " (offset " << counterOffset[attendee.first] << ")";
							std::cout << std::endl;
						}
					}
					std::cout << "CAEN trigger-counter check: " << N_agree << " of " << N_checked
					          << " events with two or more CAEN boards carry the same trigger" << std::endl;
				}
			}

			// not this subrun's spill (kTRB3ToNeighbour): its TRB3 data are the next spill's, which the next subrun
			// builds complete (CAEN + its SSD file + these TRB3 data, kTRB3FromNeighbour); no events here, the
			// subrun with its SyncQuality only
			if(fSyncQuality.hasFlag(emph::dq::SyncQuality::kTRB3ToNeighbour)) {
				std::cout << "TRB3 to the next subrun: " << eventStack.size() << " events not written (duplicates of the next subrun's spill)" << std::endl;
				eventStack.clear();
			}

			std::cout << "Sorting event stack" << std::endl;
			// Sorting in reverse so that we can pop events off the end
			std::sort(eventStack.begin(), eventStack.end(), std::greater<>());

			fIsFirst = false;
			if(eventStack.empty() && fSyncQuality.hasFlag(emph::dq::SyncQuality::kTRB3ToNeighbour)) {
				outE = nullptr; // run and subrun only; the next call ends the input
				return true;
			}
		}

		// Now with our event stack, we can pack events
		if (fCreateArtEvents) {
			//std::cout << "Creating art events" << std::endl;
			std::vector<std::unique_ptr<std::vector<emph::rawdata::WaveForm> > > evtWaveForms;
			for (int idet=0; idet<emph::geo::NDetectors; ++idet)
				evtWaveForms.push_back(std::make_unique<std::vector<emph::rawdata::WaveForm>  >());

			std::vector<std::unique_ptr<std::vector<emph::rawdata::TRB3RawDigit> > > evtTRB3Digits;
			for (int idet=0; idet<emph::geo::NDetectors; ++idet)
				evtTRB3Digits.push_back(std::make_unique<std::vector<emph::rawdata::TRB3RawDigit>  >());

			std::vector<emph::rawdata::SSDRawDigit> evtSSDVec;
			auto evtSSDRawDigits = std::make_unique<std::vector<emph::rawdata::SSDRawDigit> >();

			if ((fEvtCount%1000) == 0)
				std::cout << "Event " << fEvtCount << std::endl;

			if(eventStack.empty()) {
				std::cout << "No events?" << std::endl;
				return false;
			}

			auto event = eventStack.back();
			art::Timestamp evtTime(event.first + fSpillTime.value());
			outE = fSourceHelper.makeEventPrincipal(fRun, fSubrun, fEvtCount++, evtTime);

			const int64_t eventTime = event.first;
			uint32_t degradedHere = 0; // detectors degraded in this event only
			uint16_t flagsHere = 0;    // EventSync flags of this event
			bool hasBoard = false;     // a CAEN or TRB3 entry in the event
			int64_t ssdTime = 0;       // grandfather time of the event's SSD frame (if hasSSD)
			bool hasSSD = false;
			uint32_t presentDetectors = 0; // detectors with an entry in this event
			fPrevTS = event.first; // set this to guarantee at least one run through the loop
			// Stack entries with the same time form one art event. The event building already attaches every board's entry
			// within its window, so no time window is applied here. (The former test `fPrevTS - event.first < 100` is unsigned
			// and the stack is taken in increasing time, so it was true only for equal times: same behaviour.)
			while(event.first == fPrevTS) {
				eventStack.pop_back(); // remove event from stack
				fPrevTS = event.first;
				for(auto attendee : event.second) {
					auto fragId = attendee.first;
					auto index = attendee.second;
					presentDetectors |= fSyncQuality.board(fragId).detectors;
					if(fReadSSDData && fragId == ssdId) { // SSD
						if(index < fSSDMasked.size() && fSSDMasked[index]) { degradedHere |= 1u << emph::geo::SSD; flagsHere |= emph::dq::EventSync::kMaskedSSDTime; }
						if(index < fSSDAmbiguous.size() && fSSDAmbiguous[index]) { degradedHere |= 1u << emph::geo::SSD; flagsHere |= emph::dq::EventSync::kAmbiguousSSD; } // owner not certain
						ssdTime = std::llround(fTWCorr0[fragIdGrandfather] + fTWCorr1[fragIdGrandfather]*fBCOx*fSSDRawDigits[index].first); // as in the event building
						hasSSD = true;
						auto & ssdDigs = fSSDRawDigits[index].second;
						for (auto ssdDig : ssdDigs) {
							auto tssdDig(ssdDig);
							evtSSDRawDigits->push_back(tssdDig);
						}
					} else if (fReadCAENData && fWaveForms.count(fragId)) {
						hasBoard = true;
						emph::cmap::FEBoardType boardType = emph::cmap::V1720;
						int boardNum = fragId;
						emph::cmap::EChannel echan;
						echan.SetBoardType(boardType);
						echan.SetBoard(boardNum);
						// This loop is putting the entire waveform into evtWaveForms
						for(auto &tdig : fWaveForms[fragId][index]) {
							echan.SetChannel(tdig.Channel());
							if (! fChannelMap->IsValidEChan(echan)) continue;
							emph::cmap::DChannel dchan = fChannelMap->DetChan(echan);
							tdig.SetDetChannel(dchan.Channel());
							//	      std::cout << echan << " maps to " << dchan << std::endl;
							evtWaveForms[dchan.DetId()]->push_back(tdig);
						}
					} else if (fReadTRB3Data && fTRB3RawDigits.count(fragId)) {
						hasBoard = true;
						emph::cmap::FEBoardType boardType = emph::cmap::TRB3;
						emph::cmap::EChannel echan;
						echan.SetBoardType(boardType);
						for(auto &tdig : fTRB3RawDigits[fragId][index]) {
							int channel = tdig.GetChannel();
							int boardNum = tdig.GetBoardId();
							echan.SetChannel(channel);
							echan.SetBoard(boardNum);
							emph::cmap::DChannel dchan = fChannelMap->DetChan(echan);
							if (dchan.DetId() != emph::geo::NDetectors){
								tdig.SetDetChannel(dchan.Channel());
								evtTRB3Digits[dchan.DetId()]->push_back(tdig);
							}
						}
					}
				}
				if(eventStack.empty()) break;
				event = eventStack.back(); // look at next event!
			}

			// time-sync record of this event
			auto eventSync = std::make_unique<emph::dq::EventSync>();
			eventSync->notSyncedDetectors = fLostDetectors;
			eventSync->degradedDetectors = fPartialDetectors | degradedHere;
			if(fPartialDetectors) flagsHere |= emph::dq::EventSync::kPartialReadout;
			for(const auto& [start, end, detectors, flag] : fSuspectWindows)
				if(eventTime >= start && eventTime <= end) { eventSync->degradedDetectors |= detectors; flagsHere |= flag; }
			if(hasSSD && !hasBoard) flagsHere |= emph::dq::EventSync::kSSDOnly;
			if(hasSSD && hasBoard) {
				const int64_t offset = eventTime - ssdTime; // SSD late = negative, as the attach window
				eventSync->ssdOffset = int16_t(std::clamp<int64_t>(offset, INT16_MIN + 1, INT16_MAX));
				if(offset < fSSDAlignedLow) flagsHere |= emph::dq::EventSync::kSSDLate;
				if(offset > fSSDAlignedHigh) flagsHere |= emph::dq::EventSync::kSSDEarly;
			}
			eventSync->missingDetectors = fUsedDetectors & ~presentDetectors;
			eventSync->flags = flagsHere;
			auto toGap = [](int64_t gap) { return int32_t(std::min<int64_t>(gap, emph::dq::EventSync::kNoTrigger)); };
			if(fHavePrevEvent) eventSync->dtPrevTrigger = toGap(eventTime - fPrevEventTime);
			if(!eventStack.empty()) eventSync->dtNextTrigger = toGap(eventStack.back().first - eventTime);
			fPrevEventTime = eventTime;
			fHavePrevEvent = true;
			++fEventSyncCount;
			if(eventSync->missingDetectors) ++fEventMissingAny;
			if(eventSync->missingDetectors & (1u << emph::geo::SSD)) ++fEventMissingSSD;
			for(size_t bit = 0; bit < fEventFlagCounts.size(); ++bit)
				if(flagsHere & (1u << bit)) ++fEventFlagCounts[bit];
			if(eventStack.empty()) { // last event of the spill: per-event flag summary
				static const char* names[] = {"PartialReadout", "AmbiguousSSD", "MaskedSSDTime", "CAENResetGap", "CAENUnpinned", "SSDLate", "SSDEarly", "SSDOnly"};
				std::cout << "EventSync: " << fEventSyncCount << " events;";
				for(size_t bit = 0; bit < sizeof(names)/sizeof(names[0]); ++bit) std::cout << " " << names[bit] << " " << fEventFlagCounts[bit];
				std::cout << "; missing: SSD " << fEventMissingSSD << ", any " << fEventMissingAny << std::endl;
			}
			put_product_in_principal(std::move(eventSync), *outE, "raw", "TimeSync");

			// Write out event data
			if (!evtSSDRawDigits->empty())
				put_product_in_principal(std::move(evtSSDRawDigits), *outE,"raw","SSD");
			for (int idet=0; idet < emph::geo::NDetectors; ++idet) {
				std::string detStr = emph::geo::DetInfo::Name(emph::geo::DetectorType(idet));
				if (!evtWaveForms[idet]->empty())
					put_product_in_principal(std::move(evtWaveForms[idet]), *outE,"raw",detStr);
				if (!evtTRB3Digits[idet]->empty())
					put_product_in_principal(std::move(evtTRB3Digits[idet]), *outE,"raw",detStr);
			}

			return true;
		}
		return false;
	}

}
}

DEFINE_ART_INPUT_SOURCE(art::Source<emph::rawdata::Unpacker>)

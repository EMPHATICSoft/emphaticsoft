#include "SSD_FERMerger/FilesMerger.h"
#include "SSD_FERMerger/Hit.h"
#include "SSD_FERMerger/Event.h"
#include "SSD_FERMerger/DataDecoder.h"
#include "SSD_FERMerger/PxEvent.h"
#include <iostream>
#include <iomanip>
#include <fstream>
#include <sstream>
#include <string> // std::string, std::stoi
#include <ctime>
#include <errno.h>
#include <dirent.h>
#include <cstdlib>
#include <stdint.h>
#include <algorithm>
#include <cmath>
#include <arpa/inet.h>
#include <vector>
// #include <boost/utility.hpp>
#include "stib.h"
#include <algorithm>
#include <stdint.h>
#include <bitset>

using namespace std;
namespace ssd {
  namespace merger {
    int stripminus = 0;
    int stripnochange = 0;
    int stripplus = 0;
    int triggerminus = 0;
    int triggernochange = 0;
    int triggerplus = 0;
    uint currentprimitiveBCO = 0;
    uint lastprimitiveBCO = 0;
      
    //-----------------------------------------------------------------------
    FilesMerger::FilesMerger()
    {
    }
  
    //-----------------------------------------------------------------------
    FilesMerger::~FilesMerger()
    {
    }
  
    //-----------------------------------------------------------------------
    int FilesMerger::makeFilesList(unsigned int runNumber, unsigned int subrunNumber, std::string dir)
    {
      //std::cout << "Run Number " << runNumber << std::endl;
      stringstream runN, subrunN;
      runN.str("");
      subrunN.str("");
      runN << runNumber;
      subrunN << subrunNumber;
      return makeFilesList(runN.str(), subrunN.str(), dir);
    }
  
    //-----------------------------------------------------------------------
    int FilesMerger::makeFilesList(string runNumber, string subrunNumber, std::string dir)
    {
      std::multimap<std::string, std::string> tmpFilesList;
      filesList_.clear();
      //std::cout << "Run Number " << runNumber << std::endl;
      runNumber_ = runNumber;
      subrunNumber_ = subrunNumber;
      dir_ = dir;
      if (stationNames_.size() == 0)
	{
	  cout << __PRETTY_FUNCTION__ << "You need to set the station names first!" << endl;
	  return -1;
	}
    
      DIR *pDir;
      struct dirent *pDirEntries;
      for (unsigned int station = 0; station < stationNames_.size(); station++)
	{
	  //cout << __PRETTY_FUNCTION__<< stationNames_[station] << endl;
	  string subDir;
	  if (stationNames_[station].find("FER") != string::npos)
	    {
	      subDir = dir + "OtsData/";
	    }
	  else if (stationNames_[station].find("nim") != string::npos)
	    {
	      subDir = dir + "NimPlus/";
	    }
	
	  cout << __PRETTY_FUNCTION__ << "\tChecking dir: " << subDir << endl;
	
	  pDir = opendir(subDir.c_str());
	  if (!pDir)
	    {
	      cout << __PRETTY_FUNCTION__ << "\tOpendir() failure; can't open dir: " << subDir << endl;
	      return -1;
	    }
	  errno = 0;
	  while ((pDirEntries = readdir(pDir)))
	    {
	      string fileName = pDirEntries->d_name;
	      //cout << __PRETTY_FUNCTION__ << "FileName: " << fileName << endl;
	      if ((fileName.find("Run" + runNumber + "_") != string::npos && (fileName.find("_" + subrunNumber_ + "_")) != string::npos && fileName.find(stationNames_[station]) != string::npos))
		{
		
		  //std::cout << "Run Number " << runNumber << std::endl;
		  cout << __PRETTY_FUNCTION__ << fileName << " station name: " << stationNames_[station] << endl;
		  std::cout << __PRETTY_FUNCTION__ << std::string("Run" + runNumber_ + "_" + subrunNumber_) << std::endl;
		  tmpFilesList.insert(pair<string, string>(stationNames_[station], subDir + "/" + fileName));
		}
	    }
	
	  if (errno)
	    {
	      cout << __PRETTY_FUNCTION__ << "\tReaddir() failure; terminating" << endl;
	      return -1;
	    }
	  closedir(pDir);
	}
      vector<string> files;
      for (unsigned int station = 0; station < stationNames_.size(); station++)
	{
	  pair<multimap<string, string>::iterator, multimap<string, string>::iterator> stationRange;
	  stationRange = tmpFilesList.equal_range(stationNames_[station]);
	  files.clear();
	  for (multimap<string, string>::iterator fileIt = stationRange.first; fileIt != stationRange.second; fileIt++)
	    {
	      files.push_back(fileIt->second);
	    }
	  sort(files.begin(), files.end());
	  for (vector<string>::iterator fileIt = files.begin(); fileIt != files.end(); fileIt++)
	    {
	      filesList_.insert(pair<string, string>(stationNames_[station], *fileIt));
	      cout << __PRETTY_FUNCTION__ << "Using file: " << *fileIt << endl;
	    }
	}
      if (filesList_.size() == 0)
	{
	  cout << __PRETTY_FUNCTION__ << "There are no files, file list is empty -> " << filesList_.size() << endl;
	  exit(-1);
	}
      return 0;
    }
  
    //-----------------------------------------------------------------------
    int FilesMerger::makeStationBuffers(void)
    {
      if (filesList_.size() == 0)
	{
	  cout << __PRETTY_FUNCTION__ << "\tYou need to make the files list first!" << endl;
	  return -1;
	}
      stationBuffers_.clear();
      // Fix: ring buffer; a new run starts an empty cache.
      if (cacheRun_ != runNumber_) { rawCache_.clear(); cacheRun_ = runNumber_; }
      const int curSub = atoi(subrunNumber_.c_str());
      //  for(multimap<string,string>::iterator fileIt=filesList_.begin(); fileIt != filesList_.end(); fileIt++)
      //  {
      //    cout << __PRETTY_FUNCTION__ << fileIt->first << ":" << fileIt->second << endl;
      //  }
      for (unsigned int station = 0; station < stationNames_.size(); station++)
	{
	  pair<multimap<string, string>::iterator, multimap<string, string>::iterator> stationRange;
	  stationRange = filesList_.equal_range(stationNames_[station]);
	  // Fix: already in the ring buffer (read as the previous merge's lookahead)? Reuse it only if the
	  // files' total size on disk still matches (a file still being written when it was cached is re-read).
	  uint64_t diskSize = 0;
	  for (multimap<string, string>::iterator f = stationRange.first; f != stationRange.second; f++)
	    {
	      ifstream sz(f->second.c_str(), ios::binary | ios::ate);
	      if (sz.is_open()) diskSize += (uint64_t)sz.tellg();
	    }
	  if (rawCache_[stationNames_[station]].count(curSub) && rawCache_[stationNames_[station]][curSub].size() == diskSize)
	    {
	      stationBuffers_[stationNames_[station]] = rawCache_[stationNames_[station]][curSub];
	      continue;
	    }
	  string stationBuffer = "";
	  for (multimap<string, string>::iterator fileIt = stationRange.first; fileIt != stationRange.second; fileIt++)
	    {
	      //cout << __PRETTY_FUNCTION__ <<"Station: "<< fileIt->first << "-> File: " << fileIt->second << endl;
	      ifstream file;
	      file.open(fileIt->second.c_str());
	      if (!file.is_open())
		{
		  cout << __PRETTY_FUNCTION__ << "Can't open file: " << fileIt->second.c_str() << endl;
		}
	    
	      std::vector<char> data = std::vector<char>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	      int dataLength = 0;
	    
	      //cout << __PRETTY_FUNCTION__ << stationNames_[station] << " data length: " << data.size() << endl;
	      std::vector<char>::iterator dataIt = data.begin();
	      if (stationNames_[station].find("FER") != string::npos || stationNames_[station].find("fed") != string::npos)
		dataLength = data.size();
	      else
		{
		  unsigned char blockLengthC;
		  int blockLength = -1;						   //Tells you how many 8 bytes words are written in a block
		  int cdatasize = static_cast<int>(data.size()); //To compare blockLength to data.size without type comparison issues
		  while (blockLength != 0 && blockLength < cdatasize)
		    {
		      blockLengthC = *dataIt;
		      blockLength = (int)blockLengthC;
		      //cout << __PRETTY_FUNCTION__ << blockLength << endl;
		      if (blockLength > 0)
			{
			  dataIt += blockLength * sizeof(unsigned long long) + 1;
			  dataLength += blockLength * sizeof(unsigned long long) + 1;
			  //file.seekg(dataLength);
			}
		    }
		}
	      //cout << __PRETTY_FUNCTION__ << stationNames_[station] << " calc length: " << dataLength << endl;
	      file.seekg(0, ios::beg);
	      char *charBuffer = new char[dataLength];
	      //cout << __PRETTY_FUNCTION__ << "Data length: " << dataLength << endl;
	      file.read(charBuffer, dataLength);
	      stationBuffer.append(charBuffer, dataLength);
	      delete[] charBuffer;
	      file.close();
	    }
	  stationBuffers_[stationNames_[station]] = stationBuffer;
	  //    break;
	}

      // Fix: per board, the previous and next subrun files too (empty if missing), through the ring buffer.
      boardBuffers_.clear();
      boardBufferSubs_.clear();
      for (unsigned int station = 0; station < stationNames_.size(); station++)
	{
	  const std::string& name = stationNames_[station];
	  std::map<int,std::string>& cache = rawCache_[name];
	  cache[curSub] = stationBuffers_[name];
	  std::vector<std::string>& bufs = boardBuffers_[name];
	  for (int d = -1; d <= 1; d++)
	    {
	      const int s = curSub + d;
	      boardBufferSubs_[name].push_back(s);
	      if (!cache.count(s))
		{
		  std::string b;
		  if (s >= 1)
		    for (const std::string& f : findStationFiles(name, std::to_string(s)))
		      {
			cout << "[TriggerAlign] reading " << f << endl;
			ifstream in(f.c_str(), ios::binary);
			b.append(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
		      }
		  if (b.empty()) { bufs.push_back(b); continue; }  // missing file: not cached, looked up again next time
		  cache[s] = b;
		}
	      bufs.push_back(cache[s]);
	    }
	  // keep only N-1..N+1
	  for (std::map<int,std::string>::iterator it = cache.begin(); it != cache.end();)
	    if (it->first < curSub - 1 || it->first > curSub + 1) cache.erase(it++); else ++it;
	}
      return 0;
    }
  
    //-----------------------------------------------------------------------
    int FilesMerger::merge(void)
    {
    
      //const bool         	         print_ = false;
      //    const int wrapAround = 1048576; //2^20
      //    const unsigned int maxEvents = -1;
    
      //    const unsigned int maxSeconds = 100;
      //    unsigned char blockLengthC;
      //    int blockLength = -1;
      //string                       runNumber;
      //stringstream runN; runN.str(""); runN << runNumber;
      //    unsigned long long currentTimestamp = 0;
      //    DataDecoder theDataDecoder;
      string stationName;
      //int                	         correction;
      map<string, vector<EventMonicelli *>> stationsEvents;
      map<string, unsigned int> eventCounters;
      std::map<uint32_t, bool> TriggerToRemove;
      uint64_t currentBCO_ = 0; // David
      std::map<int, std::map<uint64_t, PxEvent *>> memory_;
      unsigned char lastSeqId_ = 0;
      for (map<string, string>::iterator buffer = stationBuffers_.begin(); buffer != stationBuffers_.end(); buffer++)
	eventCounters[buffer->first] = 0;
      theRun.reset();
      std::vector<int> stripBco1;
      std::vector<int> stripBco2;
      std::vector<int> stripBco3;
      std::vector<int> currentTrigbco;
      //unsigned int totTrigger;
      int t1396counter = 0;
      ofstream myfile;
      std::string summary = "RunSummary.txt";
      myfile.open(summary);

      // Fix: reference trigger range = FER0's current subrun file; report every board's offset.
      {
	const std::string ref = stationNames_.empty() ? "" : stationNames_[0];
	if (!triggerRange(stationBuffers_[ref], refFirstTrigger_, refLastTrigger_))
	  {
	    cout << __PRETTY_FUNCTION__ << "No triggers in reference board " << ref << ": subrun skipped" << endl;
	    myfile.close();
	    return -1;
	  }
	for (unsigned int s = 0; s < stationNames_.size(); s++)
	  {
	    uint64_t f = 0, l = 0;
	    if (triggerRange(stationBuffers_[stationNames_[s]], f, l))
	      cout << "[TriggerAlign] Run " << runNumber_ << " subrun " << subrunNumber_ << " " << stationNames_[s]
		   << " first " << f << " last " << l << " reference " << ref << " first " << refFirstTrigger_
		   << " last " << refLastTrigger_ << " old-merger shift " << (int64_t)refFirstTrigger_ - (int64_t)f << endl;
	    else
	      cout << "[TriggerAlign] Run " << runNumber_ << " subrun " << subrunNumber_ << " " << stationNames_[s] << " no triggers" << endl;
	  }

	// Counter-offset fix: per board, the constant offset of its trigger counter from FER0's (0 for nearly all boards).
	// FER2-4 count BCO at half FER0's rate (merge() doubles their BCO), so their gaps are doubled too.
	counterOffset_.clear();
	std::map<uint64_t,uint32_t> refTimes;
	triggerTimes(stationBuffers_[ref], refTimes);
	for (unsigned int s = 1; s < stationNames_.size(); s++)
	  {
	    const std::string& name = stationNames_[s];
	    std::map<uint64_t,uint32_t> boardTimes;
	    for (const std::string& b : boardBuffers_[name])
	      triggerTimes(b, boardTimes);
	    if (boardTimes.empty())
	      continue;
	    const unsigned boardScale = (name == "FER2" || name == "FER3" || name == "FER4") ? 2 : 1;
	    unsigned matched = 0, compared = 0;
	    const int64_t off = findCounterOffset(refTimes, 1, boardTimes, boardScale, matched, compared);
	    counterOffset_[name] = off;
	    if (off != 0 || compared < 20 || matched < 0.9 * compared)
	      cout << "[TriggerAlign] Run " << runNumber_ << " subrun " << subrunNumber_ << " " << name
		   << " counter offset " << off << " (" << matched << " of " << compared << " trigger gaps match " << ref << ")" << endl;
	  }

	// Drift fix (low-rate Phase 1b runs 1014-1022): some boards' file numbering runs ahead of or behind FER0's by several
	// files (1014 file 7: FER0 triggers 1236-1517, FER1 687-892, FER2 1854-2313), more than the N-1..N+1 files read above.
	// A board is drifted when its own file has >= 20 triggers, under half of them in FER0's range, and no verified counter
	// offset explains it. Its files up to kDriftSearch away are searched; those holding triggers in FER0's range (and the
	// files between, so the High BCO carry runs file by file) replace its buffers, and the offset is checked again.
	const int curSub = atoi(subrunNumber_.c_str());
	for (unsigned int s = 1; s < stationNames_.size(); s++)
	  {
	    const std::string& name = stationNames_[s];
	    uint64_t f = 0, l = 0;
	    if (!triggerRange(stationBuffers_[name], f, l) || l - f < 20)
	      continue;
	    const int64_t in = std::min<int64_t>(l, refLastTrigger_) - std::max<int64_t>(f, refFirstTrigger_);
	    if (in > 0 && 2 * in >= (int64_t)(l - f))
	      continue;
	    if (counterOffset_.count(name) && counterOffset_[name] != 0)
	      continue;  // a verified constant counter offset (findCounterOffset only returns non-zero offsets that pass)
	    std::map<int,std::string> found;
	    int lo = curSub - 1, hi = curSub + 1;
	    bool covered = false;
	    for (int d = -kDriftSearch; d <= kDriftSearch; d++)
	      {
		const int sub = curSub + d;
		if (sub < 1)
		  continue;
		std::string b;
		for (const std::string& file : findStationFiles(name, std::to_string(sub)))
		  {
		    ifstream fin(file.c_str(), ios::binary);
		    b.append(std::istreambuf_iterator<char>(fin), std::istreambuf_iterator<char>());
		  }
		found[sub] = b;
		uint64_t bf = 0, bl = 0;
		if (triggerRange(b, bf, bl) && std::min<uint64_t>(bl, refLastTrigger_) >= std::max<uint64_t>(bf, refFirstTrigger_))
		  { lo = std::min(lo, sub); hi = std::max(hi, sub); covered = true; }
	      }
	    if (!covered || (lo == curSub - 1 && hi == curSub + 1))
	      {
		cout << "[TriggerAlign] Run " << runNumber_ << " subrun " << subrunNumber_ << " " << name << " drifted: own file triggers "
		     << f << "-" << l << (covered ? ", covered by files N-1..N+1 (already read)" : ", no file within " + std::to_string(kDriftSearch) + " subruns covers " + ref + "'s range") << endl;
		continue;
	      }
	    boardBuffers_[name].clear();
	    boardBufferSubs_[name].clear();
	    std::map<uint64_t,uint32_t> boardTimes;
	    for (int sub = lo; sub <= hi; sub++)
	      {
		boardBuffers_[name].push_back(found[sub]);
		boardBufferSubs_[name].push_back(sub);
		triggerTimes(found[sub], boardTimes);
	      }
	    const unsigned boardScale = (name == "FER2" || name == "FER3" || name == "FER4") ? 2 : 1;
	    unsigned matched = 0, compared = 0;
	    const int64_t off = findCounterOffset(refTimes, 1, boardTimes, boardScale, matched, compared);
	    counterOffset_[name] = off;
	    cout << "[TriggerAlign] Run " << runNumber_ << " subrun " << subrunNumber_ << " " << name << " drifted: own file triggers "
		 << f << "-" << l << "; files " << lo << "-" << hi << " read, counter offset " << off << " (" << matched << " of " << compared
		 << " trigger gaps match " << ref << ")" << endl;
	  }
      }
    
      for (map<string, string>::iterator buffer = stationBuffers_.begin(); buffer != stationBuffers_.end(); buffer++)
	{
	  stationName = buffer->first;
	  const int64_t counterOffset = counterOffset_.count(stationName) ? counterOffset_[stationName] : 0;
	  //	unsigned int bufferPos = 0;
	  //	EventMonicelli *currentEvent = 0;
	  //	unsigned int currentTrigger = 0;
	  //	unsigned int lastTrigger = (unsigned int)-1;
	  //	uint64_t triggerBCO_ = 0;
	  //uint64_t previousTriggerBCO_ = 0;
	  //unsigned int  uniqueTrigger  = 0;
	  //uint64_t 	    HWcurrentBCO_;
	  //uint64_t	    lowBCOHW_;
	  bool printErrorInData = false;
	  //vector<EventMonicelli*>* stationEvents  = 0;
	  stationsEvents[buffer->first] = vector<EventMonicelli *>();
	  //stationEvents = &(stationsEvents[buffer->first]);
	  int station = -1;
	  if (stationName == "FER0")
	    station = 0;
	  else if (stationName == "FER1")
	    station = 1;
	  else if (stationName == "FER2")
	    station = 2;
	  else if (stationName == "FER3")
	    station = 3;
	  else if (stationName == "FER4")
	    station = 4;
	  else
	    {
	      cout << __PRETTY_FUNCTION__ << "\tUnrecognized station name: " << stationName << endl;
	      exit(EXIT_FAILURE);
	    }
	  cout << __PRETTY_FUNCTION__ << "Building events for station name: " << stationName << " which is station #: " << station << endl;
	  if (true && (station == 0 || station == 1 || station == 2 || station == 3|| station == 4))
	    {
	      int dataTriggerDelay = 0; //85;//-0x58; //Time for trigger to reach FPGA
	      int stationDelay = 0; //trigger delay between stations
	      if (station == 0 || station == 1) {
		dataTriggerDelay = 2; 
		stationDelay     = 0; //85;//-0x58; //Time for trigger to reach FPGA
	      }
	      else if (station == 2 || station == 3 || station == 4) {
		dataTriggerDelay = 1; 
		stationDelay     = 4; //85;//-0x58; //Time for trigger to reach FPGA
	      }
	    
	      // Fix: parse this board's previous, current and next subrun files, each with fresh parser state.
	      const std::vector<std::string>& boardBufs = boardBuffers_[stationName];
	      for (size_t ib = 0; ib < boardBufs.size(); ++ib) {
	      const std::string& data = boardBufs[ib];
	      // Timestamp fix: subrun of this buffer ({previous, current, next}) and the High BCO bits it starts with.
	      const int fileSub = boardBufferSubs_[stationName][ib];
	      uint64_t highBco = 0;
	      {
		std::map<int,uint64_t>& ends = highBcoEnd_[stationName];
		std::map<int,uint64_t>::iterator it = ends.lower_bound(fileSub);
		if (it != ends.begin()) { --it; highBco = it->second; }
	      }
	      if (data.size() <= 8) continue;
	      uint32_t word = 0;
	      uint32_t bco = 0;
	      uint32_t previousWord;
	      uint32_t previousBco;
	    
	      uint32_t triggerNumber_ = -1;
	      uint32_t previousTriggerNumber_ = -1;
	    
	      uint64_t veryFirstTrigger_ = 0;
	      bool getout = false;
	      bool isFirstTrigger = true;
	    
	      std::cout << __PRETTY_FUNCTION__ << "File size: " << data.size() << std::endl;
	    
	      int type, dataType;
	    
	      string dataName;
	    
	      unsigned int increment = sizeof(uint64_t);
	      unsigned int offset = 8;
	      int len = data.size();
	    
	      unsigned char seqId;
	    
	      //for ( int i=0; i<len; i+=increment)
	      //for ( int i=offset; i<100;)
	      //	std::cout << data[i] << std::endl;
	      //for (int i = offset; i < 2000;)
	      for (int i = offset; i < len;)
		{
		  if (getout)
		    break;
		  //if((int)triggerNumber_ > 10) break;
		  unsigned char blockLengthC = data[i];
		  unsigned int numberOfQuadWords = (unsigned int)blockLengthC; //*2;
		  //std::cout << "Quad words: " << numberOfQuadWords << " i " << i << " len " << len << " nextI "
		  //		<< i + numberOfQuadWords*8 + 3 << std::endl;
		
		  seqId = data[i + 2];
		  if (!(lastSeqId_ + 1 == seqId ||
			(lastSeqId_ == 255 && seqId == 0)))
		    {
		      std::cout << "Station: " << station << " Missed packet?? " << (unsigned int)lastSeqId_ << " v " << (unsigned int)seqId << std::endl;
		    }
		
		  lastSeqId_ = seqId;
		  //Skip 2 bytes + the byte with number of quads
		  i += 3;
		  for (unsigned int block = 0; block < numberOfQuadWords; block++, i += increment)
		    {
		      previousWord = word;
		      previousBco = bco;
		      word = (((data[i]) & 0xff)) + (((data[i + 1]) & 0xff) << 8) + (((data[i + 2]) & 0xff) << 16) + (((data[i + 3]) & 0xff) << 24);
		      bco = (((data[i + 4]) & 0xff)) + (((data[i + 5]) & 0xff) << 8) + (((data[i + 6]) & 0xff) << 16) + (((data[i + 7]) & 0xff) << 24);
		    
		      type = word & 0xf;
		      dataType = (word >> 4) & 0xf;
		      if (type == 8 && dataType == 0x1)
			dataName = "Low BCO       ";
		      else if (type == 8 && dataType == 0x2)
			dataName = "High BCO      ";
		      else if (type == 8 && dataType == 0xa)
			dataName = "Low trigger   ";
		      else if (type == 8 && dataType == 0xb)
			dataName = "High trigger  ";
		      else if (type == 8 && dataType == 0xc)
			dataName = "Trigger type c";
		      else if (type == 8 && dataType == 0xd)
			dataName = "Trigger type d";
		      else if (type == 8 && dataType == 0xe)
			dataName = "Trigger type e";
		      else if (type == 8 && dataType == 0xf)
			dataName = "Trigger type f";
		      else if ((type & 0x1) == 1)
			dataName = "Strip";
		      else
			dataName = "Unknown type";
		    
		      if (false && dataName != "Strip" && dataName != "Trigger type f")
			cout << i << hex << "--> word: " << word << " bco:" << bco << dec << " name: " << dataName << endl;
		    
		      if ((type & 0x1) == 1) //Strip Hit Data Word
			{
			  if (word == previousWord && bco != previousBco)
			    {
			      cout << i << hex << " ERROR: Data: " << word << " bco: " << bco << " prev bco: " << previousBco << dec << endl;
			      continue;
			    }
			
			  Hit hit;
			
			  hit.data = word;
			  unsigned long long rocType = 1; //Bits 63->60 are the ROC type => 0 pixels 1 strip
			  unsigned long long longStation = station;
			  unsigned long long stripTriggerNumber = 0xfffff; //must be fixed
			  unsigned long long reset = 0x00000000ffffffff;
			
			  hit.data &= reset;
			  hit.data += ((rocType & 0xf) << 60) + ((longStation & 0xf) << 56) + ((stripTriggerNumber & 0xfffff) << 32); //Adding station number to the final merged data
			
			  unsigned long long tmpData = 0;
			  unsigned long long orderedData = 0;
			  int dataSize = sizeof(unsigned long long);
			  for (int byte = 0; byte < dataSize; byte++)
			    {
			      tmpData = ((hit.data >> ((dataSize - byte - 1) * 8)) & 0xff) << (byte * 8);
			      orderedData += tmpData;
			    }
			  hit.data = orderedData;
			  hit.plaq = (word >> 27) & 0x07;
			  hit.cid = (word >> 24) & 0x07;
			  int set = (word >> 12) & 0x1f;
			  int strip = (word >> 17) & 0x0f;
			  hit.bco = (word >> 4) & 0xff;
			  hit.adc = (word >> 1) & 0x7;
			  hit.station = station;
			  hit.row = stib::Stib::SensorStrip(hit.cid, set, strip);
			
			  uint64_t eventBCO   = stationDelay + highBco + (bco & 0xffffff00) + (hit.bco & 0xff);
			  uint64_t generalBCO = stationDelay + highBco + (currentBCO_ & 0xffffffff00000000ULL) + (bco & 0xffffffff);
			
			  uint64_t timeblock[3];
			  timeblock[0] = eventBCO - 0x100;
			  timeblock[1] = eventBCO;
			  timeblock[2] = eventBCO + 0x100;
			
			  int binid = 0;
			  int diff[3];
			  for (int j = 0; j < 3; j++)
			    {
			      diff[j] = generalBCO - timeblock[j];
			      if (abs(diff[j]) < abs(diff[binid]))
				binid = j;
			    }
			
			  //std::cout << "Bin: " << binid << std::endl;
			  eventBCO = timeblock[binid];
			
			  if (binid == 0)
			    stripminus++;
			  if (binid == 1)
			    stripnochange++;
			  if (binid == 2)
			    stripplus++;
			
			  if (station == 2 || station == 3 || station == 4)
			    eventBCO *= 2;
			  PxEvent *event=0;
			  //UNCOMMENT TO SEE THE DATA BCO!!!!!!
			  //UNCOMMENT TO SEE THE DATA BCO!!!!!!
			  //UNCOMMENT TO SEE THE DATA BCO!!!!!!
			  if (false && triggerNumber_ % 10000 == 0)
			    {
			      cout << "[" << __LINE__ << "] EVENT DATA BCO: " << hex << eventBCO << " - "
				   << " generalBCO: " << generalBCO << " Strip: " << hit.bco << dec << endl;
			      //cout << "DATA:" << hex << hit.data << dec << endl;
			    }
			
			  if (memory_[station].find(eventBCO) == memory_[station].end() && memory_[station].find(eventBCO - 1) == memory_[station].end() && memory_[station].find(eventBCO + 1) == memory_[station].end() && memory_[station].find(eventBCO - 2) == memory_[station].end() && memory_[station].find(eventBCO + 2) == memory_[station].end() && memory_[station].find(eventBCO + 3) == memory_[station].end() && memory_[station].find(eventBCO - 3) == memory_[station].end() && memory_[station].find(eventBCO + 4) == memory_[station].end() && memory_[station].find(eventBCO - 4) == memory_[station].end() && memory_[station].find(eventBCO + 5) == memory_[station].end() && memory_[station].find(eventBCO - 5) == memory_[station].end() && memory_[station].find(eventBCO + 6) == memory_[station].end() && memory_[station].find(eventBCO - 6) == memory_[station].end() && memory_[station].find(eventBCO + 7) == memory_[station].end() && memory_[station].find(eventBCO - 7) == memory_[station].end() && memory_[station].find(eventBCO + 8) == memory_[station].end() && memory_[station].find(eventBCO - 8) == memory_[station].end() && memory_[station].find(eventBCO + 9) == memory_[station].end() && memory_[station].find(eventBCO - 9) == memory_[station].end() && memory_[station].find(eventBCO + 10) == memory_[station].end() && memory_[station].find(eventBCO - 10) == memory_[station].end())
			    {
			      memory_[station][eventBCO] = new PxEvent(eventBCO);
			      event = memory_[station][eventBCO];
			    }
			  else
			    {
			      //cout << hex << "!! MATCH -> Delta: " << currentBCO_ - eventBCO << " EventMonicelli(strip) BCO: " << eventBCO << dec << endl;
			      if (memory_[station].find(eventBCO) != memory_[station].end())
				event = memory_[station][eventBCO];
			      else if (memory_[station].find(eventBCO - 1) != memory_[station].end())
				event = memory_[station][eventBCO - 1];
			      else if (memory_[station].find(eventBCO + 1) != memory_[station].end())
				event = memory_[station][eventBCO + 1];
			      else if (memory_[station].find(eventBCO - 2) != memory_[station].end())
				event = memory_[station][eventBCO - 2];
			      else if (memory_[station].find(eventBCO + 2) != memory_[station].end())
				event = memory_[station][eventBCO + 2];
			      else if (memory_[station].find(eventBCO - 3) != memory_[station].end())
				event = memory_[station][eventBCO - 3];
			      else if (memory_[station].find(eventBCO + 3) != memory_[station].end())
				event = memory_[station][eventBCO + 3];
			      else if (memory_[station].find(eventBCO - 4) != memory_[station].end())
				event = memory_[station][eventBCO - 4];
			      else if (memory_[station].find(eventBCO + 4) != memory_[station].end())
				event = memory_[station][eventBCO + 4];
			      else if (memory_[station].find(eventBCO - 5) != memory_[station].end())
				event = memory_[station][eventBCO - 5];
			      else if (memory_[station].find(eventBCO + 5) != memory_[station].end())
				event = memory_[station][eventBCO + 5];
			      else if (memory_[station].find(eventBCO - 6) != memory_[station].end())
				event = memory_[station][eventBCO - 6];
			      else if (memory_[station].find(eventBCO + 6) != memory_[station].end())
				event = memory_[station][eventBCO + 6];
			      else if (memory_[station].find(eventBCO - 7) != memory_[station].end())
				event = memory_[station][eventBCO - 7];
			      else if (memory_[station].find(eventBCO + 7) != memory_[station].end())
				event = memory_[station][eventBCO + 7];
			      else if (memory_[station].find(eventBCO - 8) != memory_[station].end())
				event = memory_[station][eventBCO - 8];
			      else if (memory_[station].find(eventBCO + 8) != memory_[station].end())
				event = memory_[station][eventBCO + 8];
			      else if (memory_[station].find(eventBCO - 9) != memory_[station].end())
				event = memory_[station][eventBCO - 9];
			      else if (memory_[station].find(eventBCO + 9) != memory_[station].end())
				event = memory_[station][eventBCO + 9];
			      else if (memory_[station].find(eventBCO - 10) != memory_[station].end())
				event = memory_[station][eventBCO - 10];
			      else if (memory_[station].find(eventBCO + 10) != memory_[station].end())
				event = memory_[station][eventBCO + 10];
			      //else    cout << "####Not assigned!!!! Station: " << station << endl;
			    }
			  if (event) {
			    event->setRawHit(word);
			    event->setDecodedHit(hit);
			    event->setCurrentBCO(eventBCO);
			  }
			}
		      else if (type == 8)
			{
			  dataType = (word >> 4) & 0xf; // Unnecessary since already done a few lines up????
			  if (dataType == 1)			  // HIGH BCO --- PKA LOW BCO
			    {
			      if (station == 0 || station == 1)
				{
				  highBco = (((uint64_t)((word >> 8) & 0x00ffff)) << 32);
				  std::cout << "[" << __LINE__ << "]"
					    << "Low  bco-> word: " << hex << word << " bco: " << bco << dec << std::endl;
				}
			    }
			  else if (dataType == 2) //HIGH BCO
			    {
			    
			      if (station == 2 || station == 3 || station == 4)
				{
				  highBco = (((uint64_t)((word >> 16) & 0x00ffff)) << 32);
				  // std::cout << "[" << __LINE__ << "]"
				  // 		  << "High bco-> word: " << hex << word << " bco: " << bco << dec << std::endl;
				}
			    }
			  else if (dataType == 0xa) //LOW TRIGGER
			    {
			      previousTriggerNumber_ = triggerNumber_;
			      triggerNumber_ = (word >> 16) & 0xffff;
			      //			    triggerBCO_ = (word >> 8) & 0xff;
			    }
			  else if (dataType == 0xf) //HIGH TRIGGER
			    {
			    
			      triggerNumber_ = ((word >> 8) & 0xffffff);
			      //myfile <<  t1396counter << " " << currentTimestamp << "\n";
			      if (triggerNumber_ - previousTriggerNumber_ > 1)
				{
				  if (printErrorInData)
				    std::cout << __PRETTY_FUNCTION__ << "I skipped some triggers!!!Previous trigger was: " << previousTriggerNumber_ << " while now: " << triggerNumber_ << std::endl;
				  //exit(0);
				}
			    
			      uint64_t eventBCO = stationDelay + (highBco & 0xffffffff00000000ULL) + bco;
			      eventBCO -= dataTriggerDelay;
			    
			      if (station == 2 || station == 3 || station == 4)
				eventBCO *= 2;
			      PxEvent *event = 0;
			      if (false && triggerNumber_ % 10000 == 0)
				{
				  std::cout << "[" << __LINE__ << "] EVENT DATA BCO: " << hex << eventBCO << " - bco: " << bco << " - " << dec << bco << " Trigger number: " << dec << triggerNumber_ << std::endl;
				}
			      // Fix: count from FER0's first trigger; triggers outside FER0's range belong to another subrun.
			      // A board whose counter runs a constant amount ahead of FER0's is first brought onto FER0's count.
			      {
				const int64_t t = (int64_t)triggerNumber_ - counterOffset;
				if (t < (int64_t)refFirstTrigger_ || t > (int64_t)refLastTrigger_)
				  continue;
				triggerNumber_ = (uint32_t)(t - (int64_t)refFirstTrigger_);
			      }
			    
			      if (memory_[station].find(eventBCO) == memory_[station].end() && memory_[station].find(eventBCO - 1) == memory_[station].end() && memory_[station].find(eventBCO + 1) == memory_[station].end() && memory_[station].find(eventBCO - 2) == memory_[station].end() && memory_[station].find(eventBCO + 2) == memory_[station].end() && memory_[station].find(eventBCO + 3) == memory_[station].end() && memory_[station].find(eventBCO - 3) == memory_[station].end() && memory_[station].find(eventBCO + 4) == memory_[station].end() && memory_[station].find(eventBCO - 4) == memory_[station].end() && memory_[station].find(eventBCO + 5) == memory_[station].end() && memory_[station].find(eventBCO - 5) == memory_[station].end() && memory_[station].find(eventBCO + 6) == memory_[station].end() && memory_[station].find(eventBCO - 6) == memory_[station].end() && memory_[station].find(eventBCO + 7) == memory_[station].end() && memory_[station].find(eventBCO - 7) == memory_[station].end() && memory_[station].find(eventBCO + 8) == memory_[station].end() && memory_[station].find(eventBCO - 8) == memory_[station].end() && memory_[station].find(eventBCO + 9) == memory_[station].end() && memory_[station].find(eventBCO - 9) == memory_[station].end() && memory_[station].find(eventBCO + 10) == memory_[station].end() && memory_[station].find(eventBCO - 10) == memory_[station].end())
				{
				  //if(true)   cout << "NO MATCH FOR TRIGGER!!!!!!-> Delta: " << (int) currentBCO_ - (int) eventBCO << " EventMonicelli BCO: " << eventBCO << " Trigger Number: " << triggerNumber_ << " # unmatched: " << ++unmatchedTriggers << endl;
				  memory_[station][eventBCO] = new PxEvent(eventBCO);
				  event = memory_[station][eventBCO];
				}
			      else
				{
				  //cout << hex << "!! MATCH -> Delta: " << eventBCO - currentBCO_ << " -- Trigger number " << triggerNumber_ << " EventMonicelli BCO: " << eventBCO << dec << endl;
				  //extraDelta = (int)eventBCO - currentBCO_;
				  //std::cout << dec << extraDelta << std::endl;
				  //cout << "Matched BCO! For trigger Number " << triggerNumber << endl;
				  if (memory_[station].find(eventBCO) != memory_[station].end())
				    event = memory_[station][eventBCO];
				  else if (memory_[station].find(eventBCO - 1) != memory_[station].end())
				    event = memory_[station][eventBCO - 1];
				  else if (memory_[station].find(eventBCO + 1) != memory_[station].end())
				    event = memory_[station][eventBCO + 1];
				  else if (memory_[station].find(eventBCO - 2) != memory_[station].end())
				    event = memory_[station][eventBCO - 2];
				  else if (memory_[station].find(eventBCO + 2) != memory_[station].end())
				    event = memory_[station][eventBCO + 2];
				  else if (memory_[station].find(eventBCO - 3) != memory_[station].end())
				    event = memory_[station][eventBCO - 3];
				  else if (memory_[station].find(eventBCO + 3) != memory_[station].end())
				    event = memory_[station][eventBCO + 3];
				  else if (memory_[station].find(eventBCO - 4) != memory_[station].end())
				    event = memory_[station][eventBCO - 4];
				  else if (memory_[station].find(eventBCO + 4) != memory_[station].end())
				    event = memory_[station][eventBCO + 4];
				  else if (memory_[station].find(eventBCO - 5) != memory_[station].end())
				    event = memory_[station][eventBCO - 5];
				  else if (memory_[station].find(eventBCO + 5) != memory_[station].end())
				    event = memory_[station][eventBCO + 5];
				  else if (memory_[station].find(eventBCO - 6) != memory_[station].end())
				    event = memory_[station][eventBCO - 6];
				  else if (memory_[station].find(eventBCO + 6) != memory_[station].end())
				    event = memory_[station][eventBCO + 6];
				  else if (memory_[station].find(eventBCO - 7) != memory_[station].end())
				    event = memory_[station][eventBCO - 7];
				  else if (memory_[station].find(eventBCO + 7) != memory_[station].end())
				    event = memory_[station][eventBCO + 7];
				  else if (memory_[station].find(eventBCO - 8) != memory_[station].end())
				    event = memory_[station][eventBCO - 8];
				  else if (memory_[station].find(eventBCO + 8) != memory_[station].end())
				    event = memory_[station][eventBCO + 8];
				  else if (memory_[station].find(eventBCO - 9) != memory_[station].end())
				    event = memory_[station][eventBCO - 9];
				  else if (memory_[station].find(eventBCO + 9) != memory_[station].end())
				    event = memory_[station][eventBCO + 9];
				  else if (memory_[station].find(eventBCO - 10) != memory_[station].end())
				    event = memory_[station][eventBCO - 10];
				  else if (memory_[station].find(eventBCO + 10) != memory_[station].end())
				    event = memory_[station][eventBCO + 10];
				  //else    cout << "####Not assigned!!!! Station: " << station << endl;
				}
			  
			      if (event) {
				event->setTriggerEventBCO(eventBCO);
				event->setTriggerBCO(eventBCO);
				event->setTriggerNumber(triggerNumber_);
				event->addTriggerNumber(station, triggerNumber_);
				event->setCurrentBCO(eventBCO);
			      }
			    }
			}
		    
		    } //END of BLOCK
		}
	      cout << "If station 0, 1, 2 or 3 must match  Last Trigger #: " << dec << triggerNumber_ << "-------------" << endl;
	      highBcoEnd_[stationName][fileSub] = highBco;  // timestamp fix: carried into the next subrun file
	      } // end of loop over the board's subrun files
	      //cout << " Number of unmatched triggers: " << dec << unmatchedTriggers << endl;
	    }
	}
    
      EventMonicelli *currentEvent = 0;
      //int k                 = 1;
      for (unsigned int s = 0; s < stationNames_.size(); s++)
	for (std::map<uint64_t, PxEvent *>::iterator it = memory_[s].begin(); it != memory_[s].end(); it++)
	  {
	    if (it->second->getTriggerNumber() != -1) //  &&  TriggerToRemove.find(it->second->getTriggerNumber())!=TriggerToRemove.end())
	      {
		PxEvent &anEvent = *(it->second);
		//for(unsigned int b=0; b<anEvent.getNumberOfHits(); b++,k++)
		//{
		// if(k>0 && k<100)
		// {
		//	 std::cout << __PRETTY_FUNCTION__ << "Station: " << anEvent.getDecodedHit(1).station  << " monicelli trigger number:  " << anEvent.getTriggerNumber() << " BCO: " << anEvent.getBCONumber() << std::endl;
		// }
		//}
		anEvent.addTriggerNumberToHits();
		//cout << "Trigger number: " << anEvent.getTriggerNumber() << " Number of triggers: " << anEvent.getNumberOfTriggers() << endl;
		anEvent.printTriggerInfo();
		currentEvent = &theRun.getEvent(anEvent.getTriggerNumber());
		//currentEvent->setTimestamp(currentTimestamp);
		currentEvent->setTriggerNumber(anEvent.getTriggerNumber());
		//	  currentEvent->setHardwareTriggerNumber(anEvent.getTriggerNumber());
		if ((int)currentEvent->getCurrentBCONumber() == -1)
		  currentEvent->setCurrentBCONumber(it->first);
		for (unsigned int e = 0; e < anEvent.getNumberOfHits(); e++)
		  {
		    currentEvent->addHit(anEvent.getDecodedHit(e));
		  }
	      }
	    delete it->second;
	  }
      memory_.clear();
      cout << __PRETTY_FUNCTION__ << "Done! Total number of events: " << theRun.getNumberOfEvents() << endl;
      //ofstream myfile;
    
      //std::string summary = "RunSummary.txt";
      //myfile.open (summary);
      //myfile << "Run number: " << runNumber << "\n";
      myfile << "END\n";
      myfile << "Total number of events: " << theRun.getNumberOfEvents() << "\n";
      myfile << "Total number of triggers: " << t1396counter << "\n";
      myfile.close();
    
      return 0;
    }
  
    //-----------------------------------------------------------------------
    // Fix (2026-11-24): files of one board for another subrun of the same run, sorted.
    std::vector<std::string> FilesMerger::findStationFiles(const std::string& station, const std::string& subrun)
    {
      std::vector<std::string> files;
      const std::string subDir = dir_ + "OtsData/";
      DIR* pDir = opendir(subDir.c_str());
      if (!pDir) return files;
      struct dirent* e;
      while ((e = readdir(pDir)))
	{
	  std::string fileName = e->d_name;
	  if (fileName.find("Run" + runNumber_ + "_") != string::npos && fileName.find("_" + subrun + "_") != string::npos
	      && fileName.find(station) != string::npos)
	    files.push_back(subDir + "/" + fileName);
	}
      closedir(pDir);
      sort(files.begin(), files.end());
      return files;
    }

    //-----------------------------------------------------------------------
    // Fix (2026-11-24): first and last absolute trigger number (type 8 / 0xf words) in one board's data.
    bool FilesMerger::triggerRange(const std::string& data, uint64_t& first, uint64_t& last)
    {
      bool found = false;
      const int len = data.size();
      for (int i = 8; i < len;)
	{
	  unsigned int nq = (unsigned char)data[i];
	  i += 3;
	  for (unsigned int q = 0; q < nq && i + 8 <= len; q++, i += 8)
	    {
	      uint32_t word = (data[i] & 0xff) + ((data[i + 1] & 0xff) << 8) + ((data[i + 2] & 0xff) << 16) + ((uint32_t)(data[i + 3] & 0xff) << 24);
	      if ((word & 0xf) == 8 && ((word >> 4) & 0xf) == 0xf)
		{
		  uint64_t t = (word >> 8) & 0xffffff;
		  if (!found) first = t;
		  last = t;
		  found = true;
		}
	    }
	}
      return found;
    }

    //-----------------------------------------------------------------------
    // Counter-offset fix (2026-11-30): absolute trigger number -> low 32 BCO bits of its trigger word, added to times.
    void FilesMerger::triggerTimes(const std::string& data, std::map<uint64_t,uint32_t>& times)
    {
      const int len = data.size();
      for (int i = 8; i < len;)
	{
	  unsigned int nq = (unsigned char)data[i];
	  i += 3;
	  for (unsigned int q = 0; q < nq && i + 8 <= len; q++, i += 8)
	    {
	      uint32_t word = (data[i] & 0xff) + ((data[i + 1] & 0xff) << 8) + ((data[i + 2] & 0xff) << 16) + ((uint32_t)(data[i + 3] & 0xff) << 24);
	      if ((word & 0xf) == 8 && ((word >> 4) & 0xf) == 0xf)
		{
		  uint32_t bco = (data[i + 4] & 0xff) + ((data[i + 5] & 0xff) << 8) + ((data[i + 6] & 0xff) << 16) + ((uint32_t)(data[i + 7] & 0xff) << 24);
		  times[(word >> 8) & 0xffffff] = bco;
		}
	    }
	}
    }

    //-----------------------------------------------------------------------
    // Counter-offset fix (2026-11-30): offset C of a board's trigger counter from the reference's, found from the time gaps
    // between consecutive triggers (independent of station delays and the High BCO bits): gap(ref, t) must equal gap(board, t + C)
    // within kTol ticks (seen: within +-2). C = 0 is kept when it matches; otherwise candidates come from a vote over reference
    // gaps and the best is accepted only if it matches too. matched / compared: gaps of the result (compared 0: no verdict, C = 0).
    int64_t FilesMerger::findCounterOffset(const std::map<uint64_t,uint32_t>& ref, unsigned refScale,
					   const std::map<uint64_t,uint32_t>& board, unsigned boardScale,
					   unsigned& matched, unsigned& compared)
    {
      const int64_t  kTol = 3;           // gap tolerance, reference BCO ticks
      const unsigned kMinCompared = 20;  // gaps needed for a verdict
      const double   kMinShare = 0.9;    // share of gaps that must match
      const unsigned kVoteSample = 300, kMaxCandidatesPerGap = 50;
      std::map<uint64_t,int64_t> refGaps, boardGaps;
      for (std::map<uint64_t,uint32_t>::const_iterator it = ref.begin(); it != ref.end(); ++it)
	{
	  std::map<uint64_t,uint32_t>::const_iterator nx = ref.find(it->first + 1);
	  if (nx != ref.end()) refGaps[it->first] = (int64_t)(uint32_t)(nx->second - it->second) * refScale;
	}
      for (std::map<uint64_t,uint32_t>::const_iterator it = board.begin(); it != board.end(); ++it)
	{
	  std::map<uint64_t,uint32_t>::const_iterator nx = board.find(it->first + 1);
	  if (nx != board.end()) boardGaps[it->first] = (int64_t)(uint32_t)(nx->second - it->second) * boardScale;
	}
      auto score = [&](int64_t c, unsigned& m, unsigned& n) {
	m = n = 0;
	for (std::map<uint64_t,int64_t>::const_iterator it = refGaps.begin(); it != refGaps.end(); ++it)
	  {
	    if ((int64_t)it->first + c < 0) continue;
	    std::map<uint64_t,int64_t>::const_iterator b = boardGaps.find(it->first + c);
	    if (b == boardGaps.end()) continue;
	    n++;
	    if (std::llabs(it->second - b->second) <= kTol) m++;
	  }
      };
      auto good = [&](unsigned m, unsigned n) { return n >= kMinCompared && m >= kMinShare * n; };
      score(0, matched, compared);
      if (good(matched, compared) || refGaps.empty() || boardGaps.empty())
	return 0;
      // vote: board triggers whose gap equals a reference gap (within kTol), for a sample of reference gaps
      std::vector<std::pair<int64_t,uint64_t> > byGap;
      for (std::map<uint64_t,int64_t>::const_iterator it = boardGaps.begin(); it != boardGaps.end(); ++it)
	byGap.push_back(std::make_pair(it->second, it->first));
      std::sort(byGap.begin(), byGap.end());
      std::map<int64_t,unsigned> votes;
      unsigned sampled = 0;
      for (std::map<uint64_t,int64_t>::const_iterator it = refGaps.begin(); it != refGaps.end() && sampled < kVoteSample; ++it, ++sampled)
	{
	  std::vector<std::pair<int64_t,uint64_t> >::iterator lo =
	    std::lower_bound(byGap.begin(), byGap.end(), std::make_pair(it->second - kTol, (uint64_t)0));
	  std::vector<std::pair<int64_t,uint64_t> >::iterator hi =
	    std::upper_bound(byGap.begin(), byGap.end(), std::make_pair(it->second + kTol, (uint64_t)-1));
	  if (hi - lo > (long)kMaxCandidatesPerGap) continue;  // gap too common to tell
	  for (; lo != hi; ++lo) votes[(int64_t)lo->second - (int64_t)it->first]++;
	}
      int64_t best = 0; unsigned bestVotes = 0;
      for (std::map<int64_t,unsigned>::const_iterator v = votes.begin(); v != votes.end(); ++v)
	if (v->second > bestVotes) { best = v->first; bestVotes = v->second; }
      unsigned m = 0, n = 0;
      if (bestVotes > 0) score(best, m, n);
      if (best != 0 && good(m, n)) { matched = m; compared = n; return best; }
      return 0;  // no better offset: keep the counters as they are (matched / compared still describe C = 0)
    }

    //-----------------------------------------------------------------------
    int FilesMerger::writeMergedFiles(string filesDirectory, string fileName)
    {
      if (theRun.getNumberOfEvents() == 0)
	{
	  cout << __PRETTY_FUNCTION__ << "There are no events in this run!" << endl;
	  return -1;
	}
      //std::cout << "Run Number " << runNumber << std::endl;
      if (fileName == "")
	fileName = "Run" + runNumber_ + "_" + subrunNumber_ + ".dat";
      cout << "[" << __LINE__ << "]" << __PRETTY_FUNCTION__ << " Saving events in file: " << filesDirectory + fileName << endl;
    
      ofstream outFile((filesDirectory + fileName).c_str(), ios::binary);
      const uint64_t ones = -1;
      uint64_t triggerNumber;
      //    uint64_t timestamp;
      uint64_t data;
      uint64_t bco;
      for (map<unsigned int, EventMonicelli>::iterator eventsIt = theRun.getEvents().begin(); eventsIt != theRun.getEvents().end(); eventsIt++)
	{
	  outFile.write((char *)&ones, sizeof(uint64_t));
	  triggerNumber = eventsIt->second.getTriggerNumber();
	  bco           = eventsIt->second.getCurrentBCONumber();
	  outFile.write((char *)&triggerNumber, sizeof(uint64_t));
	  outFile.write((char *)&bco,           sizeof(uint64_t));
	  //if(triggerNumber < 100)
	  //	std::cout << "[" << __LINE__ << "] Trigger: " << dec << triggerNumber << " bco: " << hex << bco << dec << std::endl;
	  for (unsigned int hit = 0; hit < eventsIt->second.getNumberOfHits(); hit++)
	    {
	      data = eventsIt->second.getHit(hit).data;
	      outFile.write((char *)&data, sizeof(uint64_t));
	    }
	}
    
      outFile.close();
    
      return 0;
    }
  
    //-----------------------------------------------------------------------
    int FilesMerger::readMergedFiles(string fileName)
    {
      int maxNumberOfEvents = 10; //Irene, before it was 30
      cout << __PRETTY_FUNCTION__ << "\tReading file: " << fileName << endl;
      //Reading the file
      // 8 Bytes: all 1's
      // 8 Bytes: time stamp in computer seconds
      // All hits in event
      // the high byte reserved bits (63:56) indicate station number
      // the low 7 bytes of hit quad word are saved (55:0)
      //Quad Word:
      //reserved(63:52) | trigger number(51:32) | plaquette(31:29) | data0/debug1(28) | chipid(27:23) | row(22:16) | col(15:10) | pulseheight(9:0)
      bool writeOutFile = true;
      ofstream outputFile;
      if (writeOutFile)
	{
	  string outFileName = fileName;
	  outputFile.open(outFileName.replace(outFileName.find(".dat"), 4, ".txt").c_str());
	}
    
      bool timeStamp = false;
      uint64_t ones = -1;
      uint64_t data;
      unsigned int uniqueTrigger = 0;
    
      theRun.reset();
    
      ifstream inFile(fileName.c_str(), ios::binary);
      if (!inFile.is_open())
	{
	  cout << "Can't open file: " << fileName << endl;
	  return -1;
	}
      EventMonicelli anEvent;
      DataDecoder theDataDecoder;
    
      while (!inFile.eof())
	{
	  inFile.read((char *)(&data), sizeof(uint64_t));
	  cout << "Data: " << (data >> 32) << (data & 0xffffffff) << endl;
	  if (data == ones)
	    {
	      outputFile << "fffffffffffffffffffffffffffffffffffff" << endl;
	      timeStamp = true;
	      continue;
	    }
	  if (timeStamp || inFile.eof())
	    {
	      ++uniqueTrigger;
	      theDataDecoder.setTimestamp(data);
	      anEvent.setTimestamp(theDataDecoder.getTimestamp());
	      outputFile << dec << "Time: " << (data >> 32) << (data & 0xffffffff) << endl;
	      timeStamp = false;
	      //MP 01/14/2018
	      //if(true)
	      if (anEvent.getNumberOfHits() != 0)
		{
		  cout << __PRETTY_FUNCTION__ << "New event " << uniqueTrigger << " nHits =  " << anEvent.getNumberOfHits() << endl;
		  theRun.addEvent(anEvent);
		  anEvent.reset();
		  if (theRun.getNumberOfEvents() >= (unsigned int)maxNumberOfEvents)
		    break;
		}
	    }
	  else
	    {
	      theDataDecoder.setData(data);
	      if (theDataDecoder.isData())
		{
		  anEvent.setTriggerNumber(theDataDecoder.decodeTrigger());
		  //	      anEvent.setTriggerNumber(uniqueTrigger);
		  //	      anEvent.setHardwareTriggerNumber(theDataDecoder.decodeTrigger());
		  cout << __PRETTY_FUNCTION__ << "Trigger number: " << theDataDecoder.decodeTrigger() << endl;
		  cout << __PRETTY_FUNCTION__
		       << "data " << setw(8) << setfill('0') << hex
		       << ((data >> 32) & 0xffffffff)
		       << setw(8) << setfill('0')
		       << (data & 0xffffffff) << dec
		       << endl;
		  anEvent.addHit(theDataDecoder.decodeHit());
		  if (writeOutFile)
		    {
		      Hit tmpHit = theDataDecoder.decodeHit();
		      outputFile << dec
				 << "data: "
				 << setw(8) << setfill('0')
				 << ((data >> 32) & 0xffffffff)
				 << setw(8) << setfill('0')
				 << (data & 0xffffffff)
			//			     << " trig: "      << anEvent.getHardwareTriggerNumber()
				 << " trig: " << anEvent.getTriggerNumber()
				 << " station: " << tmpHit.station
				 << " plaq: " << tmpHit.plaq
				 << " chip: " << tmpHit.cid
				 << " row: " << tmpHit.row
				 << " col: " << tmpHit.col
				 << " adc: " << tmpHit.adc
				 << endl;
		    }
		}
	    }
	}
      inFile.close();
    
      if (writeOutFile)
	{
	  outputFile.close();
	}
      cout << __PRETTY_FUNCTION__ << "Final number of events: " << theRun.getNumberOfEvents() << endl;
      return 0;
    }
  
    //-----------------------------------------------------------------------
    int FilesMerger::readStationBuffers(void)
    {
      //Reading the file
      // 1 Byte (unsigend char) = Number of 8 bytes words in the following block (max 183)
      // 8 Bytes: the first word in a block is the time stamp in computer seconds
      // 8 Bytes * nWords in a block-1: hits
      unsigned char blockLengthC;
      int blockLength = -1;
      long long data;
      int trig;
      unsigned long long orderedData = 0;
      unsigned long long timeStamp;
    
      bool writeOutFile = true;
    
      ofstream outputFile;
      if (writeOutFile)
	{
	  outputFile.open("summary.txt");
	}
    
      DataDecoder theDataDecoder;
      Hit tmpHit;
      Status tmpStatus;
      struct tm *timeinfo;
      for (map<string, string>::iterator buffer = stationBuffers_.begin(); buffer != stationBuffers_.end(); buffer++)
	{
	  unsigned int bufferPos = 0;
	  //      for(unsigned int a=0; a<20; a++){
	  //        cout << __PRETTY_FUNCTION__ << hex << "Single: " << (unsigned int)buffer->second[a] << endl;
	  //      }
	  while (bufferPos < buffer->second.size())
	    {
	      //    for(int f=0; f<100; f++){
	      if (writeOutFile)
		{
		  outputFile << "-----------------------------------------------" << endl;
		}
	      blockLengthC = buffer->second[bufferPos];
	      bufferPos += sizeof(char);
	      blockLength = (int)blockLengthC;
	      if (writeOutFile)
		{
		  outputFile << dec << blockLength << endl;
		}
	      data = 0;
	      for (int nWords = 0; nWords < blockLength; nWords++)
		{
		  //	cout << __PRETTY_FUNCTION__ << "Buffer pos: " << bufferPos << endl;
		  if (nWords == 0)
		    {
		      theDataDecoder.setTimestamp(buffer->second.substr(bufferPos, sizeof(unsigned long long)));
		      timeStamp = theDataDecoder.getTimestamp();
		    
		      timeinfo = localtime((time_t *)(&timeStamp));
		      if (writeOutFile)
			{
			  outputFile << dec << "Time: " << (timeStamp >> 32) << (timeStamp & 0xffffffff)
				     << " which correspond to: " << asctime(timeinfo)
				     << "--- Packet number: " << theDataDecoder.getPacketNumber()
				     << endl;
			}
		    }
		  else
		    {
		      theDataDecoder.setData(buffer->second.substr(bufferPos, sizeof(unsigned long long)));
		      if (theDataDecoder.isData())
			{
			  data = theDataDecoder.getData();
			  tmpHit = theDataDecoder.decodeHit();
			  trig = theDataDecoder.decodeTrigger();
			  if (writeOutFile)
			    {
			      outputFile
				<< hex
				<< "data: "
				<< setw(8) << setfill('0')
				<< ((data >> 32) & 0xffffffff)
				<< setw(8) << setfill('0')
				<< (data & 0xffffffff)
				<< " ordered:"
				<< setw(8) << setfill('0')
				<< ((orderedData >> 32) & 0xffffffff)
				<< setw(8) << setfill('0')
				<< (orderedData & 0xffffffff)
				<< dec
				<< " Block: " << setw(3) << blockLength
				<< " Time: " << (timeStamp >> 32) << (timeStamp & 0xffffffff)
				<< " trig: " << setw(3) << trig
				<< " row: " << setw(2) << tmpHit.row
				<< " col: " << setw(2) << tmpHit.col
				<< " chip: " << tmpHit.cid
				<< " plaq: " << tmpHit.plaq
				<< " adc: " << setw(3) << tmpHit.adc
				<< " station: " << tmpHit.station
				<< endl;
			    }
			}
		      else
			{
			  data = theDataDecoder.getData();
			  tmpStatus = theDataDecoder.decodeStatus();
			  if (writeOutFile)
			    {
			      outputFile
				<< "Data: " << std::hex << (tmpStatus.data >> 32) << (tmpStatus.data & 0xffffffff) << std::dec
				<< " error : " << tmpStatus.error
				<< " repErr: " << tmpStatus.repErr
				<< " tokenInError: " << tmpStatus.tokenInError
				<< " tokenOutError: " << tmpStatus.tokenOutError
				<< " stError: " << tmpStatus.stError
				<< " plaquette: " << tmpStatus.plaquette
				<< " tokenIn: " << tmpStatus.tokenIn
				<< " tokenOut: " << tmpStatus.tokenOut
				<< " trigger: " << tmpStatus.trigger
				<< " ultraBlack: " << tmpStatus.ultraBlack
				<< endl;
			    }
			}
		    }
		  bufferPos += sizeof(unsigned long long);
		}
	    }
	
	  if (writeOutFile)
	    {
	      outputFile.close();
	    }
	
	  break;
	}
    
      return 0;
    }
  
    //-----------------------------------------------------------------------
    int FilesMerger::readFile(void)
    {
      //Reading the file
      // 1 Byte (unsigend char) = Number of 8 bytes words in the following block (max 183)
      // 8 Bytes: the first word in a block is the time stamp in computer seconds
      // 8 Bytes * nWords in a block-1: hits
      // All hits in event
      // the high byte reserved bits (63:56)
      // the low 7 bytes of hit quad word are saved (55:0)
      // Quad Word:
      // reserved(63:52) | trigger number(51:32) | plaquette(31:29) | data0/debug1(28) | chipid(27:23) | row(22:16) | col(15:10) | pulseheight(9:0)
      struct Hit
      {
	int detId;
	int station;
	int plaq;
	int cid;
	int row;
	int col;
	int adc;
      };
      unsigned char blockLengthC;
      int blockLength = -1;
      long long data;
      int dataSize = 8;
      //int                dataDebug;
      int trig;
      unsigned long long orderedData = 0;
      unsigned long long tmpData;
      long long timeStamp = 0;
      bool writeOutFile = true;
    
      ofstream outputFile;
      if (writeOutFile)
	{
	  outputFile.open("summary1.txt");
	}
    
      Hit tmpHit;
      ifstream file("test1.dat");
      if (!file.is_open())
	{
	  cout << __PRETTY_FUNCTION__ << "Can't open file test1.dat" << endl;
	  return -1;
	}
    
      while (!file.eof() && blockLength != 0)
	{
	  //  for(int f=0; f<100; f++){
	  if (writeOutFile)
	    {
	      outputFile << "-----------------------------------------------" << endl;
	    }
	  file.read((char *)&blockLengthC, sizeof(char));
	  blockLength = (int)blockLengthC;
	  if (writeOutFile)
	    {
	      outputFile << dec << blockLength << endl;
	    }
	  for (int nWords = 0; nWords < blockLength; nWords++)
	    {
	      file.read((char *)&data, sizeof(unsigned long long));
	      if (nWords == 0)
		{
		  timeStamp = data;
		  if (writeOutFile)
		    {
		      //	    outputFile << dec << "Time: " << (timeStamp >> 32) << (timeStamp & 0xffffffff) << endl;
		    }
		}
	      else
		{
		  orderedData = 0;
		  for (int byte = 0; byte < dataSize; byte++)
		    {
		      tmpData = ((data >> ((dataSize - byte - 1) * 8)) & 0xff) << (byte * 8);
		      orderedData += tmpData;
		    }
		  tmpHit.adc = orderedData & 0x3ff;
		  tmpHit.col = (orderedData >> 10) & 0x3f;
		  tmpHit.row = (orderedData >> 16) & 0x7f;
		  tmpHit.cid = (orderedData >> 23) & 0xf;
		  //dataDebug     = (orderedData >> 28) & 0x1;
		  tmpHit.plaq = (orderedData >> 29) & 0x7;
		  trig = (orderedData >> 32) & 0xfffff;
		  tmpHit.station = (orderedData >> 56) & 0xf;
		  if (writeOutFile)
		    {
		      outputFile
			//		   << hex
			//		   << "data: "
			//		   << setw(8) << setfill('0')
			//		   << ((data>>32) & 0xffffffff)
			//		   << setw(8) << setfill('0')
			//		   << (data & 0xffffffff)
			//		   << " ordered:"
			//		   << setw(8) << setfill('0')
			//		   << ((orderedData>>32) & 0xffffffff)
			//		   << setw(8) << setfill('0')
			//		   << (orderedData & 0xffffffff)
			<< dec
			<< "Block: " << setw(3) << blockLength
			<< " Time: " << (timeStamp >> 32) << (timeStamp & 0xffffffff)
			<< " trig: " << setw(3) << trig
			<< " row: " << setw(2) << tmpHit.row
			<< " col: " << setw(2) << tmpHit.col
			<< " chip: " << tmpHit.cid
			<< " plaq: " << tmpHit.plaq
			<< " adc: " << setw(3) << tmpHit.adc
			<< " station: " << tmpHit.station
			<< endl;
		    }
		}
	    }
	}
      if (writeOutFile)
	{
	  outputFile.close();
	}
      return 0;
    }
  
    //-----------------------------------------------------------------------
    std::string FilesMerger::BitString(const std::vector<uint32_t> &cData, uint32_t pOffset, uint32_t pWidth)
    {
      std::ostringstream os;
    
      for (uint32_t i = 0; i < pWidth; ++i)
	{
	  uint32_t pos = i + pOffset;
	  uint32_t cWordP = pos / 32;
	  uint32_t cBitP = pos % 32;
	
	  if (cWordP >= cData.size())
	    break;
	
	  //os << ((cbcData[cByteP] & ( 1 << ( 7 - cBitP ) ))?"1":"0");
	  os << ((cData[cWordP] >> (31 - cBitP)) & 0x1);
	}
    
      return os.str();
    }
  
    uint64_t FilesMerger::mortonEncode(uint32_t pEvenWord, uint32_t pOddWord)
    {
    
      // this method is specific to the d19c Firmware as it spits out the data
      // sensor by sensor, so even channels first and then odd channels
      // the process is called morton encoding and the code comes from here:
      // https://stackoverflow.com/questions/22101273/how-to-combine-two-16bit-words-into-one-32bit-word-bit-by-bit-efficiently
      //
      uint64_t A, B;
      A = ((pOddWord & 0x00000000FFFF0000ull) << 16) | (pOddWord & 0x000000000000FFFFull);
      A = ((A & 0x0000FF000000FF00ull) << 8) | (A & 0x000000FF000000FFull);
      A = ((A & 0xF0F0F0F0F0F0F0F0ull) << 4) | (A & 0x0F0F0F0F0F0F0F0Full);
      A = ((A & 0xCCCCCCCCCCCCCCCCull) << 2) | (A & 0x0333333333333333ull);
      A = ((A & 0xAAAAAAAAAAAAAAAAull) << 1) | (A & 0x5555555555555555ull);
    
      B = ((pEvenWord & 0x00000000FFFF0000ull) << 16) | (pEvenWord & 0x000000000000FFFFull);
      B = ((B & 0x0000FF000000FF00ull) << 8) | (B & 0x000000FF000000FFull);
      B = ((B & 0xF0F0F0F0F0F0F0F0ull) << 4) | (B & 0x0F0F0F0F0F0F0F0Full);
      B = ((B & 0xCCCCCCCCCCCCCCCCull) << 2) | (B & 0x0333333333333333ull);
      B = ((B & 0xAAAAAAAAAAAAAAAAull) << 1) | (B & 0x5555555555555555ull);
    
      uint64_t cResultWord = A | (B << 1);
      return cResultWord;
    }
  
    void FilesMerger::printWord(uint32_t w)
    {
      for (unsigned int i = 0; i < 32; ++i)
	{
	  printf("%d ", ((w << i) & 0x80000000) >> 31);
	}
      std::cout << std::bitset<32>(w) << std::endl;
      printf("\n");
    }
  
    void FilesMerger::printWord(unsigned long long w)
    {
      for (unsigned int i = 0; i < 64; ++i)
	{
	  printf("%llu ", ((w << i) & 0x80000000) >> 63);
	}
      printf("\n");
    }
  
    uint32_t FilesMerger::reverseWord(uint32_t w)
    {
    
      uint32_t r = w; // r will be reversed bits of w; first get LSB of w
      int s = 32 - 1; // extra shift needed at end
    
      for (w >>= 1; w; w >>= 1)
	{
	  r <<= 1;
	  r |= w & 1;
	  s--;
	}
      r <<= s; // shift when w's highest bits are zero
    
      return r;
    }

  } // end namespace merger
  
} // end namespace ssd

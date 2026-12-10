////////////////////////////////////////////////////////////////////////
// \file    SRHeader.h
////////////////////////////////////////////////////////////////////////
#ifndef SRHEADER_H
#define SRHEADER_H

#include <stdint.h>

namespace caf
{
  /// Header representing overview information for the current event/spill
  class SRHeader
  {
  public:
    SRHeader();
    ~SRHeader();

    unsigned int   run;       ///< run number
    unsigned int   subrun;    ///< subrun number
    unsigned int   evt;       ///< ART event number
    uint32_t timestamp;
    float  intensity;
    float  momentum;
    float  gcp5, gcp5iFix;
    float  gcp6, gcp6iFix;
    float  tbccdi, tbccdo;
    float  mt6ca1, mt6ca2, mt6ca3;

    int    spillstatus;       ///< Was spill marked good, bad, questions, etc.? See SpillQuality.h for enumeration 
    bool   ismc;

    // time sync of the spill, from the RawDataUnpacker's SyncQuality (raw:TimeSync); per event see SREventQual
    bool     hassyncinfo;      ///< the spill has a time-sync record (false: older files, MC)
    bool     synccomplete;     ///< no loss flag (SyncQuality::isComplete): nothing left out or unplaced; also true for TRB3ToNeighbour (no events)
    uint32_t syncflags;        ///< SyncQuality flag word: what was met, repaired or lost (DataQuality/SyncQuality.h)
    uint32_t notsynceddets;    ///< detectors with no readout in this spill's events: bit (1 << emph::geo::DetectorType)
    uint32_t syncdegradeddets; ///< detectors partly missing or degraded somewhere in this spill

    void setDefault();
  };

} // end namespace

#endif // SRHEADER_H

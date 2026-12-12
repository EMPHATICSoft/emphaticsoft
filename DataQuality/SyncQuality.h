////////////////////////////////////////////////////////////////////////
/// \brief   Time-sync quality of one spill (subrun), written by the
///          RawDataUnpacker as a subrun product ("raw", "TimeSync").
///          Flags say which time-sync problems were met and whether they
///          were repaired or cost data; per board: where its data came
///          from and how many events matched.
////////////////////////////////////////////////////////////////////////
#ifndef SYNCQUALITY_H
#define SYNCQUALITY_H

#include <vector>
#include <cstdint>
#include <iostream>

namespace emph {
namespace dq {

  class BoardSync {
  public:
    BoardSync();
    ~BoardSync() {};

    uint32_t fragId;     ///< board (fragment id); the SSDs are 773
    int32_t  fileOffsetFrom; ///< file this board's data in this subrun's events came from: 0 own subrun, -1 previous, +1 next (misfiled TRB3, kTRB3FromNeighbour); SSDs with kSSDFromRun: SSD file number of the chosen segment's first event minus the subrun (version 10: fileOffset)
    int32_t  fileOffsetTo;   ///< subrun whose events use this board's data from this subrun's file: 0 this one, +1 next, -1 previous (kTRB3ToNeighbour; version 11)
    uint32_t nEvents;    ///< events in the spill (without the spill-start marker)
    uint32_t nMatched;   ///< events matched to the grandfather after calibration
    uint32_t nResets;    ///< mid-spill board resets (CAEN); blocks not placed count in nUnpinned
    uint32_t nUnpinned;  ///< CAEN: blocks not placed on the triggers (~1 ms from the readout PC clock, or not at all if the resets weren't repaired), plus stretches whose time tag is off the triggers
    bool     isSeeded;   ///< start offset/drift from the gap seed (the grandfather counts as seeded)
    bool     isUsed;     ///< in the events (false: left out, not synced)
    uint32_t detectors;  ///< detectors this board reads out: bit (1 << emph::geo::DetectorType), from the channel map

    friend std::ostream& operator << (std::ostream& o, const BoardSync& b);
  };

  class SyncQuality {
  public:
    SyncQuality();
    ~SyncQuality() {};

    enum Flag : uint32_t {
      // repaired: the data are fine
      kCAENWrapped         = 1 << 0, ///< CAEN 31-bit trigger time tag wrapped in the spill, unwrapped (exact)
      kCAENReset           = 1 << 1, ///< CAEN board(s) reset mid-spill; blocks after a reset placed by the readout PC clock, then on a CAEN board without resets
      kTRB3FromNeighbour   = 1 << 2, ///< TRB3 data of this spill taken from the previous/next subrun's file (DAQ misfiling)
      kGrandfatherReplaced = 1 << 3, ///< board with most events failed the seed, another board is the reference
      kSeedFailed          = 1 << 4, ///< a board didn't seed; its matching started from offset 0, drift 0
      // data lost or degraded
      kCAENResetUnpinned   = 1 << 5, ///< CAEN data not placed on the triggers: blocks after a reset (~1 ms, or the whole spill if the resets weren't repaired), or a time tag off the triggers
      kTRB3Missing         = 1 << 6, ///< TRB3 read, but no TRB3 data of this spill in this or the neighbouring files
      kBoardDropped        = 1 << 7, ///< a board left out of the events (not synced)
      kSSDNotSynced        = 1 << 8, ///< SSDs left out of the events (not synced)
      kSSDTimestampMasked  = 1 << 9, ///< SSD timestamps that jumped by >= 2^32 ticks kept only their lower 32 bits (those events' SSD degraded)
      // repaired (bit added later)
      kBoardTimesUnordered = 1 << 10, ///< a board's timestamps (on the grandfather time) not in time order in the DAQ order; taken in time order for the event building
      // check only (bit added later)
      kCentringShift       = 1 << 11, ///< the residual-peak (centring) histograms put a board's peak further from its line than allowed (fhicl centringCheckLimits, default SSD 150 ns, CAEN/TRB3 25 ns) at spill start or end; nothing corrected
      // repaired (bit added later)
      kSSDFromRun          = 1 << 12, ///< the SSD file of this subrun didn't seed (or was empty or missing); this spill's SSD events taken from the run's SSD files by time (fhicl SSDFromRun; misnumbered SSD files)
      // recording loss (bit added later): data never recorded, nothing to recover; not in kLossFlags (those mark data left out or not placed)
      kLowCoverage         = 1 << 13, ///< a synced readout (board or SSDs) has entries in fewer than minCoverage (default 50 %) of the grandfather's events (e.g. SSD recording only the start of each spill); per event see EventSync::missingDetectors
      // repaired (bit added later)
      kTRB3ClockShifted    = 1 << 14, ///< a TRB3 board's clock jumped against its sister TRB3 boards' (same triggers); each jump taken out, the board keeps the clock of its piece closest to the reference (off from the start: the reference's clock); needs >= 3 boards and a majority
      // moved (bit added later): this file's TRB3 data belong to the next subrun's spill (DAQ misfiling after a beamless spill)
      kTRB3ToNeighbour     = 1 << 15, ///< (almost) no CAEN data in this spill (< 1 % of the TRB3 triggers), and this file's TRB3 data seed against the next file's CAEN: the next subrun uses them (there kTRB3FromNeighbour); here no events, flags = this bit only, missingDetectors = every detector, TRB3 boards fileOffsetTo = +1
      // degraded (bit added later)
      kSSDAmbiguous        = 1 << 16  ///< SSD frames attached to a trigger with another trigger within ambiguousSSDDistance (default 1 us): those events' SSD degraded (EventSync kAmbiguousSSD)
    };
    static constexpr uint32_t kLossFlags = kCAENResetUnpinned | kTRB3Missing | kBoardDropped | kSSDNotSynced; ///< data left out or not placed; the other flags keep the events (repaired, degraded or not recorded)

    uint32_t flags;                ///< OR of Flag
    uint32_t grandfather;          ///< reference board (fragment id)
    uint32_t missingDetectors;     ///< detectors of readouts with no data at all in this spill (TRB3 missing: from the channel map)
    std::vector<BoardSync> boards; ///< every board read, and the SSDs (773)

    bool hasFlag(Flag flag) const { return flags & flag; }
    bool isComplete()       const { return !(flags & kLossFlags); } ///< no loss flag (repairs, degraded events, kLowCoverage allowed); also true for kTRB3ToNeighbour (no events)
    bool isClean()          const { return flags == 0; }            ///< no time-sync problem met at all

    BoardSync& board(uint32_t fragId); ///< entry of a board, added if missing

    // Detector masks: bit (1 << emph::geo::DetectorType). A detector read out by several boards (T0: CAEN and TRB3)
    // is lost only if none of its boards is in the events, otherwise it is partial.
    uint32_t lostDetectors() const;     ///< no readout of the detector in the events: no hits from it at all
    uint32_t partialDetectors() const;  ///< part of the detector's readout missing (in every event of the spill)
    uint32_t degradedDetectors() const; ///< partial, or some events affected (CAEN resets, unplaced CAEN data, masked SSD timestamps, ambiguous SSD frames): every detector any event's EventSync::degradedDetectors can hold

    friend std::ostream& operator << (std::ostream& o, const SyncQuality& s);
  };

  /// Time-sync quality of one event, written by the RawDataUnpacker ("raw", "TimeSync"); masks as in SyncQuality
  class EventSync {
  public:
    EventSync();
    ~EventSync() {};

    /// why this event is degraded, and what its SSD frame looks like (version 11)
    enum Flag : uint16_t {
      // degrade (each sets its detectors in degradedDetectors)
      kPartialReadout = 1 << 0, ///< part of a detector's readout missing in the whole spill (SyncQuality::partialDetectors)
      kAmbiguousSSD   = 1 << 1, ///< another trigger within ambiguousSSDDistance (default 1 us): the SSD frame's owner is not certain
      kMaskedSSDTime  = 1 << 2, ///< the SSD frame's timestamp jumped by >= 2^32 ticks and kept only its lower 32 bits
      kCAENResetGap   = 1 << 3, ///< in the gap around a mid-spill CAEN board reset
      kCAENUnpinned   = 1 << 4, ///< in a CAEN block placed only to ~1 ms after a reset (or a spill whose resets weren't repaired), or a stretch whose time tag is off the triggers
      // information only
      kSSDLate        = 1 << 5, ///< SSD frame later than the trigger by more than the aligned window (fhicl ssdAlignedWindow, default 75 ns): late shelf
      kSSDEarly       = 1 << 6, ///< SSD frame earlier than the trigger by more than the aligned window: early shelf
      kSSDOnly        = 1 << 7  ///< SSD frame with no CAEN or TRB3 entry (e.g. in CAEN dead time)
    };
    static constexpr int16_t kNoSSDOffset = INT16_MIN; ///< ssdOffset: no SSD frame, or no CAEN/TRB3 entry to compare with
    static constexpr int32_t kNoTrigger   = INT32_MAX; ///< dtPrevTrigger / dtNextTrigger: no such event in the spill (or >= 2.1 s away)

    uint32_t notSyncedDetectors; ///< detectors with no readout in the events of this spill (lost)
    uint32_t degradedDetectors;  ///< detectors whose hits in this event may be missing or misassigned (any of the degrading flags)
    uint32_t missingDetectors;   ///< detectors whose readout is synced in this spill but has no entry in this event (not recorded: dead time, buffer, stopped recording; or not attached: outside the attach window, taken by a nearer trigger, CAENUnpinned stretch)
    uint16_t flags;              ///< OR of Flag
    int16_t  ssdOffset;          ///< ns, event (trigger) time minus SSD frame time, grandfather clock; SSD late = negative; kNoSSDOffset
    int32_t  dtPrevTrigger;      ///< ns since the previous event of the spill (kNoTrigger for the first)
    int32_t  dtNextTrigger;      ///< ns to the next event of the spill (kNoTrigger for the last)

    bool hasFlag(Flag flag) const { return flags & flag; }
  };

} // end namespace dq
} // end namespace emph

#endif // SYNCQUALITY_H

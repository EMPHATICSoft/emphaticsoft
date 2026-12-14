////////////////////////////////////////////////////////////////////////
// \file    VertexFiller.cxx
// \brief   Class that does the work to extract reco'd vertexs from
//          the art event and add them to the CAF
////////////////////////////////////////////////////////////////////////

#include "art/Framework/Principal/Handle.h"

#include "CAFMaker/VertexFiller.h"
#include "RecoBase/Vertex.h"
#include "RecoBase/Track.h"
//#include "StandardRecord/SRTrackSegment.h"
#include "StandardRecord/SRBaseDefs.h"
#include <map>
#include <unordered_map>
//#include "RecoBase/ArichID.h"

namespace caf
{

  caf::SRBeamTrack VertexFiller::GetBeamTrack(rb::Track& track, const std::vector<sim::SSDHit>& truehitv)
  {
    caf::SRBeamTrack beamTrk = track;

    std::unordered_map<int,const sim::SSDHit*> ssdHitMap;
    int station, plane, sensor, strip, id;

    for (unsigned int truehitId = 0; truehitId < truehitv.size(); ++truehitId) {

      const sim::SSDHit& ssdhit = truehitv[truehitId];

      station = ssdhit.Station();
      plane = ssdhit.Plane();
      sensor = ssdhit.Sensor();
      strip = ssdhit.Strip();
      id = (station*100000) + (plane*10000) + (sensor*1000) + strip;

      ssdHitMap[id] = &ssdhit;
    }
    for (size_t i=0; i<track.NSSDLineSegments(); ++i) {
      auto lseg = track.GetSSDLineSegment(i);
      station = lseg->SSDStation();
      plane = lseg->SSDPlane();
      sensor = lseg->SSDSensor();
      strip = lseg->SSDStrip();
      id = (station*100000) + (plane*10000) + (sensor*1000) + strip; 

      if (station <= 1) {
         caf::SRSimpleTruth truth;
         bool isOk = true; // We want to include the SRSimpleTruth object in the CAF
         auto ssdHitMapEnd = ssdHitMap.end();
         if (ssdHitMap.find(id) == ssdHitMapEnd) {
           id += 1;
           if (ssdHitMap.find(id) == ssdHitMapEnd) {
             id -= 2;
             if (ssdHitMap.find(id) == ssdHitMapEnd)
               isOk = false;
           }
         }
	 // Guard the lookup: operator[] default-inserts a nullptr for a missing
	 // key and the deref below would then be on null -- and the insertion
	 // also poisons the map, so a later segment with the same id "finds" it.
	 if (isOk && abs(ssdHitMap[id]->PId()) == 11) isOk = false; // drop electrons/delta rays
         if (isOk) {
           auto ssdhit = ssdHitMap[id];
           truth.pos.SetXYZ(ssdhit->X(),ssdhit->Y(),ssdhit->Z());
           truth.mom.SetXYZ(ssdhit->Px(),ssdhit->Py(),ssdhit->Pz());
           truth.pdgCode = ssdhit->PId();
           truth.G4trkId = ssdhit->TrackID();
           truth.process = ssdhit->Process();

           truth.de = ssdhit->DE();
           truth.station = ssdhit->Station();	 
           truth.plane = ssdhit->Plane();
           truth.sensor = ssdhit->Sensor();
           truth.strip = ssdhit->Strip();  
           beamTrk.truth.push_back(truth);
           //break;
         }
       }
     }
     return beamTrk;

/*
      int station = ssdhit.Station();
      int plane = ssdhit.Plane();
      int sensor = ssdhit.Sensor();
      
      // get particle 
      if (station == 1 && plane == 1 && sensor == 0) {
       br1.truth.pos.SetXYZ(ssdhit.X(),ssdhit.Y(),ssdhit.Z());
       br1.truth.mom.SetXYZ(ssdhit.Px(),ssdhit.Py(),ssdhit.Pz());       
       br1.truth.pdgCode = ssdhit.PId();
       br1.truth.G4trkId = ssdhit.TrackID();
       br1.truth.process = ssdhit.Process();
      }
    }
*/
  }     

  //---------------------------------

  // Majority vote over the G4 track ids of the SSD hits this track used.
  //
  // The legacy secTrk.truth takes the FIRST line segment that matches a true
  // hit within +/-1 strip and stops -- one hit, no track-id consistency check,
  // so a neighbouring particle's hit is accepted silently. A vote over all of
  // the track's segments gives one answer plus a purity, so an ambiguous match
  // shows up as a low number instead of a confident wrong pdg.
  caf::SRTruthMatch VertexFiller::MatchTrack(rb::Track& track,
                                             const std::vector<sim::SSDHit>& truehitv) const
  {
    caf::SRTruthMatch m;
    if (truehitv.empty()) return m;

    std::unordered_map<int,const sim::SSDHit*> ssdHitMap;
    std::map<int,int> totalHits;          // true hits per G4 track, for completeness
    for (const auto& h : truehitv) {
      int id = h.Station()*100000 + h.Plane()*10000 + h.Sensor()*1000 + h.Strip();
      ssdHitMap[id] = &h;
      ++totalHits[h.TrackID()];
    }

    std::map<int,int> votes;
    int nUsed = 0;
    for (size_t i = 0; i < track.NSSDLineSegments(); ++i) {
      auto lseg = track.GetSSDLineSegment(i);
      int id = lseg->SSDStation()*100000 + lseg->SSDPlane()*10000
             + lseg->SSDSensor()*1000   + lseg->SSDStrip();
      // same +/-1 strip tolerance as the legacy matcher, but every hit votes
      auto it = ssdHitMap.find(id);
      if (it == ssdHitMap.end()) it = ssdHitMap.find(id + 1);
      if (it == ssdHitMap.end()) it = ssdHitMap.find(id - 1);
      if (it == ssdHitMap.end()) continue;
      ++votes[it->second->TrackID()];
      ++nUsed;
    }
    if (nUsed == 0) return m;

    int best = 0, bestId = -1;
    for (const auto& v : votes) {
      if (v.second > best) { best = v.second; bestId = v.first; }
    }
    if (bestId < 0) return m;

    m.trackId = bestId;
    m.nhit    = nUsed;
    m.purity  = (float)best / (float)nUsed;
    m.completeness = totalHits[bestId] > 0
                     ? (float)best / (float)totalHits[bestId] : -1.;
    // pdg comes from any true hit of that particle
    for (const auto& h : truehitv) {
      if (h.TrackID() == bestId) { m.pdg = h.PId(); break; }
    }
    return m;
  }

  //---------------------------------

  caf::SRSecondaryTrack VertexFiller::GetSecondaryTrack(rb::Track& track, const std::vector<sim::SSDHit>& truehitv, rb::ArichID& arichid)
  {
    caf::SRSecondaryTrack secTrk = track;
    secTrk.truthmatch = MatchTrack(track, truehitv);
    
    //Inserting ARICH informations in track 
    secTrk.arich.trackID = arichid.trackID;
    secTrk.arich.scoresLL = arichid.scoresLL;
    secTrk.arich.scoresML = arichid.scoresML;
    secTrk.arich.nhit =  arichid.nhit;
    

    if (! truehitv.empty()) {
      std::unordered_map<int,const sim::SSDHit*> ssdHitMap;
      int station, plane, sensor, strip, id;

      for (unsigned int truehitId = 0; truehitId < truehitv.size(); ++truehitId) {

        const sim::SSDHit& ssdhit = truehitv[truehitId];

        station = ssdhit.Station();
        plane = ssdhit.Plane();
        sensor = ssdhit.Sensor();
        strip = ssdhit.Strip();
        id = station*100000+plane*10000+sensor*1000+strip;
//        std::cout << "true ssdhit at (station,plane,sensor,strip) = (" << station << "," << plane << ","
//                  << sensor << "," << strip << ")" << std::endl;
        ssdHitMap[id] = &ssdhit;
      }
      // now loop over all SSD linesegments in a track
      for (size_t i=0; i<track.NSSDLineSegments(); ++i) {
        auto lseg = track.GetSSDLineSegment(i);
        station = lseg->SSDStation();
        plane = lseg->SSDPlane();
        sensor = lseg->SSDSensor();
        strip = lseg->SSDStrip();
        id = station*100000+plane*10000+sensor*1000+strip;
//        std::cout << "digit at (station,plane,sensor,strip) = (" << station << "," << plane << ","
//                  << sensor << "," << strip << ")" << std::endl;
        if (station == 2 || station == 3) {
          id = station*100000+plane*10000+sensor*1000+strip;
          caf::SRSimpleTruth truth;
          bool isOk = true; // We want to include the SRSimpleTruth object in the CAF
          auto ssdHitMapEnd = ssdHitMap.end();
          if (ssdHitMap.find(id) == ssdHitMapEnd) {
            id += 1;
            if (ssdHitMap.find(id) == ssdHitMapEnd) {
              id -= 2;
              if (ssdHitMap.find(id) == ssdHitMapEnd)
                isOk = false;
            }
          }
          // See the guard note in GetBeamTrack: unguarded this derefs nullptr
          // and poisons ssdHitMap for any later segment with the same id.
          if (isOk && abs(ssdHitMap[id]->PId()) == 11) isOk = false; // drop electrons/delta rays
          if (isOk) {
            auto ssdhit = ssdHitMap[id];
            truth.pos.SetXYZ(ssdhit->X(),ssdhit->Y(),ssdhit->Z());
            truth.mom.SetXYZ(ssdhit->Px(),ssdhit->Py(),ssdhit->Pz());       
            truth.pdgCode = ssdhit->PId();
            truth.G4trkId = ssdhit->TrackID();
            truth.process = ssdhit->Process();

            truth.de = ssdhit->DE();
            truth.station = ssdhit->Station();
            truth.plane = ssdhit->Plane();
            truth.sensor = ssdhit->Sensor();
            truth.strip = ssdhit->Strip();
            secTrk.truth.push_back(truth);
            break;
          }
        }
      }
    } 
    return secTrk;
  }

  //---------------------------------

  void VertexFiller::FillKalman(art::Event& evt, std::vector<caf::SRVertex>& vtx)
  {
    vtx.clear();    
    auto hv = evt.getHandle<std::vector<rb::Vertex> >(fKVertexLabel);
    auto ht = evt.getHandle<std::vector<rb::Track> >(fKTrackLabel);
    auto truehitv = evt.getHandle<std::vector<sim::SSDHit> >(fSSDHitLabel);
    auto ha = evt.getHandle<std::vector<rb::ArichID>> (fArichIDLabel);
 
    std::vector <rb::Vertex> vtxs;
    std::vector <rb::Track> trks;
    std::vector <sim::SSDHit> ssdhits;
    std::vector <rb::ArichID> arichids;

    if ( !hv.failedToGet()) 
    {
      vtxs = *hv;
    }
    else {
      std::cout << "VertexFiller: Failed to get Vertexes from " << fKVertexLabel << std::endl;
    } 
    if ( !ht.failedToGet()) 
    {
      trks = *ht;
    } 
    else  {
      std::cout << "VertexFiller: Failed to get Tracks from " << fKTrackLabel << std::endl;
    }
    if ( !truehitv.failedToGet()) ssdhits = *truehitv;
    if ( !ha.failedToGet()) arichids = *ha;

    // loop over vertices
    for (int iv= 0; iv< (int)vtxs.size();iv++) {
      rb::Vertex v = vtxs[iv];
      caf::SRVertex srv = v;
      caf::SRTrack tr1 = trks[0]; // beam track is always first track
      caf::SRBeamTrack btr;
      if (!ssdhits.empty()) btr = GetBeamTrack(trks[0], ssdhits);
      else{
        for (size_t i=0; i<trks[0].NTrackSegments(); i++){     
          auto rbts = trks[0].GetTrackSegment(i);
          caf::SRTrackSegment srts;
          srts.vtx = rbts->vtx;
          srts.mom = rbts->mom;
          srts.region = rbts->region;
          srts.nspacepoints = rbts->NSpacePoints();
          srts.pointA = rbts->pointA;
          srts.pointB = rbts->pointB;
          srts.chi2 = rbts->chi2;
          srts.thetaX = rbts->thetaX;
          srts.thetaY = rbts->thetaY;
          btr.Add(srts);
      	}
      }
      srv.SetBeamTrack(btr);
      // loop over secondary tracks in vertex
      for (size_t it=0; it < v.sectrkIdx.size(); ++it) {
        auto idx = v.sectrkIdx[it];

        //for now it's easy with single particle, arich ID always has one entry: the first
        //if arich reco was not run, use a dummy ArichID to avoid out-of-bounds access
        rb::ArichID dummyArich;
        caf::SRSecondaryTrack srt;
        if (arichids.empty()) {
          srt = GetSecondaryTrack(trks[idx], ssdhits, dummyArich);
        } else {
          srt = GetSecondaryTrack(trks[idx], ssdhits, arichids[0]);
        }
        srv.Add(srt);
      }
      vtx.push_back(srv);
    }

  }

  //---------------------------------

  void VertexFiller::FillSimple(art::Event& evt, std::vector<caf::SRVertex>& vtx)
  {
    vtx.clear();    

    auto hv = evt.getHandle<std::vector<rb::Vertex> >(fVertexLabel);
    auto ht = evt.getHandle<std::vector<rb::Track> >(fTrackLabel);
    auto truehitv = evt.getHandle<std::vector<sim::SSDHit> >(fSSDHitLabel);
    auto ha = evt.getHandle<std::vector<rb::ArichID>> (fArichIDLabel);
 
    std::vector <rb::Vertex> vtxs;
    std::vector <rb::Track> trks;
    std::vector <sim::SSDHit> ssdhits;
    std::vector <rb::ArichID> arichids;

    if ( !hv.failedToGet()) vtxs = *hv;
    if ( !ht.failedToGet()) trks = *ht;
    if ( !truehitv.failedToGet()) ssdhits = *truehitv;
    if ( !ha.failedToGet()) arichids = *ha;

    // loop over vertices
    for (int iv= 0; iv< (int)vtxs.size();iv++) {
      rb::Vertex v = vtxs[iv];
      caf::SRVertex srv = v;
      caf::SRTrack tr1 = trks[0]; // beam track is always first track
      caf::SRBeamTrack btr;
      if (!ssdhits.empty()) btr = GetBeamTrack(trks[0], ssdhits);
      else{
        for (size_t i=0; i<trks[0].NTrackSegments(); i++){     
          auto rbts = trks[0].GetTrackSegment(i);
          caf::SRTrackSegment srts;
          srts.vtx = rbts->vtx;
          srts.mom = rbts->mom;
          srts.region = rbts->region;
          srts.nspacepoints = rbts->NSpacePoints();
          srts.pointA = rbts->pointA;
          srts.pointB = rbts->pointB;
          srts.chi2 = rbts->chi2;
          srts.thetaX = rbts->thetaX;
          srts.thetaY = rbts->thetaY;
          btr.Add(srts);
	}
      }
      srv.SetBeamTrack(btr);
      // loop over secondary tracks in vertex
      for (size_t it=0; it < v.sectrkIdx.size(); ++it) {
        auto idx = v.sectrkIdx[it];

        //for now it's easy with single particle, arich ID always has one entry: the first
        //if arich reco was not run, use a dummy ArichID to avoid out-of-bounds access
        rb::ArichID dummyArich;
        caf::SRSecondaryTrack srt;
        if (arichids.empty()) {
          srt = GetSecondaryTrack(trks[idx], ssdhits, dummyArich);
        } else {
          srt = GetSecondaryTrack(trks[idx], ssdhits, arichids[0]);
        }
        for (size_t i=0; i<trks[idx].NTrackSegments(); i++){
          auto rbts = trks[idx].GetTrackSegment(i);
          caf::SRTrackSegment srts;
          srts.region = rbts->region;
          srts.vtx = rbts->vtx;
          srts.mom = rbts->mom;
          srts.nspacepoints = rbts->NSpacePoints();
          srts.pointA = rbts->pointA;
          srts.pointB = rbts->pointB;
          srts.chi2 = rbts->chi2;
          srts.thetaX = rbts->thetaX;
          srts.thetaY = rbts->thetaY;
          srt.Add(srts);
        }
        srv.Add(srt);
      }
      vtx.push_back(srv);
    }
    
  } // end of loop over vertexs

} // end namespace caf

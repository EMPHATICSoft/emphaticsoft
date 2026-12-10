///////////////////////////////////////////////////////////////////////////
/// \brief  Simple service to provide a channel map configured to the right 
/// \author jpaley@fnal.gov
//////////////////////////////////////////////////////////////////////////

// EMPHATIC includes
#include "Align/service/AlignService.h"
#include "RunHistory/service/RunHistoryService.h"
#include "Geometry/service/GeometryService.h"

// Framework includes
#include "art/Framework/Services/Registry/ActivityRegistry.h"
#include "art/Framework/Services/Registry/ServiceHandle.h"
#include "fhiclcpp/ParameterSet.h"

namespace emph
{
    
  //------------------------------------------------------------
  AlignService::AlignService(const fhicl::ParameterSet& pset,
			     art::ActivityRegistry & reg)
  {
    art::ServiceHandle<runhist::RunHistoryService> rhs;
    art::ServiceHandle<emph::geo::GeometryService> geo;

    fAlign = new Align();
    if (pset.get<bool>("IsDisabled"))
      fAlign->Disable();
    else
      fAlign->Enable();

    reg.sPreBeginRun.watch(this, &AlignService::preBeginRun);

  }
    
  //----------------------------------------------------------
    
  AlignService::~AlignService()
  {
  }
        
  //----------------------------------------------------------
  void AlignService::preBeginRun(const art::Run& )
  {
    art::ServiceHandle<runhist::RunHistoryService> rhs;
    
    std::string alignFile = rhs->RunHist()->SSDAlignFile();
    if (fAlign->IsDisabled()) {
      std::cout << "AlignService: alignment is disabled, not applying constants from "
                << alignFile << std::endl;
    }
    else {
    std::cout << "AlignService: using " << alignFile
              << " for SSD alignment." << std::endl;
    }

    // Called even when alignment is disabled. In that case LoadSSDConsts
    // stores a zero shift and rotation for every sensor (see Align/Align.cxx),
    // so no constants are applied.
    fAlign->LoadSSDConsts(alignFile);
  }

}
    

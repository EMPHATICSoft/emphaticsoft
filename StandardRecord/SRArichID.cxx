#include "StandardRecord/SRPID.h"
#include "StandardRecord/SRArichID.h"
namespace caf{


   SRArichID::SRArichID(){
	this->setdefault();	
   }

   SRArichID::~SRArichID(){}

   void SRArichID::setdefault(){
   nhit    = -1;
    trackID = -1;
    scoresLL.assign(3,-1.);
    scoresML.assign(3,-1.);
   }

}



cet_build_plugin(NoiseRemoverService art::service
		 LIBRARIES PUBLIC RecoBase
		 	   PRIVATE TorchML
			   	   ARICHRecoUtils
				   ChannelMap
				   ChannelMapService_service
				   GeometryService_service
				   Geometry
				   art::Framework_Services_Registry
				   fhiclcpp::fhiclcpp
				   cetlib::cetlib
				   cetlib_except::cetlib_except
				   messagefacility::MF_MessageLogger
				   ROOT::Hist
				   ROOT::RIO
				   ROOT::Core
		 IMPL_SOURCE	   NoiseRemoverService.cc
		 BASENAME_ONLY)

install_headers()
install_fhicl()
install_source()

#include "NeuralNet.h"

#ifndef __CINT__   // hide from ROOT's dictionary parser
#include <torch/torch.h>
#include <torch/script.h>
#endif

#include <iostream>


namespace tml { 

  struct NeuralNet::Impl {
    torch::jit::script::Module module;
    torch::Device device{torch::kCPU};
  };

  NeuralNet::NeuralNet() : pimpl(new Impl()) {  
    pimpl->device = torch::kCPU;
  }

  NeuralNet::~NeuralNet(){ delete pimpl;}

  void NeuralNet::loadModel(const std::string& path) {
    try{
    pimpl->module = torch::jit::load(path);
    pimpl->module.to(pimpl->device);
   }
   catch(...) {std::cout << "Failed to load model " << path << std::endl;}
  }

  at::Tensor NeuralNet::predict(std::vector<at::Tensor> inputs) {
    std::vector<torch::jit::IValue> in;
    for (auto& t : inputs) in.push_back(t.to(pimpl->device));
    return at::Tensor(pimpl->module.forward(in).toTensor());
  }

  std::vector<at::Tensor> NeuralNet::multipredict(std::vector<at::Tensor> inputs) {
  torch::NoGradGuard no_grad;
  std::vector<torch::jit::IValue> in(inputs.begin(), inputs.end());
  const torch::jit::IValue out = pimpl->module.forward(in);   // keep the output alive
  std::vector<at::Tensor> res;
  if (out.isTuple()) {
    const auto tup = out.toTuple();                             // named: owns the tuple
    for (const auto& e : tup->elements()) res.push_back(e.toTensor());
  }
  else {
    res.push_back(out.toTensor());
  }
  return res;
}
   

} // end namespace tml

#include "model/device.h"

#include <string>

namespace rlcg {

torch::Device select_device(std::string_view name) {
  if (name != "auto") return torch::Device(std::string(name));
  if (torch::cuda::is_available()) return torch::Device(torch::kCUDA);
  if (torch::mps::is_available()) return torch::Device(torch::kMPS);
  return torch::Device(torch::kCPU);
}

}  // namespace rlcg

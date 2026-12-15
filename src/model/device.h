#pragma once

#include <string_view>

#include <torch/torch.h>

namespace rlcg {

// Resolves a device name to a torch device. "auto" picks CUDA, then MPS, then CPU;
// any other name is parsed by torch ("cpu", "mps", "cuda:1") and throws
// c10::Error if it is not a valid device string.
torch::Device select_device(std::string_view name = "auto");

}  // namespace rlcg

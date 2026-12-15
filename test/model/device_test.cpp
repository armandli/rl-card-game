#include "model/device.h"

#include <exception>

#include <gtest/gtest.h>

namespace rlcg {
namespace {

TEST(SelectDevice, ParsesExplicitName) {
  EXPECT_TRUE(select_device("cpu").is_cpu());
  EXPECT_EQ(select_device("cuda:1"), torch::Device(torch::kCUDA, 1));
}

TEST(SelectDevice, RejectsUnknownName) {
  EXPECT_THROW(select_device("abacus"), c10::Error);
}

// Fails if the binary links a different libc++ than libtorch does.
TEST(SelectDevice, ErrorIsCaughtAsStdException) {
  EXPECT_THROW(select_device("abacus"), std::exception);
}

TEST(SelectDevice, AutoDeviceCanTrain) {
  const torch::Device device = select_device();
  torch::nn::Linear layer(4, 1);
  layer->to(device);
  layer->forward(torch::ones({2, 4}, device)).sum().backward();
  EXPECT_TRUE(layer->weight.grad().defined());
  EXPECT_EQ(layer->weight.grad().device().type(), device.type());
}

}  // namespace
}  // namespace rlcg

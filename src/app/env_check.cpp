// Checks that the toolchain and all third-party libraries work together.
#include <exception>
#include <format>
#include <print>
#include <string>

#include <CLI/CLI.hpp>
#include <ftxui/dom/elements.hpp>
#include <ftxui/screen/screen.hpp>
#include <torch/torch.h>

#include "model/device.h"

int main(int argc, char** argv) {
  std::string device_name = "auto";

  CLI::App app{"Report the build environment and run a tensor op", "env_check"};
  app.add_option("-d,--device", device_name, "auto, cpu, mps, cuda[:N]")
      ->capture_default_str();
  CLI11_PARSE(app, argc, argv);

  try {
    const torch::Device device = rlcg::select_device(device_name);
    const torch::Tensor x = torch::ones({64, 64}, device);
    const bool ok = torch::mm(x, x).sum().item<float>() == 64.0f * 64.0f * 64.0f;

    using namespace ftxui;
    Element report = vbox({
        text("rl-card-game environment") | bold,
        separator(),
        text(std::format("C++ standard  {}", __cplusplus)),
        text(std::format("libtorch      {}", TORCH_VERSION)),
        text(std::format("CLI11         {}", CLI11_VERSION)),
        text(std::format("device        {}", device.str())),
        text(std::format("tensor op     {}", ok ? "ok" : "WRONG RESULT")),
    }) | border;
    Screen screen = Screen::Create(Dimension::Fit(report));
    Render(screen, report);
    std::println("{}", screen.ToString());
    return ok ? 0 : 1;
  } catch (const std::exception& e) {
    std::println(stderr, "env_check: {}", e.what());
    return 1;
  }
}

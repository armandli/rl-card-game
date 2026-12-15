# To add a component: create src/<name>/ and declare it here with its dependencies.
# util and game stay free of libtorch so they are quick to build and test.
rlcg_add_module(util)
rlcg_add_module(game  DEPS rlcg_util)
rlcg_add_module(model DEPS rlcg_util ${TORCH_LIBRARIES})
rlcg_add_module(exp   DEPS rlcg_util ${TORCH_LIBRARIES})
rlcg_add_module(rl    DEPS rlcg_game rlcg_model rlcg_exp)
rlcg_add_module(ui    DEPS rlcg_game ftxui::component ftxui::dom ftxui::screen)

add_subdirectory(app)

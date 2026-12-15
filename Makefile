# Thin wrapper around cmake. Run `make help` for usage.
BUILD_DIR  := build
BUILD_TYPE ?= Release
TORCH_PATH ?= $(firstword $(wildcard $(HOME)/.local/libtorch /opt/libtorch) /opt/libtorch)
SANITIZE   ?= OFF
GENERATOR  ?= $(if $(shell command -v ninja),Ninja,Unix Makefiles)
JOBS       ?= $(shell getconf _NPROCESSORS_ONLN)

.DEFAULT_GOAL := build
.PHONY: help configure build debug test clean rebuild

help:
	@echo "make [build]   configure and build (BUILD_TYPE=$(BUILD_TYPE))"
	@echo "make debug     build with BUILD_TYPE=Debug"
	@echo "make test      build and run the unit tests"
	@echo "make clean     delete $(BUILD_DIR)/"
	@echo "make rebuild   clean, then build"
	@echo ""
	@echo "Variables: BUILD_TYPE, TORCH_PATH, SANITIZE=ON, JOBS, CXX (after make clean)"

configure:
	@cmake -S . -B $(BUILD_DIR) -G "$(GENERATOR)" \
		-DCMAKE_BUILD_TYPE=$(BUILD_TYPE) \
		-DTORCH_PATH="$(TORCH_PATH)" \
		-DRLCG_SANITIZE=$(SANITIZE)

build: configure
	@cmake --build $(BUILD_DIR) --parallel $(JOBS)

debug:
	@$(MAKE) build BUILD_TYPE=Debug

test: build
	@ctest --test-dir $(BUILD_DIR) --output-on-failure --parallel $(JOBS)

clean:
	@rm -rf $(BUILD_DIR)

rebuild:
	@$(MAKE) clean
	@$(MAKE) build

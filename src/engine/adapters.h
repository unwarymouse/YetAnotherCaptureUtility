// SPDX-License-Identifier: GPL-2.0-or-later
// The graphics adapters (plan 23): DXGI's list without software adapters, the start decision from [video] gpu, and the engine's
// start on the chosen adapter with its fallback to the first one (core/gpu_choice.h holds the names and texts).
#pragma once
#include <dxgi.h>
#include <cstdint>
#include <string>
#include <vector>
#include "core/gpu_choice.h"

namespace yavcu {

class Engine;
struct PluginLoadOptions;

// DXGI's first adapter: Automatic, and the adapter a missing or failing choice falls back to.
constexpr uint32_t kFirstAdapter = 0;

struct DxgiAdapter {
	AdapterRow row;
	uint32_t dxgi_index = 0;  // IDXGIFactory1::EnumAdapters1's index (libobs's ovi.adapter, the output devices')
	uint64_t luid = 0;        // DXGI_ADAPTER_DESC1::AdapterLuid, high part first
	std::string written_name; // AdapterNames(): the menu's and the settings' name
};

// IDXGIFactory1::EnumAdapters1 in order, leaving out DXGI_ADAPTER_FLAG_SOFTWARE; empty when DXGI fails.
std::vector<DxgiAdapter> ListAdapters();
// The adapter of that DXGI index (a reference the caller releases); false when there is none.
bool OpenAdapter(uint32_t dxgi_index, IDXGIAdapter1 **adapter);

struct GpuDecision {
	uint32_t dxgi_index = kFirstAdapter;
	std::string name;   // the written name of the adapter decided on (the first row's for Automatic)
	std::string notice; // GpuMissingNotice when the saved name is not listed; empty otherwise
};
// The adapter for the saved [video] gpu: empty: the first; a listed written name: that one; any other: the first, with the
// missing notice.
GpuDecision ChooseGpu(const std::vector<DxgiAdapter> &adapters, const std::string &saved);

// Engine::start on gpu.dxgi_index. When libobs cannot start its graphics there (Engine::videoErrorReason) and that is not the
// first adapter, the engine starts again on the first one in the same run and *notice is GpuStartFailedNotice; else *notice is
// gpu.notice. False (with *error) when the engine did not start at all.
bool StartEngineOnGpu(Engine &engine, const GpuDecision &gpu, const std::string &log_path, const std::string &plugin_config_dir,
		      std::string *error, const PluginLoadOptions *plugins, std::string *notice);

} // namespace yavcu

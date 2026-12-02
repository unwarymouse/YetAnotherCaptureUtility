// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/adapters.h"
#include "engine/engine.h"
#include <windows.h>
#include <wrl/client.h>

namespace yavcu {
namespace {

std::string Utf8(const wchar_t *text)
{
	const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
	if (size <= 1)
		return std::string();
	std::string out((size_t)size, '\0');
	WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), size, nullptr, nullptr);
	out.resize((size_t)size - 1); // the terminating null
	return out;
}

} // namespace

std::vector<DxgiAdapter> ListAdapters()
{
	std::vector<DxgiAdapter> adapters;
	Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
	if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf()))))
		return adapters;
	for (UINT i = 0;; ++i) {
		Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
		if (FAILED(factory->EnumAdapters1(i, adapter.GetAddressOf())))
			break;
		DXGI_ADAPTER_DESC1 desc = {};
		if (FAILED(adapter->GetDesc1(&desc)) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE))
			continue;
		DxgiAdapter a;
		a.row.name = Utf8(desc.Description);
		a.dxgi_index = i;
		a.luid = ((uint64_t)(uint32_t)desc.AdapterLuid.HighPart << 32) | desc.AdapterLuid.LowPart;
		adapters.push_back(a);
	}
	std::vector<AdapterRow> rows;
	for (const DxgiAdapter &a : adapters)
		rows.push_back(a.row);
	const std::vector<std::string> names = AdapterNames(rows);
	for (size_t i = 0; i < adapters.size() && i < names.size(); ++i)
		adapters[i].written_name = names[i];
	return adapters;
}

bool OpenAdapter(uint32_t dxgi_index, IDXGIAdapter1 **adapter)
{
	*adapter = nullptr;
	Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
	if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf()))))
		return false;
	return SUCCEEDED(factory->EnumAdapters1(dxgi_index, adapter)) && *adapter;
}

GpuDecision ChooseGpu(const std::vector<DxgiAdapter> &adapters, const std::string &saved)
{
	GpuDecision decision;
	for (const DxgiAdapter &a : adapters)
		if (a.dxgi_index == kFirstAdapter)
			decision.name = a.written_name;
	if (saved.empty())
		return decision;
	std::vector<std::string> names;
	for (const DxgiAdapter &a : adapters)
		names.push_back(a.written_name);
	const int found = FindAdapter(names, saved);
	if (found < 0) {
		decision.notice = GpuMissingNotice(saved);
		return decision;
	}
	decision.dxgi_index = adapters[(size_t)found].dxgi_index;
	decision.name = names[(size_t)found];
	return decision;
}

bool StartEngineOnGpu(Engine &engine, const GpuDecision &gpu, const std::string &log_path, const std::string &plugin_config_dir,
		      std::string *error, const PluginLoadOptions *plugins, std::string *notice)
{
	*notice = gpu.notice;
	engine.setAdapter(gpu.dxgi_index);
	if (engine.start(log_path, plugin_config_dir, error, plugins))
		return true;
	const std::string reason = engine.videoErrorReason();
	if (gpu.dxgi_index == kFirstAdapter || reason.empty())
		return false; // not a graphics failure on a chosen adapter: the first adapter would not help
	engine.setAdapter(kFirstAdapter);
	engine.appendLogAtNextStart(); // the first try's log already replaced the .previous.log
	if (!engine.start(log_path, plugin_config_dir, error, plugins))
		return false;
	*notice = GpuStartFailedNotice(gpu.name, reason);
	engine.log("preferred GPU " + gpu.name + ": libobs could not start its graphics on it (" + reason +
		   "); started on the first GPU");
	return true;
}

} // namespace yavcu

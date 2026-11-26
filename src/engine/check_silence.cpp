// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/check_silence.h"
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <thread>

using Microsoft::WRL::ComPtr;

namespace yavcu {

namespace {

using ReleaseBufferFn = HRESULT(STDMETHODCALLTYPE *)(IAudioRenderClient *self, UINT32 frames, DWORD flags);

// IAudioRenderClient's function table: IUnknown's three entries, then GetBuffer (3) and ReleaseBuffer (4).
constexpr int kReleaseBufferSlot = 4;

std::atomic<ReleaseBufferFn> g_original{nullptr};
std::atomic<uint64_t> g_silenced{0};
std::atomic<bool> g_silent{false};
bool g_called = false; // SilenceChecks has run (it runs on one thread, before the engine starts)
bool g_result = false; // SilenceChecks's answer
std::string g_line;    // CheckSoundLine's text, set by SilenceChecks

// Every buffer handed back is marked silent: the audio engine reads it as zeros, whatever was written into it.
HRESULT STDMETHODCALLTYPE SilentReleaseBuffer(IAudioRenderClient *self, UINT32 frames, DWORD flags)
{
	g_silenced.fetch_add(1, std::memory_order_relaxed);
	return g_original.load()(self, frames, flags | AUDCLNT_BUFFERFLAGS_SILENT);
}

std::string HrText(const char *what, HRESULT hr)
{
	char text[128];
	std::snprintf(text, sizeof(text), "%s failed (0x%08lX)", what, (unsigned long)hr);
	return text;
}

// Opens (never starts) a render stream on the default output device to reach the render client's function table, and puts
// SilentReleaseBuffer in its ReleaseBuffer entry. Runs on a thread of its own so that the caller's COM apartment does not matter.
// 1: done, 0: no output device, -1: failed (*detail says why).
int Patch(std::string *detail)
{
	const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	int result = -1;
	do {
		ComPtr<IMMDeviceEnumerator> enumerator;
		HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
		if (FAILED(hr)) {
			*detail = HrText("Creating the device enumerator", hr);
			break;
		}
		ComPtr<IMMDevice> device;
		hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
		if (hr == E_NOTFOUND) {
			*detail = "no sound output device, nothing can be heard";
			result = 0;
			break;
		}
		if (FAILED(hr)) {
			*detail = HrText("Finding the default sound output device", hr);
			break;
		}
		ComPtr<IAudioClient> client;
		hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void **>(client.GetAddressOf()));
		if (FAILED(hr)) {
			*detail = HrText("Opening the sound output device", hr);
			break;
		}
		WAVEFORMATEX *format = nullptr;
		hr = client->GetMixFormat(&format);
		if (FAILED(hr) || !format) {
			*detail = HrText("Reading the sound output device's format", hr);
			break;
		}
		// Not persistent: this stream never plays and never changes a volume, and even so nothing about it is remembered.
		hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_NOPERSIST, 10'000'000, 0, format, nullptr);
		CoTaskMemFree(format);
		if (FAILED(hr)) {
			*detail = HrText("Opening a stream on the sound output device", hr);
			break;
		}
		ComPtr<IAudioRenderClient> render;
		hr = client->GetService(IID_PPV_ARGS(&render));
		if (FAILED(hr)) {
			*detail = HrText("Reaching the stream's render client", hr);
			break;
		}
		void **table = *reinterpret_cast<void ***>(render.Get());
		void **slot = &table[kReleaseBufferSlot];
		// The module holding the table stays loaded for the rest of the process, so the entry cannot go back to the original.
		HMODULE module = nullptr;
		GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
				   reinterpret_cast<LPCWSTR>(table), &module);
		g_original = reinterpret_cast<ReleaseBufferFn>(*slot);
		DWORD old_protect = 0;
		if (!VirtualProtect(slot, sizeof(void *), PAGE_READWRITE, &old_protect)) {
			*detail = HrText("Making the render client's function table writable", HRESULT_FROM_WIN32(GetLastError()));
			break;
		}
		InterlockedExchangePointer(slot, reinterpret_cast<void *>(&SilentReleaseBuffer));
		DWORD unused = 0;
		VirtualProtect(slot, sizeof(void *), old_protect, &unused);
		FlushInstructionCache(GetCurrentProcess(), slot, sizeof(void *));
		wchar_t path[MAX_PATH] = L"";
		if (module)
			GetModuleFileNameW(module, path, MAX_PATH);
		const wchar_t *name = wcsrchr(path, L'\\');
		char narrow[MAX_PATH] = "";
		WideCharToMultiByte(CP_UTF8, 0, name ? name + 1 : path, -1, narrow, MAX_PATH, nullptr, nullptr);
		*detail = std::string("every render buffer of this process is marked silent (the render client of ") +
			  (narrow[0] ? narrow : "an unknown module") + ")";
		result = 1;
	} while (false);
	if (SUCCEEDED(co))
		CoUninitialize();
	return result;
}

} // namespace

bool CheckSoundWanted()
{
	char value[8] = "";
	size_t length = 0;
	return getenv_s(&length, value, sizeof(value), kCheckSoundVariable) == 0 && std::string(value) == "1";
}

bool SilenceChecks(std::string *detail)
{
	if (g_called) {
		if (detail)
			*detail = g_line;
		return g_result;
	}
	g_called = true;
	if (CheckSoundWanted()) {
		g_line = std::string("check sound: real (") + kCheckSoundVariable + "=1); the checks play through the sound output device";
		if (detail)
			*detail = g_line;
		g_result = false;
		return false;
	}
	std::string text;
	int result = -1;
	std::thread([&] { result = Patch(&text); }).join();
	g_silent = result == 1;
	g_line = std::string(result >= 0 ? "check sound: silent: " : "check sound: NOT silent: ") + text + "; set " +
		 kCheckSoundVariable + "=1 for real sound";
	if (detail)
		*detail = g_line;
	g_result = result >= 0;
	return g_result;
}

bool ChecksSilent()
{
	return g_silent.load();
}

uint64_t SilencedBuffers()
{
	return g_silenced.load(std::memory_order_relaxed);
}

std::string CheckSoundLine()
{
	if (!g_called)
		return std::string();
	if (!g_silent.load())
		return g_line;
	return g_line + "; " + std::to_string(SilencedBuffers()) + " render buffers made silent so far";
}

} // namespace yavcu

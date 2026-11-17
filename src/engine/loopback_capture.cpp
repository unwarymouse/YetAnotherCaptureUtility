// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/loopback_capture.h"
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <cstdio>
#include "core/clock.h"

using Microsoft::WRL::ComPtr;

namespace yavcu {

namespace {

std::wstring Wide(const std::string &utf8)
{
	if (utf8.empty())
		return {};
	const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), nullptr, 0);
	std::wstring w((size_t)n, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), w.data(), n);
	return w;
}

std::string HrText(const char *what, HRESULT hr)
{
	char text[128];
	std::snprintf(text, sizeof(text), "%s failed (0x%08lX)", what, (unsigned long)hr);
	return text;
}

} // namespace

LoopbackRecorder::LoopbackRecorder() = default;

LoopbackRecorder::~LoopbackRecorder()
{
	stop();
}

bool LoopbackRecorder::start(const std::string &device_id, uint32_t max_ms, std::string *error)
{
	stop();
	{
		std::lock_guard<std::mutex> lock(mutex_);
		samples_ = TimedSamples{};
	}
	stop_requested_ = false;
	device_period_ms_ = minimum_period_ms_ = stream_latency_ms_ = 0.0;
	open_state_ = 0;
	open_error_.clear();
	running_ = true;
	thread_ = std::thread(&LoopbackRecorder::run, this, device_id, max_ms);
	const uint64_t deadline = NowNs() + 2'000'000'000ull;
	while (open_state_.load() == 0 && NowNs() < deadline)
		Sleep(5);
	if (open_state_.load() == 1)
		return true;
	stop();
	if (error)
		*error = open_state_.load() == 2 ? open_error_ : std::string("the sound device did not open within 2 seconds");
	return false;
}

void LoopbackRecorder::stop()
{
	stop_requested_ = true;
	if (thread_.joinable())
		thread_.join();
	running_ = false;
}

bool LoopbackRecorder::running() const
{
	return running_.load();
}

TimedSamples LoopbackRecorder::take()
{
	std::lock_guard<std::mutex> lock(mutex_);
	TimedSamples out = std::move(samples_);
	samples_ = TimedSamples{};
	return out;
}

void LoopbackRecorder::run(std::string device_id, uint32_t max_ms)
{
	const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	auto fail = [this](const std::string &text) {
		open_error_ = text;
		open_state_ = 2;
	};
	do {
		ComPtr<IMMDeviceEnumerator> enumerator;
		HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
		if (FAILED(hr)) {
			fail(HrText("Creating the device enumerator", hr));
			break;
		}
		ComPtr<IMMDevice> device;
		hr = device_id.empty() || device_id == "default"
			     ? enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)
			     : enumerator->GetDevice(Wide(device_id).c_str(), &device);
		if (FAILED(hr)) {
			fail(HrText("Finding the sound device", hr));
			break;
		}
		ComPtr<IAudioClient> client;
		hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void **>(client.GetAddressOf()));
		if (FAILED(hr)) {
			fail(HrText("Opening the sound device", hr));
			break;
		}
		WAVEFORMATEX *format = nullptr;
		hr = client->GetMixFormat(&format);
		if (FAILED(hr) || !format) {
			fail(HrText("Reading the sound device's format", hr));
			break;
		}
		bool is_float = format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
		bool is_pcm16 = format->wFormatTag == WAVE_FORMAT_PCM && format->wBitsPerSample == 16;
		if (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
			const WAVEFORMATEXTENSIBLE *ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE *>(format);
			is_float = ext->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT && format->wBitsPerSample == 32;
			is_pcm16 = ext->SubFormat == KSDATAFORMAT_SUBTYPE_PCM && format->wBitsPerSample == 16;
		}
		const uint32_t channels = format->nChannels;
		const uint32_t rate = format->nSamplesPerSec;
		if ((!is_float && !is_pcm16) || channels == 0) {
			CoTaskMemFree(format);
			fail("the sound device's format is neither 32-bit float nor 16-bit PCM");
			break;
		}
		hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 10'000'000, 0, format, nullptr);
		CoTaskMemFree(format);
		if (FAILED(hr)) {
			fail(HrText("Starting the recording of the sound device", hr));
			break;
		}
		ComPtr<IAudioCaptureClient> capture;
		hr = client->GetService(IID_PPV_ARGS(&capture));
		if (FAILED(hr) || FAILED(hr = client->Start())) {
			fail(HrText("Starting the recording of the sound device", hr));
			break;
		}
		{
			std::lock_guard<std::mutex> lock(mutex_);
			samples_.rate = rate;
		}
		// The device's own timing, in 100 ns units; a call that fails leaves its figure at 0.
		REFERENCE_TIME default_period = 0, minimum_period = 0, latency = 0;
		if (SUCCEEDED(client->GetDevicePeriod(&default_period, &minimum_period))) {
			device_period_ms_ = (double)default_period / 10'000.0;
			minimum_period_ms_ = (double)minimum_period / 10'000.0;
		}
		if (SUCCEEDED(client->GetStreamLatency(&latency)))
			stream_latency_ms_ = (double)latency / 10'000.0;
		open_state_ = 1;
		const uint64_t end_ns = NowNs() + (uint64_t)max_ms * 1'000'000ull;
		while (!stop_requested_.load() && NowNs() < end_ns) {
			UINT32 packet = 0;
			if (FAILED(capture->GetNextPacketSize(&packet)))
				break;
			if (packet == 0) {
				Sleep(2);
				continue;
			}
			BYTE *data = nullptr;
			UINT32 frames = 0;
			DWORD flags = 0;
			UINT64 qpc = 0;
			if (FAILED(capture->GetBuffer(&data, &frames, &flags, nullptr, &qpc)))
				break;
			{
				std::lock_guard<std::mutex> lock(mutex_);
				// The packet's first sample's time: the counter's value in 100 ns units.
				// A packet with a timestamp error gets no anchor; its samples are timed from the previous anchor.
				if (!(flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR))
					samples_.anchors.emplace_back(samples_.mono.size(), (uint64_t)qpc * 100ull);
				for (UINT32 i = 0; i < frames; ++i) {
					float sum = 0.0f;
					if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT)) {
						for (uint32_t c = 0; c < channels; ++c)
							sum += is_float ? reinterpret_cast<const float *>(data)[(size_t)i * channels + c]
									: (float)reinterpret_cast<const int16_t *>(data)[(size_t)i * channels + c] / 32768.0f;
					}
					samples_.mono.push_back(sum / (float)channels);
				}
			}
			capture->ReleaseBuffer(frames);
		}
		client->Stop();
	} while (false);
	if (open_state_.load() == 0)
		fail("the recording ended before it started");
	if (SUCCEEDED(co))
		CoUninitialize();
	running_ = false;
}

} // namespace yavcu

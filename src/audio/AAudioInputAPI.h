#pragma once

#include "IAudioInputAPI.h"

#include <aaudio/AAudio.h>

// Live microphone capture on Android via the NDK AAudio API.
// The emulated GamePad microphone reads fixed-size blocks of 32kHz mono PCM16 from this device.
class AAudioInputAPI : public IAudioInputAPI
{
public:
	static constexpr const wchar_t* kDeviceIdentifier = L"AndroidMic";

	class AAudioDeviceDescription : public DeviceDescription
	{
	public:
		AAudioDeviceDescription() : DeviceDescription(L"Android microphone") {}
		std::wstring GetIdentifier() const override { return kDeviceIdentifier; }
	};

	AAudioInputAPI(uint32 samplerate, uint32 channels, uint32 samples_per_block, uint32 bits_per_sample);
	~AAudioInputAPI() override;

	AudioInputAPI GetType() const override { return AAudio; }

	bool ConsumeBlock(sint16* data) override;
	bool Play() override;
	bool Stop() override;
	bool IsPlaying() const override { return m_isPlaying; }

	static std::vector<DeviceDescriptionPtr> GetDevices();
	static bool InitializeStatic();

private:
	bool OpenStream();
	void CloseStream();
	void RecoverIfDisconnected();
	void PushSamples(const sint16* samples, sint32 frameCount, sint32 channelCount);

	static aaudio_data_callback_result_t DataCallback(AAudioStream* stream, void* userData, void* audioData, int32_t numFrames);
	static void ErrorCallback(AAudioStream* stream, void* userData, aaudio_result_t error);

	AAudioStream* m_stream = nullptr;
	sint32 m_streamSampleRate = 0;
	sint32 m_streamChannelCount = 1;
	bool m_isPlaying = false;
	std::atomic_bool m_disconnected = false;

	// linear resampler state (only used when the device refuses our requested sample rate)
	double m_resamplePos = 0.0;
	sint16 m_lastSample = 0;

	std::mutex m_bufferMutex;
	std::deque<sint16> m_buffer;
	size_t m_maxBufferedSamples;
};

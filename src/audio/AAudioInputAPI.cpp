#include "AAudioInputAPI.h"

AAudioInputAPI::AAudioInputAPI(uint32 samplerate, uint32 channels, uint32 samples_per_block, uint32 bits_per_sample)
	: IAudioInputAPI(samplerate, channels, samples_per_block, bits_per_sample)
{
	if (bits_per_sample != 16 || channels != 1)
		throw std::runtime_error("AAudio input only supports mono 16-bit capture");

	m_maxBufferedSamples = (size_t)samples_per_block * kBlockCount;

	if (!OpenStream())
		throw std::runtime_error("can't open Android microphone (is the RECORD_AUDIO permission granted?)");
}

AAudioInputAPI::~AAudioInputAPI()
{
	CloseStream();
}

bool AAudioInputAPI::OpenStream()
{
	AAudioStreamBuilder* builder = nullptr;
	aaudio_result_t result = AAudio_createStreamBuilder(&builder);
	if (result != AAUDIO_OK)
	{
		cemuLog_log(LogType::Force, "AAudio: failed to create stream builder: {}", AAudio_convertResultToText(result));
		return false;
	}

	AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_INPUT);
	AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
	AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_NONE);
	AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
	AAudioStreamBuilder_setChannelCount(builder, (int32_t)m_channels);
	AAudioStreamBuilder_setSampleRate(builder, (int32_t)m_samplerate);
	// voice recognition: unprocessed-ish capture tuned for speech, without call-style routing changes
	AAudioStreamBuilder_setInputPreset(builder, AAUDIO_INPUT_PRESET_VOICE_RECOGNITION);
	AAudioStreamBuilder_setDataCallback(builder, DataCallback, this);
	AAudioStreamBuilder_setErrorCallback(builder, ErrorCallback, this);

	result = AAudioStreamBuilder_openStream(builder, &m_stream);
	AAudioStreamBuilder_delete(builder);
	if (result != AAUDIO_OK)
	{
		cemuLog_log(LogType::Force, "AAudio: failed to open input stream: {}", AAudio_convertResultToText(result));
		m_stream = nullptr;
		return false;
	}

	m_streamSampleRate = AAudioStream_getSampleRate(m_stream);
	m_streamChannelCount = std::max<sint32>(1, AAudioStream_getChannelCount(m_stream));
	m_resamplePos = 0.0;
	m_lastSample = 0;
	m_disconnected = false;

	cemuLog_log(LogType::Force, "AAudio: opened microphone ({} Hz, {} channel(s), requested {} Hz)", m_streamSampleRate, m_streamChannelCount, m_samplerate);
	return true;
}

void AAudioInputAPI::CloseStream()
{
	if (!m_stream)
		return;
	AAudioStream_requestStop(m_stream);
	AAudioStream_close(m_stream);
	m_stream = nullptr;
	m_isPlaying = false;

	std::lock_guard lock(m_bufferMutex);
	m_buffer.clear();
}

void AAudioInputAPI::RecoverIfDisconnected()
{
	// the stream becomes unusable when the input device changes (e.g. a headset is plugged in)
	// AAudio requires reopening it from a thread other than its callback thread
	if (!m_disconnected)
		return;
	const bool wasPlaying = m_isPlaying;
	CloseStream();
	if (OpenStream() && wasPlaying)
		Play();
}

void AAudioInputAPI::PushSamples(const sint16* samples, sint32 frameCount, sint32 channelCount)
{
	const float gain = (float)m_volume / 100.0f;
	auto applyGain = [gain](sint32 sample) -> sint16 {
		return (sint16)std::clamp<sint32>((sint32)((float)sample * gain), INT16_MIN, INT16_MAX);
	};
	auto readMono = [&](sint32 frame) -> sint32 {
		// downmix if the device gave us more than one channel
		sint32 sum = 0;
		for (sint32 c = 0; c < channelCount; c++)
			sum += samples[frame * channelCount + c];
		return sum / channelCount;
	};

	std::lock_guard lock(m_bufferMutex);
	if (m_streamSampleRate == (sint32)m_samplerate)
	{
		for (sint32 i = 0; i < frameCount; i++)
			m_buffer.push_back(applyGain(readMono(i)));
	}
	else if (m_streamSampleRate > 0)
	{
		// linear resample from the device rate to the emulated GamePad rate
		const double step = (double)m_streamSampleRate / (double)m_samplerate;
		while (m_resamplePos < (double)frameCount)
		{
			const sint32 idx = (sint32)m_resamplePos;
			const double frac = m_resamplePos - idx;
			const sint32 s0 = idx == 0 ? m_lastSample : readMono(idx - 1);
			const sint32 s1 = readMono(idx);
			m_buffer.push_back(applyGain((sint32)(s0 + (s1 - s0) * frac)));
			m_resamplePos += step;
		}
		m_resamplePos -= (double)frameCount;
		if (frameCount > 0)
			m_lastSample = (sint16)readMono(frameCount - 1);
	}

	// keep latency bounded: drop the oldest samples if the emulator isn't consuming fast enough
	if (m_buffer.size() > m_maxBufferedSamples)
		m_buffer.erase(m_buffer.begin(), m_buffer.begin() + (m_buffer.size() - m_maxBufferedSamples));
}

aaudio_data_callback_result_t AAudioInputAPI::DataCallback(AAudioStream* stream, void* userData, void* audioData, int32_t numFrames)
{
	auto* thisptr = (AAudioInputAPI*)userData;
	thisptr->PushSamples((const sint16*)audioData, numFrames, thisptr->m_streamChannelCount);
	return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

void AAudioInputAPI::ErrorCallback(AAudioStream* stream, void* userData, aaudio_result_t error)
{
	auto* thisptr = (AAudioInputAPI*)userData;
	if (error == AAUDIO_ERROR_DISCONNECTED)
		thisptr->m_disconnected = true;
	else
		cemuLog_log(LogType::Force, "AAudio: microphone stream error: {}", AAudio_convertResultToText(error));
}

bool AAudioInputAPI::ConsumeBlock(sint16* data)
{
	RecoverIfDisconnected();

	std::lock_guard lock(m_bufferMutex);
	const size_t available = std::min(m_buffer.size(), (size_t)m_samplesPerBlock);
	std::copy_n(m_buffer.begin(), available, data);
	m_buffer.erase(m_buffer.begin(), m_buffer.begin() + available);
	// fill the rest with silence if capture hasn't caught up yet
	std::fill(data + available, data + m_samplesPerBlock, (sint16)0);
	return true;
}

bool AAudioInputAPI::Play()
{
	RecoverIfDisconnected();
	if (m_isPlaying)
		return true;
	if (!m_stream)
		return false;

	const aaudio_result_t result = AAudioStream_requestStart(m_stream);
	if (result != AAUDIO_OK)
	{
		cemuLog_log(LogType::Force, "AAudio: failed to start microphone: {}", AAudio_convertResultToText(result));
		return false;
	}
	m_isPlaying = true;
	return true;
}

bool AAudioInputAPI::Stop()
{
	if (!m_isPlaying)
		return true;
	m_isPlaying = false;
	if (m_stream)
		AAudioStream_requestStop(m_stream);

	std::lock_guard lock(m_bufferMutex);
	m_buffer.clear();
	return true;
}

std::vector<IAudioInputAPI::DeviceDescriptionPtr> AAudioInputAPI::GetDevices()
{
	return { std::make_shared<AAudioDeviceDescription>() };
}

bool AAudioInputAPI::InitializeStatic()
{
	// AAudio is part of the NDK since API 26; Cemu's minimum Android API level is higher than that
	return true;
}

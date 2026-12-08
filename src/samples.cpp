// src/samples.cpp
//----------------------------------
// RP Soundboard Source Code
// Copyright (c) 2015 Marius Graefe
// All rights reserved
// Contact: rp_soundboard@mgraefe.de
//----------------------------------


#include "common.h"

#include "inputfile.h"
#include "samples.h"
#include "SoundInfo.h"
#include "ts3log.h"
#include "HighResClock.h"

#include <queue>
#include <vector>
#include <algorithm>
#include <cassert>
#include <math.h>

// #define MEASURE_PERFORMANCE

using std::queue;
using std::vector;

static_assert(sizeof(short) == 2, "Short is weird size");

#if defined(_MSC_VER)
#define ALIGNED_(x) __declspec(align(x))
#elif defined(__GNUC__)
#define ALIGNED_(x) __attribute__ ((aligned(x)))
#else
#error Unknown compiler
#endif

#define ALIGNED_STACK_ARRAY(name, size, alignment) name[size] ALIGNED_(alignment)

#define MAX_SAMPLEBUFFER_SIZE (48000 * 5)
#define AMP_THRESH (SHRT_MAX / 2)


Sampler::Sampler() :
	m_sbCapture(2, MAX_SAMPLEBUFFER_SIZE),
	m_sbPlayback(2, MAX_SAMPLEBUFFER_SIZE),
	m_sampleProducerThread(),
	m_inputFile(nullptr),
	m_peakMeterCapture(0.01f, 0.00005f, 24000),
	m_peakMeterPlayback(0.01f, 0.00005f, 24000),
	m_volumeDivider(1),
	m_globalDbSettingLocal(-1.0),
	m_globalDbSettingRemote(-1.0),
	m_soundDbSetting(0.0),
	m_state(eSILENT),
	m_localPlayback(true)
{
	/* Ensure resources are loaded */
	Q_INIT_RESOURCE(qtres);

	assert(m_state.is_lock_free());
}


Sampler::~Sampler() {}


void Sampler::init()
{
	// The fade out is finished inside the audio thread, the actual stop happens in the thread of the sampler
	connect(this, &Sampler::fadeOutDone, this, &Sampler::stopPlayback, Qt::QueuedConnection);

	m_sampleProducerThread.addBuffer(&m_sbCapture);
	m_sampleProducerThread.addBuffer(&m_sbPlayback, m_localPlayback);
	m_sampleProducerThread.start();
}


void Sampler::shutdown()
{
	std::lock_guard<std::mutex> Lock(m_mutex);

	if (m_inputFile)
	{
		m_inputFile->close();
		delete m_inputFile;
		m_inputFile = nullptr;
	}

	m_sampleProducerThread.stop();
}


#ifdef MEASURE_PERFORMANCE
size_t g_perfMeasureCount = 0;
double g_perfMeasurement = 0.0;
#endif

int Sampler::fetchSamples(
	SampleBuffer& sb, PeakMeter& pm, BufState& bs, short* samples, int count, int channels, bool eraseConsumed,
	int ciLeft, int ciRight, bool overLeft, bool overRight, bool discard
)
{
	if (m_state == ePAUSED)
		return 0;

	SampleBuffer::Lock sbl(sb.getMutex());

	if (sb.avail() == 0)
		return 0;

	// Muted for others: the samples are consumed (so the sound keeps running) but nothing is mixed into the stream
	if (discard)
	{
		// At another speed more or fewer source frames are used up for the same amount of output
		const double discardRate = (double)m_rate.load();
		const double wanted = bs.frac + (double)count * discardRate;
		const int skip = std::min((int)wanted, sb.avail());
		bs.frac = skip < (int)wanted ? 0.0 : wanted - (double)skip;
		bs.pos += skip;
		bs.ramp = std::max<int64_t>(0, bs.ramp - skip);
		sb.consume(nullptr, skip, true);
		m_lastConsumed = skip;
		return std::max(1, (int)((double)skip / discardRate));
	}

	if (overLeft)
	{
		if (channels == 1)
			memset(samples, 0, count * sizeof(short));
		else
			for (int i = 0; i < count; i++)
				samples[i * channels + ciLeft] = 0;
	}

	if (overRight && channels > 1)
		for (int i = 0; i < count; i++)
			samples[i * channels + ciRight] = 0;

	const int write = std::min(count, sb.avail());

	const short* const in = sb.getBufferData();
	short* const out = samples;

	// Fade in at the start, fade out at the end and while stopping
	const int64_t fadeN = m_fadeSamples;
	const bool ramping = m_fadingOut;
	const int64_t rampTotal = std::max<int64_t>(1, m_rampTotal);
	const int64_t endPos = m_endSamples;
	const float duckTarget = m_duckTarget;
	const float duckCoeff = m_duckCoeff;
	const bool needGain = fadeN > 0 || ramping || duckTarget != 1.0f || bs.duck != 1.0f;
	const float baseFactor = m_volumeFactor;
	auto nextGain = [&]() -> float
	{
		float g = 1.0f;
		if (fadeN > 0)
		{
			const int64_t rel = bs.pos - m_startSamples;
			if (rel < fadeN)
				g = std::min(g, (float)std::max<int64_t>(rel, 0) / (float)fadeN);
			if (endPos > 0)
			{
				const int64_t rem = endPos - bs.pos;
				if (rem < fadeN)
					g = std::min(g, (float)std::max<int64_t>(rem, 0) / (float)fadeN);
			}
		}
		if (ramping)
		{
			g *= (float)std::max<int64_t>(bs.ramp, 0) / (float)rampTotal;
			if (bs.ramp > 0)
				--bs.ramp;
		}
		// Fade to level: one pole smoothing towards the wanted gain, so it glides instead of jumping
		if (bs.duck != duckTarget)
		{
			bs.duck += (duckTarget - bs.duck) * duckCoeff;
			if (fabsf(duckTarget - bs.duck) < 0.0005f)
				bs.duck = duckTarget;
		}
		g *= bs.duck;
		return g;
	};

	// Another speed than normal: read the input with linear interpolation, so every output frame can use a
	// fractional position inside the input
	const double rate = (double)m_rate.load();
	if (rate == 1.0)
		bs.frac = 0.0;
	if (rate != 1.0 || bs.frac != 0.0)
	{
		const int avail = sb.avail();
		const bool inputDone = m_inputFile && m_inputFile->done();
		const int64_t basePos = bs.pos;
		double pos = bs.frac;
		int produced = 0;

		while (produced < count)
		{
			const int i0 = (int)pos;
			if (i0 >= avail)
				break;
			const bool haveNext = i0 + 1 < avail;
			if (!haveNext && !inputDone)
				break; // The next frame has not been decoded yet

			const float t = (float)(pos - (double)i0);
			const short* a = in + i0 * 2;
			const short* b = haveNext ? a + 2 : a;
			const float l = (float)a[0] + (float)(b[0] - a[0]) * t;
			const float r = (float)a[1] + (float)(b[1] - a[1]) * t;

			bs.pos = basePos + i0;
			const float vf = needGain ? baseFactor * nextGain() : baseFactor;
			if (channels == 1)
			{
				float sample = out[produced] + vf * (l + r) * 0.5f;
				pm.process(sample);
				out[produced] = pm.limit(sample, AMP_THRESH);
			}
			else
			{
				float sample0 = out[produced * channels + ciLeft] + vf * l;
				float sample1 = out[produced * channels + ciRight] + vf * r;
				pm.process(fabs(sample0) > fabs(sample1) ? sample0 : sample1);
				out[produced * channels + ciLeft] = pm.limit(sample0, AMP_THRESH);
				out[produced * channels + ciRight] = pm.limit(sample1, AMP_THRESH);
			}
			pos += rate;
			++produced;
		}

		const int consumed = std::min(avail, (int)pos);
		bs.frac = (int)pos > avail ? 0.0 : pos - (double)consumed;
		bs.pos = basePos + consumed;
		sb.consume(nullptr, consumed, true);
		m_lastConsumed = consumed;
		return produced;
	}

#ifdef MEASURE_PERFORMANCE
	std::chrono::time_point<HighResClock> start, end;
	start = HighResClock::now();
#endif

	if (channels == 1)
	{
		for (int i = 0; i < write; i++)
		{
			const float vf = needGain ? baseFactor * nextGain() : baseFactor;
			bs.pos++;
			float sample = out[i] + vf * (float(in[i * 2]) + float(in[i * 2 + 1])) * 0.5f;
			pm.process(sample);
			out[i] = pm.limit(sample, AMP_THRESH);
		}
	}
	else
	{
		for (int i = 0; i < write; i++)
		{
			const float vf = needGain ? baseFactor * nextGain() : baseFactor;
			bs.pos++;
			float sample0 = out[i * channels + ciLeft] + vf * float(in[i * 2]);
			float sample1 = out[i * channels + ciRight] + vf * float(in[i * 2 + 1]);
			pm.process(fabs(sample0) > fabs(sample1) ? sample0 : sample1);
			out[i * channels + ciLeft] = pm.limit(sample0, AMP_THRESH);
			out[i * channels + ciRight] = pm.limit(sample1, AMP_THRESH);
		}
	}

	sb.consume(nullptr, write, true);
	m_lastConsumed = write;

#ifdef MEASURE_PERFORMANCE
	end = HighResClock::now();
	std::chrono::duration<double> elapsed = end - start;
	g_perfMeasurement += elapsed.count();
	if (++g_perfMeasureCount >= 1000)
	{
		logInfo(
			"Avg. time in fetchSamples: %f us, volume: %f, limiter: %f",
			g_perfMeasurement / (double)g_perfMeasureCount * 1000000.0, m_volumeFactor,
			std::min(AMP_THRESH / m_peakMeterPlayback.getOutput(), 1.0f)
		);
		g_perfMeasureCount = 0;
		g_perfMeasurement = 0.0;
	}
#endif
	return write;
}


int Sampler::findChannelId(unsigned int channel, const unsigned int* channelSpeakerArray, int count)
{
	for (int i = 0; i < count; i++)
		if (channelSpeakerArray[i] & channel)
			return i;
	return 0;
}


int Sampler::fetchInputSamples(short* samples, int count, int channels, bool* finished)
{
	std::lock_guard<std::mutex> Lock(m_mutex);

	setVolumeDb(m_globalDbSettingRemote + m_soundDbSetting);
	const bool muteOthers = m_muteOthers;
	int written = fetchSamples(
		m_sbCapture, m_peakMeterCapture, m_capState, samples, count, channels, true, 0, 1, m_muteMyself, m_muteMyself,
		muteOthers
	);

	// What is sent to the server defines how far the sound has been played
	if (written > 0 && m_state == ePLAYING)
		m_positionSamples += m_lastConsumed;

	// Fade out for stopping is done, the sound can be stopped now
	if (m_fadingOut && m_state == ePLAYING && m_capState.ramp <= 0 && !m_fadeDoneEmitted.exchange(true))
		emit fadeOutDone();

	if (m_state == ePLAYING && m_inputFile && m_inputFile->done())
	{
		SampleBuffer::Lock sbl(m_sbCapture.getMutex());
		if (m_sbCapture.avail() == 0)
		{
			m_state = eSILENT;
			if (finished)
				*finished = true;
			emit onStopPlaying();
			emit onSoundFinished(false);
		}
	}

	// Nothing of the sound is sent to the server while it is muted for others
	return muteOthers ? 0 : written;
}


int Sampler::fetchOutputSamples(
	short* samples, int count, int channels, const unsigned int* channelSpeakerArray, unsigned int* channelFillMask
)
{
	std::lock_guard<std::mutex> Lock(m_mutex);

	const unsigned int bitMaskLeft = SPEAKER_FRONT_LEFT | SPEAKER_HEADPHONES_LEFT;
	const unsigned int bitMaskRight = SPEAKER_FRONT_RIGHT | SPEAKER_HEADPHONES_RIGHT;
	int ciLeft = findChannelId(bitMaskLeft, channelSpeakerArray, channels);
	int ciRight = findChannelId(bitMaskRight, channelSpeakerArray, channels);
	setVolumeDb(m_globalDbSettingLocal + m_soundDbSetting);
	int written = fetchSamples(
		m_sbPlayback, m_peakMeterPlayback, m_playState, samples, count, channels, true, ciLeft, ciRight,
		(*channelFillMask & bitMaskLeft) == 0, (*channelFillMask & bitMaskRight) == 0, false
	);

	if (written > 0)
		*channelFillMask |= (bitMaskLeft | bitMaskRight);

	// Previews are only played locally, so the local playback defines the position
	if (written > 0 && m_state == ePLAYING_PREVIEW)
		m_positionSamples += m_lastConsumed;

	if (m_fadingOut && m_state == ePLAYING_PREVIEW && m_playState.ramp <= 0 && !m_fadeDoneEmitted.exchange(true))
		emit fadeOutDone();

	if (m_state == ePLAYING_PREVIEW && m_inputFile && m_inputFile->done())
	{
		SampleBuffer::Lock sbl(m_sbPlayback.getMutex());
		if (m_sbPlayback.avail() == 0)
		{
			m_state = eSILENT;
			emit onStopPlaying();
			emit onSoundFinished(true);
		}
	}

	return written;
}


bool Sampler::playFile(const SoundInfo& sound)
{
	m_replayLeft = m_replayCount.load();
	return playSoundInternal(sound, false);
}


bool Sampler::playPreview(const SoundInfo& sound)
{
	m_replayLeft = 0;
	return playSoundInternal(sound, true);
}


void Sampler::stopPlayback()
{
	std::lock_guard<std::mutex> Lock(m_mutex);
	stopSoundInternal();
}

#define VOLUMESCALER_EXPONENT 1.0
#define VOLUMESCALER_DB_MIN -28.0
void Sampler::setVolumeRemote(int vol)
{
	double v = (double)vol / 100.0;
	double db = pow(1.0 - v, VOLUMESCALER_EXPONENT) * VOLUMESCALER_DB_MIN;
	m_globalDbSettingRemote = db;
	setVolumeDb(m_globalDbSettingRemote + m_soundDbSetting);
}


void Sampler::setVolumeLocal(int vol)
{
	double v = (double)vol / 100.0;
	double db = pow(1.0 - v, VOLUMESCALER_EXPONENT) * VOLUMESCALER_DB_MIN;
	m_globalDbSettingLocal = db;
	setVolumeDb(m_globalDbSettingLocal + m_soundDbSetting);
}


void Sampler::setLocalPlayback(bool enabled)
{
	m_localPlayback = enabled;
	m_sampleProducerThread.setBufferEnabled(&m_sbPlayback, enabled);
}


void Sampler::setMuteMyself(bool enabled)
{
	m_muteMyself = enabled;
}


void Sampler::setMuteOthers(bool enabled)
{
	m_muteOthers = enabled;
}


void Sampler::setFadeSeconds(int seconds)
{
	m_fadeSamples = std::max(0, seconds) * sampleRate;
}


void Sampler::setPlaybackRate(double rate)
{
	m_rate = (float)std::min(2.0, std::max(0.5, rate));
}


void Sampler::fadeToLevel(int percent, double seconds)
{
	const float target = (float)std::min(100, std::max(0, percent)) / 100.0f;

	// A one pole filter is at ~98% of the way after four time constants
	const double tau = std::max(0.05, seconds) / 4.0;
	m_duckCoeff = (float)(1.0 - exp(-1.0 / (tau * (double)sampleRate)));
	m_duckTarget = target;
}


void Sampler::stopPlaybackFaded()
{
	std::lock_guard<std::mutex> Lock(m_mutex);

	const int64_t fadeN = m_fadeSamples;
	const state_e state = m_state;

	// No fade configured, nothing playing, or already fading (second click on stop): stop right now
	if (fadeN <= 0 || (state != ePLAYING && state != ePLAYING_PREVIEW) || m_fadingOut)
	{
		stopSoundInternal();
		return;
	}

	m_replayLeft = 0; // Stopping by hand also ends the replays
	m_rampTotal = fadeN;
	m_capState.ramp = fadeN;
	m_playState.ramp = fadeN;
	m_fadeDoneEmitted = false;
	m_fadingOut = true;
}


void Sampler::setReplayCount(int count)
{
	m_replayCount = std::max(0, count);
}


bool Sampler::takeReplay()
{
	int left = m_replayLeft;
	while (left > 0)
	{
		if (m_replayLeft.compare_exchange_weak(left, left - 1))
			return true;
	}
	return false;
}


void Sampler::clearReplay()
{
	m_replayLeft = 0;
}


bool Sampler::replayCurrent()
{
	SoundInfo sound;
	{
		std::lock_guard<std::mutex> Lock(m_mutex);
		sound = m_currentSound;
	}
	if (sound.filename.isEmpty())
		return false;
	return playSoundInternal(sound, false);
}


void Sampler::setVolumeDb(double decibel)
{
	double factor = pow(10.0, decibel / 10.0);
	m_volumeFactor = (float)factor;
	m_volumeDivider = (int)(factor * (1 << volumeScaleExp) + 0.5);
}


void Sampler::stopSoundInternal()
{
	if (m_inputFile)
	{
		m_state = eSILENT;
		m_fadingOut = false;
		m_duckTarget = 1.0f;
		m_capState = BufState();
		m_playState = BufState();
		m_sampleProducerThread.setSource(nullptr);
		m_inputFile->close();
		delete m_inputFile;
		m_inputFile = nullptr;
		m_positionSamples = 0;
		m_durationSamples = 0;

		// Clear buffers
		SampleBuffer::Lock sblc(m_sbCapture.getMutex());
		SampleBuffer::Lock sblp(m_sbPlayback.getMutex());
		m_sbCapture.consume(nullptr, m_sbCapture.avail());
		m_sbPlayback.consume(nullptr, m_sbPlayback.avail());

		emit onStopPlaying();
	}
}


bool Sampler::playSoundInternal(const SoundInfo& sound, bool preview)
{
	std::lock_guard<std::mutex> Lock(m_mutex);

	stopSoundInternal();

	m_inputFile = CreateInputFileFFmpeg();

	if (m_inputFile->open(sound.filename.toUtf8(), sound.getStartTime(), sound.getPlayTime()) != 0)
	{
		delete m_inputFile;
		m_inputFile = nullptr;
		return false;
	}

	m_soundDbSetting = (double)sound.volume;
	setVolumeDb(m_globalDbSettingLocal + m_soundDbSetting);

	m_durationSamples = m_inputFile->outputSamplesEstimation();
	m_positionSamples = (int64_t)(sound.getStartTime() * (double)sampleRate + 0.5);

	// Fade in / fade out bookkeeping
	m_currentSound = sound;
	m_fadingOut = false;
	m_duckTarget = 1.0f; // every new sound starts at its normal level
	m_fadeDoneEmitted = false;
	m_startSamples = m_positionSamples;
	m_capState = BufState();
	m_playState = BufState();
	m_capState.pos = m_playState.pos = m_startSamples;
	const double playTime = sound.getPlayTime();
	m_endSamples = playTime > 0.0 ? m_startSamples + (int64_t)(playTime * (double)sampleRate + 0.5)
								  : (int64_t)m_durationSamples;

	SampleBuffer::Lock sblc(m_sbCapture.getMutex());
	SampleBuffer::Lock sblp(m_sbPlayback.getMutex());

	// Clear buffers
	m_sbCapture.consume(nullptr, m_sbCapture.avail());
	m_sbPlayback.consume(nullptr, m_sbPlayback.avail());

	if (preview)
	{
		m_state = ePLAYING_PREVIEW;
		m_sampleProducerThread.setBufferEnabled(&m_sbCapture, false);
		m_sampleProducerThread.setBufferEnabled(&m_sbPlayback, true);
	}
	else
	{
		m_state = ePLAYING;
		m_sampleProducerThread.setBufferEnabled(&m_sbCapture, true);
	}

	m_sampleProducerThread.setSource(m_inputFile);

	emit onStartPlaying(preview, sound.filename);

	return true;
}


bool Sampler::canSeek() const
{
	const state_e state = m_state;
	return m_durationSamples > 0 && (state == ePLAYING || state == ePAUSED || state == ePLAYING_PREVIEW);
}


double Sampler::getPlaybackDuration() const
{
	return (double)m_durationSamples / (double)sampleRate;
}


double Sampler::getPlaybackPosition() const
{
	int64_t pos = m_positionSamples;
	const int64_t duration = m_durationSamples;
	if (duration > 0 && pos > duration)
		pos = duration;
	return (double)pos / (double)sampleRate;
}


bool Sampler::seekPlayback(double seconds)
{
	std::lock_guard<std::mutex> Lock(m_mutex);

	const state_e state = m_state;
	if (!m_inputFile || (state != ePLAYING && state != ePAUSED && state != ePLAYING_PREVIEW))
		return false;

	const int64_t durationSamples = m_durationSamples;
	if (durationSamples <= 0)
		return false;

	// Don't seek right to the very end, there would be nothing left to hear
	const double maxSeconds = std::max(0.0, (double)durationSamples / (double)sampleRate - 0.05);
	seconds = std::min(std::max(seconds, 0.0), maxSeconds);

	// Stop the producer thread while we seek and throw away the samples of the old position, otherwise it might
	// push samples of the old position into the buffers after we cleared them (or read while we are seeking)
	bool success = false;
	m_sampleProducerThread.runExclusive(
		[&]()
		{
			if (m_inputFile->seek(seconds) != 0)
				return;

			SampleBuffer::Lock sblc(m_sbCapture.getMutex());
			SampleBuffer::Lock sblp(m_sbPlayback.getMutex());
			m_sbCapture.consume(nullptr, m_sbCapture.avail());
			m_sbPlayback.consume(nullptr, m_sbPlayback.avail());
			success = true;
		}
	);

	if (success)
	{
		m_positionSamples = (int64_t)(seconds * (double)sampleRate + 0.5);
		m_capState.pos = m_playState.pos = m_positionSamples;
	}

	return success;
}


void Sampler::pausePlayback()
{
	std::lock_guard<std::mutex> Lock(m_mutex);
	if (m_state == ePLAYING)
	{
		m_state = ePAUSED;
		emit onPausePlaying();
	}
}


void Sampler::unpausePlayback()
{
	std::lock_guard<std::mutex> Lock(m_mutex);
	if (m_state == ePAUSED)
	{
		m_state = ePLAYING;
		emit onUnpausePlaying();
	}
}

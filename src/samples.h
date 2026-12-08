// src/samples.h
//----------------------------------
// RP Soundboard Source Code
// Copyright (c) 2015 Marius Graefe
// All rights reserved
// Contact: rp_soundboard@mgraefe.de
//----------------------------------

#pragma once

#include <QObject>

#include "SampleBuffer.h"
#include "SampleProducerThread.h"
#include "peakmeter.h"
#include "SoundInfo.h"

#include <mutex>
#include <atomic>

class InputFile;
class SoundInfo;


class Sampler : public QObject
{
	Q_OBJECT

  public:
	enum state_e
	{
		eSILENT = 0,
		ePLAYING,
		ePAUSED,
		ePLAYING_PREVIEW,
	};

  public:
	Sampler();
	~Sampler();
	void init();
	void shutdown();
	int fetchInputSamples(short* samples, int count, int channels, bool* finished);
	int fetchOutputSamples(
		short* samples, int count, int channels, const unsigned int* channelSpeakerArray, unsigned int* channelFillMask
	);
	bool playFile(const SoundInfo& sound);
	bool playPreview(const SoundInfo& sound);
	void stopPlayback();
	void setVolumeLocal(int vol);
	void setVolumeRemote(int vol);
	void setLocalPlayback(bool enabled);
	void setMuteMyself(bool enabled);

	// Hides the sound from everybody else on the server, you still hear it locally
	void setMuteOthers(bool enabled);

	// Fade in at the start, fade out at the end and when stopping with stopPlaybackFaded(). 0 = off
	void setFadeSeconds(int seconds);
	void stopPlaybackFaded();

	// Playback speed of the running and all following sounds: 0.5 = half speed, 2.0 = double speed.
	// The pitch changes with the speed, like a record that is played faster or slower.
	void setPlaybackRate(double rate);
	double getPlaybackRate() const
	{
		return (double)m_rate.load();
	}

	// Gradual level change while a sound is playing: moves the volume of the running sound smoothly to
	// percent (0..100) of its normal level within about `seconds`. 100 brings it back to normal.
	void fadeToLevel(int percent, double seconds);
	int getLevelTarget() const
	{
		return (int)(m_duckTarget.load() * 100.0f + 0.5f);
	}

	bool isFadingOut() const
	{
		return m_fadingOut;
	}

	// Replay: how many extra times a sound is repeated after it has been played once
	void setReplayCount(int count);
	bool takeReplay(); // Consumes one pending replay, false if there is none left
	void clearReplay();
	bool replayCurrent(); // Starts the last played sound again (without resetting the replay counter)

	void pausePlayback();
	void unpausePlayback();
	inline state_e getState() const
	{
		return m_state;
	}

	// Sample rate of everything that runs through the sampler
	static constexpr int sampleRate = 48000;

	// Seeking. All positions/durations are in seconds and refer to the position inside the sound file.
	// Position and duration getters are cheap and can be called from any thread.
	bool seekPlayback(double seconds);
	double getPlaybackPosition() const;
	double getPlaybackDuration() const; // <= 0 if the length of the file is unknown
	bool canSeek() const;

  signals:
	void onStartPlaying(bool preview, QString filename);
	void onStopPlaying();
	void onPausePlaying();
	void onUnpausePlaying();
	void onSoundFinished(bool preview); // The sound reached its end by itself (not stopped by the user)
	void fadeOutDone();

  private:
	struct BufState
	{
		int64_t pos = 0; // Position (in samples of the sound file) of the next sample that leaves this buffer
		int64_t ramp = 0; // Remaining samples of the fade out ramp when stopping
		double frac = 0.0; // Fractional read position inside the input buffer (playback speed)
		float duck = 1.0f; // Current gain of the "fade to level" (follows m_duckTarget smoothly)
	};

	void stopSoundInternal();
	bool playSoundInternal(const SoundInfo& sound, bool preview);
	void setVolumeDb(double decibel);
	int fetchSamples(
		SampleBuffer& sb, PeakMeter& pm, BufState& bs, short* samples, int count, int channels, bool eraseConsumed,
		int ciLeft, int ciRight, bool overLeft, bool overRight, bool discard
	);
	int findChannelId(unsigned int channel, const unsigned int* channelSpeakerArray, int count);
	inline short scale(int val) const
	{
		return (short)((val * m_volumeDivider) >> volumeScaleExp);
	}

  private:
	SampleBuffer m_sbCapture;
	SampleBuffer m_sbPlayback;
	SampleProducerThread m_sampleProducerThread;
	InputFile* m_inputFile;
	PeakMeter m_peakMeterCapture;
	PeakMeter m_peakMeterPlayback;
	int m_volumeDivider;
	float m_volumeFactor;
	static const int volumeScaleExp = 12;
	double m_globalDbSettingLocal;
	double m_globalDbSettingRemote;
	double m_soundDbSetting;
	std::mutex m_mutex;
	std::atomic<state_e> m_state;
	bool m_localPlayback;
	bool m_muteMyself;
	std::atomic<int64_t> m_positionSamples{0}; // Position of the sound file that has been played so far
	std::atomic<int64_t> m_durationSamples{0}; // Length of the whole sound file, 0 if unknown

	// Mute for others, fade and replay
	std::atomic<bool> m_muteOthers{false};
	std::atomic<int> m_fadeSamples{0};
	std::atomic<bool> m_fadingOut{false};
	std::atomic<float> m_rate{1.0f}; // Playback speed
	int m_lastConsumed = 0; // Source frames the last fetchSamples() call used up (differs from what it wrote when the speed is not 1)
	std::atomic<float> m_duckTarget{1.0f}; // Wanted gain of "fade to level"
	std::atomic<float> m_duckCoeff{0.0f}; // Per sample smoothing factor, derived from the fade time
	std::atomic<bool> m_fadeDoneEmitted{false};
	std::atomic<int> m_replayCount{0};
	std::atomic<int> m_replayLeft{0};
	int64_t m_rampTotal = 1;
	int64_t m_startSamples = 0; // Where the sound started (crop start)
	int64_t m_endSamples = 0; // Where the sound ends (crop end or end of file), 0 if unknown
	BufState m_capState; // Samples that are sent to the server
	BufState m_playState; // Samples that are played locally
	SoundInfo m_currentSound;
};

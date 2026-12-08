// src/ConfigModel.h
//----------------------------------
// RP Soundboard Source Code
// Copyright (c) 2015 Marius Graefe
// All rights reserved
// Contact: rp_soundboard@mgraefe.de
//----------------------------------


#pragma once

#include <vector>
#include <array>
#include "SoundInfo.h"
#include "Theme.h"
#include <QString>
#include <memory>
#include <set>
#include "common.h"

class ConfigModel
{
  public:
	enum notifications_e
	{
		NOTIFY_SET_SOUND,
		NOTIFY_SET_ROWS,
		NOTIFY_SET_COLS,
		NOTIFY_SET_VOLUME_LOCAL,
		NOTIFY_SET_VOLUME_REMOTE,
		NOTIFY_SET_PLAYBACK_LOCAL,
		NOTIFY_SET_MUTE_MYSELF_DURING_PB,
		NOTIFY_SET_WINDOW_SIZE,
		NOTIFY_SET_BUBBLE_BUTTONS_BUILD,
		NOTIFY_SET_BUBBLE_STOP_BUILD,
		NOTIFY_SET_BUBBLE_COLS_BUILD,
		NOTIFY_SET_SHOW_HOTKEYS_ON_BUTTONS,
		NOTIFY_SET_HOTKEYS_ENABLED,
		NOTIFY_SET_NEXT_UPDATE_CHECK,
		NOTIFY_SET_THEME_MODE,
		NOTIFY_SET_FADE_SECONDS,
		NOTIFY_SET_MUTE_OTHERS,
		NOTIFY_SET_REPLAY_COUNT,
		NOTIFY_SET_SHUFFLE,
		NOTIFY_SET_CONFIGS, /* number of configurations or a configuration name changed */
	};

	class Observer
	{
	  public:
		virtual ~Observer() {}
		virtual void notify(ConfigModel& model, notifications_e what, int data) = 0;
	};

  public:
	ConfigModel();

	void readConfig(const QString& file = QString());
	void writeConfig(const QString& file = QString());

	void notifyAllEvents();

	static QString GetConfigPath();
	static QString GetFullConfigPath();

	QString getFileName(int itemId) const;
	void setFileName(int itemId, const QString& fn);

	const SoundInfo* getSoundInfo(int itemId) const;
	void setSoundInfo(int itemId, const SoundInfo& info);

	inline int getRows() const
	{
		return m_rows[m_activeConfig];
	}
	void setRows(int n);

	inline int getCols() const
	{
		return m_cols[m_activeConfig];
	}
	void setCols(int n);

	inline int getVolumeLocal() const
	{
		return m_volumeLocal;
	}
	void setVolumeLocal(int val);

	inline int getVolumeRemote() const
	{
		return m_volumeRemote;
	}
	void setVolumeRemote(int val);

	inline bool getPlaybackLocal() const
	{
		return m_playbackLocal;
	}
	void setPlaybackLocal(bool val);

	inline int getFadeSeconds() const
	{
		return m_fadeSeconds;
	}
	void setFadeSeconds(int seconds);

	inline bool getMuteOthers() const
	{
		return m_muteOthers;
	}
	void setMuteOthers(bool val);

	inline int getReplayCount() const
	{
		return m_replayCount;
	}
	void setReplayCount(int count);

	inline bool getShuffle() const
	{
		return m_shuffle;
	}
	void setShuffle(bool val);

	inline bool getMuteMyselfDuringPb() const
	{
		return m_muteMyselfDuringPb;
	}
	void setMuteMyselfDuringPb(bool val);

	void getWindowSize(int* width, int* height) const;
	void setWindowSize(int width, int height);

	inline int getBubbleButtonsBuild() const
	{
		return m_bubbleButtonsBuild;
	}
	void setBubbleButtonsBuild(int build);

	inline int getBubbleStopBuild() const
	{
		return m_bubbleStopBuild;
	}
	void setBubbleStopBuild(int build);

	inline int getBubbleColsBuild() const
	{
		return m_bubbleColsBuild;
	}
	void setBubbleColsBuild(int build);

	inline bool getShowHotkeysOnButtons() const
	{
		return m_showHotkeysOnButtons;
	}
	void setShowHotkeysOnButtons(bool show);

	inline bool getHotkeysEnabled() const
	{
		return m_hotkeysEnabled;
	}
	void setHotkeysEnabled(bool enabled);

	void addObserver(Observer* obs);
	void remObserver(Observer* obs);

	void setConfiguration(int config);
	int getConfiguration();

	/* Configurations can be added, renamed and removed at runtime (at least one stays) */
	int getNumConfigs() const
	{
		return (int)m_sounds.size();
	}
	int addConfiguration();
	bool removeConfiguration(int config);
	QString getConfigName(int config) const; /* custom name or "Config N" */
	bool hasCustomConfigName(int config) const;
	void setConfigName(int config, const QString& name); /* empty = back to the default name */

	const std::vector<SoundInfo>& sounds() const
	{
		return m_sounds[m_activeConfig];
	}
	int numSounds() const
	{
		return (int)sounds().size();
	}

	uint getNextUpdateCheck() const
	{
		return m_nextUpdateCheck;
	}
	void setNextUpdateCheck(uint time);

	ThemeMode getThemeMode() const
	{
		return m_themeMode;
	}
	void setThemeMode(ThemeMode mode);

  private:
	std::vector<SoundInfo>& sounds()
	{
		return m_sounds[m_activeConfig];
	}
	void notify(notifications_e what, int data);
	std::vector<SoundInfo> getInitialSounds();
	std::vector<SoundInfo> readConfiguration(QSettings& settings, const QString& name, bool useInitialSounds);
	void writeConfiguration(QSettings& settings, const QString& name, const std::vector<SoundInfo>& sounds);

	std::vector<Observer*> m_obs;
	std::vector<std::vector<SoundInfo>> m_sounds;
	std::vector<QString> m_configNames;
	int m_activeConfig;

	std::vector<int> m_rows;
	std::vector<int> m_cols;
	int m_volumeLocal;
	int m_volumeRemote;
	bool m_playbackLocal;
	bool m_muteMyselfDuringPb;
	int m_fadeSeconds;
	bool m_muteOthers;
	int m_replayCount;
	bool m_shuffle;
	int m_windowWidth;
	int m_windowHeight;

	int m_bubbleButtonsBuild;
	int m_bubbleStopBuild;
	int m_bubbleColsBuild;

	bool m_showHotkeysOnButtons;
	bool m_hotkeysEnabled;

	uint m_nextUpdateCheck;
	ThemeMode m_themeMode;
};

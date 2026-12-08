// src/ClassicMainWindow.h
//----------------------------------
// RP Soundboard Source Code
// Copyright (c) 2015 Marius Graefe
// All rights reserved
// Contact: rp_soundboard@mgraefe.de
//----------------------------------

#pragma once

#include <QDialog>
#include <QWidget>
#include <QGridLayout>
#include <QPushButton>
#include <QBoxLayout>
#include <QMenu>
#include <QPointer>
#include <QTimer>
#include <QList>
#include <QUrl>
#include <QRadioButton>
#include <QSlider>
#include <QLabel>
#include <QListWidget>
#include <QSpinBox>
#include <QCheckBox>
#include <QToolButton>
#include <random>
#include <vector>


#include "ui_MainWindow.h"
#include "ConfigModel.h"
#include "Theme.h"

class SpeechBubble;
class ExpandableSection;
class SoundButton;

namespace Ui
{
class ClassicMainWindow;
}

class ClassicMainWindow : public QWidget
{
	Q_OBJECT

  public:
	explicit ClassicMainWindow(ConfigModel* model, QWidget* parent = 0);

	void createBubbles();

	virtual ~ClassicMainWindow();

	static QString getShortcutString(const char* internalName);
	static QString getShortcutString(size_t buttonId);
	static QString getConfigShortcutString(int cfg);
	static void openHotkeySetDialog(size_t buttonId, QWidget* parent);
	void onHotkeyRecordedEvent(const char* keyword, const char* key);

	void setConfiguration(int cfg);
	bool hotkeysEnabled();

	void setServerConnected(bool connected);

	// Used by the window that hosts both interfaces: only the visible interface reacts to the end of a sound
	void setUiActive(bool active)
	{
		m_uiActive = active;
	}
	// Shows a configuration that was selected somewhere else, without touching the model
	void syncConfiguration(int cfg);

  protected:
	virtual void closeEvent(QCloseEvent* evt) override;
	virtual void showEvent(QShowEvent* evt) override;

  private slots:
	void onClickedPlay();
	void onClickedStop();
	void onUpdateVolumeLocal(int val);
	void onUpdateVolumeRemote(int val);
	void onUpdateMuteLocally(bool val);
	void onUpdateCols(int val);
	void onUpdateRows(int val);
	void onUpdateMuteMyself(bool val);
	void showButtonContextMenu(const QPoint& point);
	void showStopButtonContextMenu(const QPoint& point);
	void showPauseButtonContextMenu(const QPoint& point);
	void onStartPlayingSound(bool preview, QString filename);
	void onStopPlayingSound();
	void onPausePlayingSound();
	void onUnpausePlayingSound();
	void onPlayingIconTimer();
	void onUpdateShowHotkeysOnButtons(bool val);
	void onUpdateHotkeysDisabled(bool val);
	void onButtonFileDropped(const QList<QUrl>& urls);
	void onButtonPausePressed();
	void onButtonDroppedOnButton(SoundButton* button);
	void onFilterEditTextChanged(const QString& filter);
	void onVolumeSliderContextMenuLocal(const QPoint& point);
	void onVolumeSliderContextMenuRemote(const QPoint& point);

	void onSoundFinished(bool preview);
	void onClickedNext();
	void onShuffleToggled(bool on);
	void onReplayChanged(int value);
	void onFadeChanged(int value);
	void onMuteOthersToggled(bool on);
	void onQueueMove(int delta);
	void onQueueRemove();
	void onQueueClear();
	void onQueueContextMenu(const QPoint& point);
	void onQueueItemDoubleClicked(QListWidgetItem* item);

	void onSeekTimer();
	void onSeekSliderMoved(int value);
	void onSeekSliderReleased();
	void onSeekActionTriggered(int action);

	void onSetConfig();
	void onConfigHotkey();

	void onSaveModel();
	void onLoadModel();
	void onThemeButtonClicked();

  signals:
	void hotkeyRecordedEvent(QString keyword, QString key);
	void configurationChanged(int cfg);

  private:
	void showSetHotkeyMenu(const char* hotkeyName, const QPoint& point);
	void setPlayingLabelIcon(int index);
	void playSound(size_t buttonId);
	void chooseFile(size_t buttonId);

	void setButtonFile(size_t buttonId, const QString& fn, bool askForDisablingCrop = true);

	void openAdvanced(size_t buttonId);
	void deleteButton(size_t buttonId);
	void createButtons();
	void createConfigButtons();
	void updateButtonText(int i);
	void openHotkeySetDialog(size_t buttonId);
	void openButtonColorDialog(size_t buttonId);
	QString unescapeCustomText(const QString& text);
	void applyTheme(ThemeMode mode);
	void createSeekBar();
	void createLogo();
	void createExtrasRow();
	void createQueueSection();
	void addToQueue(size_t buttonId);
	void updateQueueTitle();
	void sortQueue(int mode);
	bool playQueueRow(int row);
	bool playNextFromQueue();
	bool playRandomSound();
	QString queueItemName(const SoundInfo& info);
	void updateSeekBar(bool force);
	void resetSeekBar();
	void seekToSliderPosition();
	static QString formatPlaybackTime(double seconds);

	class ModelObserver : public ConfigModel::Observer
	{
	  public:
		ModelObserver(ClassicMainWindow& parent) :
			p(parent)
		{
		}
		void notify(ConfigModel& model, ConfigModel::notifications_e what, int data) override;

	  private:
		ClassicMainWindow& p;
	};

	bool m_uiActive = true;
	Ui::MainWindow* ui;
	std::vector<SoundButton*> m_buttons;
	ConfigModel* m_model;
	QBoxLayout* m_configArea;
	ModelObserver m_modelObserver;
	QMenu m_buttonContextMenu;
	QPointer<SpeechBubble> m_buttonBubble;
	QPointer<SpeechBubble> m_notConnectedBubble;
	QPointer<SpeechBubble> m_colsBubble;
	QPointer<SpeechBubble> m_stopBubble;
	QAction* actSetHotkey;
	ExpandableSection* settingsSection;
	ExpandableSection* configsSection;
	QTimer* playingIconTimer;
	QTimer* m_seekTimer;
	QLabel* m_logoLabel;
	QWidget* m_seekWidget;
	QWidget* m_extrasWidget;
	QToolButton* m_shuffleButton;
	QSpinBox* m_replaySpin;
	QSpinBox* m_fadeSpin;
	QCheckBox* m_muteOthersCheck;
	QToolButton* m_nextButton;
	ExpandableSection* m_queueSection;
	QListWidget* m_queueList;
	bool m_queueAutoOpened = false;
	std::vector<int> m_shuffleBag;
	int m_shuffleBagConfig = -1;
	int m_lastShuffleIndex = -1;
	std::mt19937 m_rng;
	QSlider* m_seekSlider;
	QLabel* m_seekPositionLabel;
	QLabel* m_seekDurationLabel;
	qint64 m_seekDurationMs;
	int playingIconIndex;
	QIcon m_pauseIcon;
	QIcon m_playIcon;
	std::array<QRadioButton*, NUM_CONFIGS> m_configRadioButtons;
	std::array<QPushButton*, NUM_CONFIGS> m_configHotkeyButtons;
	QPushButton* m_themeButton;
	std::array<QPixmap, 4> m_speakerPixmapsLight;
	std::array<QPixmap, 4> m_speakerPixmapsDark;
};

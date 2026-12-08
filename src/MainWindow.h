// src/MainWindow.h
//----------------------------------
// RP Soundboard Source Code
// Copyright (c) 2015 Marius Graefe
// All rights reserved
// Contact: rp_soundboard@mgraefe.de
//----------------------------------
//
// New interface: library grid with covers, sidebar, configuration panel, player bar with gradual
// "fade to level", and the queue as a floating panel.

#pragma once

#include <QButtonGroup>
#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPointer>
#include <QComboBox>
#include <QHash>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QWidget>
#include <array>
#include <random>
#include <vector>

#include "ConfigModel.h"
#include "Theme.h"

class SpeechBubble;
class ClassicMainWindow;
class SoundGridView;
class SoundSlotModel;
class SoundFilterProxy;
class QVBoxLayout;
class QueuePopup;
class QueueListWidget;

class MainWindow : public QWidget
{
	Q_OBJECT

  public:
	explicit MainWindow(ConfigModel* model, QWidget* parent = 0);

	void createBubbles();

	virtual ~MainWindow();

	static QString getShortcutString(const char* internalName);
	static QString getShortcutString(size_t buttonId);
	static QString getConfigShortcutString(int cfg);
	static void openHotkeySetDialog(size_t buttonId, QWidget* parent);
	void onHotkeyRecordedEvent(const char* keyword, const char* key);

	void setConfiguration(int cfg);
	bool hotkeysEnabled();

	void setServerConnected(bool connected);

  protected:
	virtual void closeEvent(QCloseEvent* evt) override;
	virtual void showEvent(QShowEvent* evt) override;
	virtual void resizeEvent(QResizeEvent* evt) override;

  private slots:
	void onClickedStop();
	void onUpdateVolumeLocal(int val);
	void onUpdateVolumeRemote(int val);
	void onUpdateMuteLocally(bool val);
	void onUpdateCols(int val);
	void onUpdateRows(int val);
	void onUpdateMuteMyself(bool val);
	void onStartPlayingSound(bool preview, QString filename);
	void onStopPlayingSound();
	void onPausePlayingSound();
	void onUnpausePlayingSound();
	void onUpdateShowHotkeysOnButtons(bool val);
	void onUpdateHotkeysDisabled(bool val);
	void onButtonPausePressed();
	void onSearchTextChanged(const QString& text);

	void onSoundFinished(bool preview);
	void onClickedNext();
	void onShuffleToggled(bool on);
	void onReplayChanged(int value);
	void onFadeChanged(int value);
	void onMuteOthersToggled(bool on);

	// Gradual fade of the running sound to a chosen level
	void onFadeToLevel();
	void onFadeToNormal();
	void onSpeedChanged(int index);

	void onQueueMove(int delta);
	void onQueueRemove();
	void onQueueClear();
	void onQueueContextMenu(const QPoint& point);
	void onQueueItemDoubleClicked(QListWidgetItem* item);
	void onQueueSlotDropped(int slot, int row);

	void onSeekTimer();
	void onSeekSliderMoved(int value);
	void onSeekSliderReleased();
	void onSeekActionTriggered(int action);

	void onSaveModel();
	void onLoadModel();
	void onThemeButtonClicked();
	void onStyleButtonClicked();
	void onClassicConfigChanged(int cfg);

	void onGridClicked(const QModelIndex& index);
	void onGridContextMenu(const QPoint& point);
	void onGridFavoriteToggled(int slot);
	void onGridSlotsDropped(int source, int target);
	void onGridFilesDropped(int target, const QList<QUrl>& urls);
	void onAddFiles();
	void onAddFolder();
	void onCoverReady(const QString& filename);

  signals:
	void hotkeyRecordedEvent(QString keyword, QString key);

  private:
	void buildUi();
	QWidget* createTopBar();
	QWidget* createSidebar();
	QWidget* createLibraryPage();
	QWidget* createSettingsPage();
	QWidget* createRightPanel();
	void syncConfigList();
	void addConfigRow(int index);
	void renameConfig(int index);
	void deleteConfig(int index);
	void onAddConfig();
	QString configStatusText(int cfg) const;
	QWidget* createPlayerBar();
	void createQueuePopup();

	void showSetHotkeyMenu(const char* hotkeyName, const QPoint& point);
	void showSlotContextMenu(int slot, const QPoint& globalPos);
	void playSound(size_t buttonId);
	void chooseFile(size_t buttonId);
	void chooseCover(size_t buttonId);
	void setButtonFile(size_t buttonId, const QString& fn, bool askForDisablingCrop = true);
	void fillSlots(const QStringList& files);
	QStringList collectAudioFiles(const QString& path) const;

	void openAdvanced(size_t buttonId);
	void deleteButton(size_t buttonId);
	void openHotkeySetDialog(size_t buttonId);
	void openButtonColorDialog(size_t buttonId);

	void setClassicUi(bool classic);
	void applyTheme(ThemeMode mode);
	void refreshIcons();
	void scheduleRefresh();
	void refreshNow();
	void updateCounts();
	void setPage(int navIndex);

	void toggleQueuePopup();
	void showQueuePopup();
	void addToQueue(size_t buttonId);
	QListWidgetItem* makeQueueItem(const SoundInfo& info);
	SoundInfo queueInfo(const QListWidgetItem* item) const;
	void dropQueueItem(QListWidgetItem* item);
	void ensureClassic();
	void destroyClassic();
	void refreshQueueIcons();
	void updateQueueTitle();
	void sortQueue(int mode);
	bool playQueueRow(int row);
	bool playNextFromQueue();
	bool playRandomSound();
	QString queueItemName(const SoundInfo& info);
	QString titleForFile(const QString& filename) const;
	void updateNowCover();
	void setNowText(const QString& title, const QString& sub);

	void updateSeekBar(bool force);
	void resetSeekBar();
	void seekToSliderPosition();
	static QString formatPlaybackTime(double seconds);

	void loadUiPrefs();
	void saveUiPrefs();

	class ModelObserver : public ConfigModel::Observer
	{
	  public:
		ModelObserver(MainWindow& parent) :
			p(parent)
		{
		}
		void notify(ConfigModel& model, ConfigModel::notifications_e what, int data) override;

	  private:
		MainWindow& p;
	};

	ConfigModel* m_model;
	ModelObserver m_modelObserver;
	QPointer<SpeechBubble> m_buttonBubble;
	QPointer<SpeechBubble> m_notConnectedBubble;
	QPointer<SpeechBubble> m_colsBubble;
	QPointer<SpeechBubble> m_stopBubble;

	// Library
	SoundSlotModel* m_slotModel = nullptr;
	SoundFilterProxy* m_proxy = nullptr;
	SoundGridView* m_view = nullptr;
	QStackedWidget* m_pages = nullptr;
	QLineEdit* m_search = nullptr;
	QLabel* m_libTitle = nullptr;
	QLabel* m_statusLabel = nullptr;
	QLabel* m_countLabel = nullptr;
	QSlider* m_sizeSlider = nullptr;
	QToolButton* m_gridModeBtn = nullptr;
	QToolButton* m_listModeBtn = nullptr;
	QTimer* m_refreshTimer = nullptr;

	// Sidebar / panels
	struct NavEntry
	{
		QPushButton* button;
		int glyph;
		QString title;
	};
	std::vector<NavEntry> m_nav;
	QButtonGroup* m_navGroup = nullptr;
	QPushButton* m_addButton = nullptr;
	QPushButton* m_queueButton = nullptr;
	QPushButton* m_themeButton = nullptr;
	QPushButton* m_styleButton = nullptr;
	std::vector<QPushButton*> m_configButtons;
	std::vector<QToolButton*> m_configHotkeyButtons; // nullptr for configs without a hotkey slot
	std::vector<QWidget*> m_configRows;
	QButtonGroup* m_configGroup = nullptr;
	QVBoxLayout* m_configListLayout = nullptr;
	QWidget* m_configListHost = nullptr;
	QPushButton* m_addConfigButton = nullptr;
	QCheckBox* m_muteLocallyCheck = nullptr;
	QCheckBox* m_muteMyselfCheck = nullptr;
	QCheckBox* m_muteOthersCheck = nullptr;

	// Settings page
	QSpinBox* m_rowsSpin = nullptr;
	QSpinBox* m_colsSpin = nullptr;
	QLabel* m_slotsLabel = nullptr;
	QCheckBox* m_showHotkeysCheck = nullptr;
	QCheckBox* m_disableHotkeysCheck = nullptr;
	QSpinBox* m_fadeSpin = nullptr;
	QSpinBox* m_levelSecondsSpin = nullptr;

	// Player bar
	QLabel* m_nowCover = nullptr;
	QLabel* m_nowTitle = nullptr;
	QLabel* m_nowSub = nullptr;
	QPushButton* m_stopBtn = nullptr;
	QPushButton* m_pauseBtn = nullptr;
	QPushButton* m_nextBtn = nullptr;
	QToolButton* m_shuffleButton = nullptr;
	bool m_shuffleStartupDone = false;
	bool m_shownOnce = false;
	QSpinBox* m_replaySpin = nullptr;
	QComboBox* m_speedBox = nullptr;
	QSpinBox* m_levelSpin = nullptr;
	QPushButton* m_levelBtn = nullptr;
	QPushButton* m_levelResetBtn = nullptr;
	QLabel* m_levelInfo = nullptr;
	QSlider* m_volLocal = nullptr;
	QSlider* m_volRemote = nullptr;
	QSlider* m_seekSlider = nullptr;
	QLabel* m_seekPositionLabel = nullptr;
	QLabel* m_seekDurationLabel = nullptr;
	QTimer* m_seekTimer = nullptr;
	qint64 m_seekDurationMs = 0;
	QString m_nowFile;
	QString m_nowTitleFull;
	QIcon m_pauseIcon;
	QIcon m_playIcon;

	// Queue
	QueuePopup* m_queuePopup = nullptr;
	QueueListWidget* m_queueList = nullptr;
	bool m_queueAutoOpened = false;
	// The queue items only hold a number, the sounds themselves live here. Custom types inside the items
	// can not be serialized when the user drags items around, which made reordering unstable.
	QHash<int, SoundInfo> m_queueInfos;
	int m_queueNextKey = 1;
	std::vector<int> m_shuffleBag;
	int m_shuffleBagConfig = -1;
	int m_lastShuffleIndex = -1;
	std::mt19937 m_rng;

	// Settings of the new interface
	int m_levelTarget = 40;
	int m_levelSeconds = 3;
	bool m_dark = true;
	bool m_connected = false; // last known connection state, handed to the original interface when it is created
	bool m_uiActive = true; // false while the original interface is shown
	bool m_classicUi = false; // true = the original interface is shown instead of the new one

	// Both interfaces live in this window and share the same ConfigModel
	QStackedWidget* m_uiStack = nullptr;
	QWidget* m_modernRoot = nullptr;
	ClassicMainWindow* m_classic = nullptr;
	QWidget* m_classicStrip = nullptr;
};

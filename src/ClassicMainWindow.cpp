// src/ClassicMainWindow.cpp
//----------------------------------
// RP Soundboard Source Code
// Copyright (c) 2015 Marius Graefe
// All rights reserved
// Contact: rp_soundboard@mgraefe.de
//----------------------------------

#include "common.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QResizeEvent>
#include <QMessageBox>
#include <QPropertyAnimation>
#include <QColorDialog>
#include <QImage>
#include <QPixmap>
#include <QPainter>
#include <QPainterPath>
#include <QSlider>
#include <QLabel>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QStyle>
#include <QStyleOptionSlider>
#include <QCollator>
#include <QMenu>
#include <QListWidgetItem>
#include <algorithm>
#include <climits>
#include <cmath>

#include "ClassicMainWindow.h"
#include "ConfigModel.h"
#include "Theme.h"
#include "main.h"
#include "SoundSettings.h"
#include "ts3log.h"
#include "SpeechBubble.h"
#include "buildinfo.h"
#include "plugin.h"
#include "ExpandableSection.h"
#include "samples.h"
#include "SoundButton.h"

#ifdef _WIN32
#include "Windows.h"
#endif

Q_DECLARE_METATYPE(SoundInfo)

enum button_choices_e
{
	BC_CHOOSE = 0,
	BC_ADVANCED,
	BC_SET_HOTKEY,
	BC_SET_COLOR,
	BC_QUEUE,
	BC_DELETE,
};


/**
 * Slider that jumps straight to the position that was clicked, instead of moving one page step towards it.
 * Dragging the handle still works as usual afterwards.
 */
class SeekSlider : public QSlider
{
  public:
	using QSlider::QSlider;

  protected:
	void mousePressEvent(QMouseEvent* evt) override
	{
		if (evt->button() == Qt::LeftButton && maximum() > minimum())
		{
			QStyleOptionSlider opt;
			initStyleOption(&opt);
			const QRect groove = style()->subControlRect(QStyle::CC_Slider, &opt, QStyle::SC_SliderGroove, this);
			const QRect handle = style()->subControlRect(QStyle::CC_Slider, &opt, QStyle::SC_SliderHandle, this);
			if (!handle.contains(evt->pos()))
			{
				const int span = std::max(1, groove.width() - handle.width());
				const int pos = evt->pos().x() - groove.x() - handle.width() / 2;
				// Move the handle under the mouse cursor, the default handling below then starts dragging it
				setValue(QStyle::sliderValueFromPosition(minimum(), maximum(), pos, span, opt.upsideDown));
			}
		}
		QSlider::mousePressEvent(evt);
	}
};


static QPixmap recolorPixmapWhite(const QPixmap& source)
{
	QImage image = source.toImage().convertToFormat(QImage::Format_ARGB32);
	for (int y = 0; y < image.height(); ++y)
	{
		QRgb* row = reinterpret_cast<QRgb*>(image.scanLine(y));
		for (int x = 0; x < image.width(); ++x)
			row[x] = qRgba(255, 255, 255, qAlpha(row[x]));
	}
	return QPixmap::fromImage(image);
}


static QPixmap makeSunPixmap(int size, const QColor& color)
{
	const qreal dpr = 2.0;
	QPixmap pixmap(static_cast<int>(size * dpr), static_cast<int>(size * dpr));
	pixmap.setDevicePixelRatio(dpr);
	pixmap.fill(Qt::transparent);

	QPainter p(&pixmap);
	p.setRenderHint(QPainter::Antialiasing);

	const QPointF center(size / 2.0, size / 2.0);
	const qreal bodyRadius = size * 0.22;
	const qreal rayInner = size * 0.32;
	const qreal rayOuter = size * 0.46;
	const qreal rayWidth = std::max(1.2, size * 0.09);

	p.setPen(Qt::NoPen);
	p.setBrush(color);
	p.drawEllipse(center, bodyRadius, bodyRadius);

	QPen pen(color);
	pen.setWidthF(rayWidth);
	pen.setCapStyle(Qt::RoundCap);
	p.setPen(pen);
	constexpr qreal kQuarterPi = 0.7853981633974483;
	for (int i = 0; i < 8; ++i)
	{
		const qreal angle = i * kQuarterPi;
		const qreal c = std::cos(angle);
		const qreal s = std::sin(angle);
		p.drawLine(QPointF(center.x() + rayInner * c, center.y() + rayInner * s),
			QPointF(center.x() + rayOuter * c, center.y() + rayOuter * s));
	}

	return pixmap;
}


static QPixmap makeMoonPixmap(int size, const QColor& color)
{
	const qreal dpr = 2.0;
	QPixmap pixmap(static_cast<int>(size * dpr), static_cast<int>(size * dpr));
	pixmap.setDevicePixelRatio(dpr);
	pixmap.fill(Qt::transparent);

	QPainter p(&pixmap);
	p.setRenderHint(QPainter::Antialiasing);

	const QPointF center(size / 2.0 + 2 , size / 2.0);
	const qreal radius = size * 0.42;
	const qreal cutDx = size * 0.35;
	const qreal cutDy = size * -0.2;

	QPainterPath full;
	full.addEllipse(center, radius, radius);
	QPainterPath cut;
	cut.addEllipse(QPointF(center.x() + cutDx, center.y() + cutDy), radius, radius);

	p.setPen(Qt::NoPen);
	p.setBrush(color);
	p.drawPath(full.subtracted(cut));

	return pixmap;
}


ClassicMainWindow::ClassicMainWindow(ConfigModel* model, QWidget* parent /*= 0*/) :
	QWidget(parent),
	ui(new Ui::MainWindow),
	m_model(model),
	m_modelObserver(*this),
	m_buttonBubble(nullptr)
{
	/* Ensure resources are loaded */
	Q_INIT_RESOURCE(qtres);

	m_pauseIcon = QIcon(":/icon/img/pausebutton_32.png");
	m_playIcon = QIcon(":/icon/img/playarrow_32.png");

	for (int i = 0; i < 4; ++i)
	{
		m_speakerPixmapsLight[i] = QPixmap(QString(":/icon/img/speaker_icon_%1_64.png").arg(i));
		m_speakerPixmapsDark[i] = recolorPixmapWhite(m_speakerPixmapsLight[i]);
	}

	ui->setupUi(this);
	// setAttribute(Qt::WA_DeleteOnClose);

	createConfigButtons();

	m_themeButton = new QPushButton(this);
	m_themeButton->setFixedSize(28, 28);
	m_themeButton->setIconSize(QSize(20, 20));
	m_themeButton->setToolTip("Toggle dark/light mode");
	connect(m_themeButton, &QPushButton::clicked, this, &ClassicMainWindow::onThemeButtonClicked);
	ui->mainControlLineLayout->addWidget(m_themeButton);

	m_rng.seed(std::random_device{}());
	qRegisterMetaType<SoundInfo>("SoundInfo");

	createSeekBar();
	createLogo();
	createExtrasRow();
	createQueueSection();

	settingsSection = new ExpandableSection("Settings", 200, this);
	settingsSection->setContentLayout(*ui->settingsWidget->layout());
	layout()->addWidget(settingsSection);

	configsSection = new ExpandableSection("Configurations", 200, this);
	configsSection->setContentLayout(*ui->configsWidget->layout());
	layout()->addWidget(configsSection);

	QAction* actChooseFile = new QAction("Choose File", this);
	actChooseFile->setData((int)BC_CHOOSE);
	m_buttonContextMenu.addAction(actChooseFile);

	QAction* actAdvancedOpts = new QAction("Advanced Options", this);
	actAdvancedOpts->setData((int)BC_ADVANCED);
	m_buttonContextMenu.addAction(actAdvancedOpts);

	actSetHotkey = new QAction("Set Hotkey", this);
	actSetHotkey->setData((int)BC_SET_HOTKEY);
	m_buttonContextMenu.addAction(actSetHotkey);

	QAction* actSetColor = new QAction("Set Color", this);
	actSetColor->setData((int)BC_SET_COLOR);
	m_buttonContextMenu.addAction(actSetColor);

	QAction* actQueue = new QAction("Add to Queue", this);
	actQueue->setData((int)BC_QUEUE);
	m_buttonContextMenu.addAction(actQueue);

	QAction* actDeleteButton = new QAction("Danger: Reset Button", this);
	actDeleteButton->setData((int)BC_DELETE);
	m_buttonContextMenu.addAction(actDeleteButton);

	createButtons();

	ui->b_stop->setContextMenuPolicy(Qt::CustomContextMenu);
	ui->b_pause->setContextMenuPolicy(Qt::CustomContextMenu);
	ui->cb_mute_locally->setContextMenuPolicy(Qt::CustomContextMenu);
	ui->cb_mute_myself->setContextMenuPolicy(Qt::CustomContextMenu);
	ui->sl_volumeLocal->setContextMenuPolicy(Qt::CustomContextMenu);
	ui->sl_volumeRemote->setContextMenuPolicy(Qt::CustomContextMenu);

	connect(ui->b_stop, SIGNAL(clicked()), this, SLOT(onClickedStop()));
	connect(
		ui->b_stop, SIGNAL(customContextMenuRequested(const QPoint&)), this,
		SLOT(showStopButtonContextMenu(const QPoint&))
	);
	connect(ui->b_pause, SIGNAL(clicked()), this, SLOT(onButtonPausePressed()));
	connect(
		ui->b_pause, SIGNAL(customContextMenuRequested(const QPoint&)), this,
		SLOT(showPauseButtonContextMenu(const QPoint&))
	);
	connect(ui->sl_volumeLocal, SIGNAL(valueChanged(int)), this, SLOT(onUpdateVolumeLocal(int)));
	connect(ui->sl_volumeRemote, SIGNAL(valueChanged(int)), this, SLOT(onUpdateVolumeRemote(int)));
	connect(ui->cb_mute_locally, SIGNAL(clicked(bool)), this, SLOT(onUpdateMuteLocally(bool)));
	connect(ui->sb_rows, SIGNAL(valueChanged(int)), this, SLOT(onUpdateRows(int)));
	connect(ui->sb_cols, SIGNAL(valueChanged(int)), this, SLOT(onUpdateCols(int)));
	connect(ui->cb_mute_myself, SIGNAL(clicked(bool)), this, SLOT(onUpdateMuteMyself(bool)));
	connect(ui->cb_show_hotkeys_on_buttons, SIGNAL(clicked(bool)), this, SLOT(onUpdateShowHotkeysOnButtons(bool)));
	connect(ui->cb_disable_hotkeys, SIGNAL(clicked(bool)), this, SLOT(onUpdateHotkeysDisabled(bool)));
	connect(ui->filterEdit, SIGNAL(textChanged(const QString&)), this, SLOT(onFilterEditTextChanged(const QString&)));
	connect(
		ui->cb_mute_locally, &QCheckBox::customContextMenuRequested, [this](const QPoint& point)
		{ this->showSetHotkeyMenu(HOTKEY_MUTE_ON_MY_CLIENT, ui->cb_mute_locally->mapToGlobal(point)); }
	);
	connect(
		ui->cb_mute_myself, &QCheckBox::customContextMenuRequested, [this](const QPoint& point)
		{ this->showSetHotkeyMenu(HOTKEY_MUTE_MYSELF, ui->cb_mute_myself->mapToGlobal(point)); }
	);
	connect(
		ui->sl_volumeLocal, &QSlider::customContextMenuRequested, this, &ClassicMainWindow::onVolumeSliderContextMenuLocal
	);
	connect(
		ui->sl_volumeRemote, &QSlider::customContextMenuRequested, this, &ClassicMainWindow::onVolumeSliderContextMenuRemote
	);

	/* Load/Save Model */
	connect(ui->pushLoad, SIGNAL(released()), this, SLOT(onLoadModel()));
	connect(ui->pushSave, SIGNAL(released()), this, SLOT(onSaveModel()));

	ui->playingIconLabel->hide();
	ui->playingLabel->setText("");
	playingIconTimer = new QTimer(this);
	playingIconTimer->setInterval(150);
	connect(playingIconTimer, SIGNAL(timeout()), this, SLOT(onPlayingIconTimer()));

	Sampler* sampler = sb_getSampler();
	connect(
		sampler, SIGNAL(onStartPlaying(bool, QString)), this, SLOT(onStartPlayingSound(bool, QString)),
		Qt::QueuedConnection
	);
	connect(sampler, SIGNAL(onStopPlaying()), this, SLOT(onStopPlayingSound()), Qt::QueuedConnection);
	connect(sampler, &Sampler::onSoundFinished, this, &ClassicMainWindow::onSoundFinished, Qt::QueuedConnection);
	connect(
		sampler, SIGNAL(onPausePlaying()), this, SLOT(onPausePlayingSound())
	); // No queued connection since signal is emitted from GUI Thread
	connect(
		sampler, SIGNAL(onUnpausePlaying()), this, SLOT(onUnpausePlayingSound())
	); // No queued connection since signal is emitted from GUI Thread

	createBubbles();

	m_model->addObserver(&m_modelObserver);

	// Show the configuration that is active right now (the interface can be created while the plugin is running)
	setConfiguration(m_model->getConfiguration());

	applyTheme(m_model->getThemeMode());
}

void ClassicMainWindow::setConfiguration(int cfg)
{
	if (cfg < 0 || cfg >= NUM_CONFIGS || cfg >= m_model->getNumConfigs())
	{
		logError("Invalid config id: %i", cfg);
		return;
	}

	m_configRadioButtons[cfg]->setChecked(true);
	m_model->setConfiguration(cfg);
	ui->labelStatus->setText(QString("Configuration %1").arg(cfg + 1));
	emit configurationChanged(cfg);
}


void ClassicMainWindow::syncConfiguration(int cfg)
{
	if (cfg < 0 || cfg >= NUM_CONFIGS)
		return;
	m_configRadioButtons[cfg]->setChecked(true);
	ui->labelStatus->setText(QString("Configuration %1").arg(cfg + 1));
}

void ClassicMainWindow::setServerConnected(bool connected)
{
	m_notConnectedBubble->setTempHidden(connected);
	for (SpeechBubble* bubble : {m_buttonBubble, m_stopBubble, m_colsBubble})
		if (bubble)
			bubble->setTempHidden(!connected);

	setEnabled(connected);
}


void ClassicMainWindow::onSetConfig()
{
	QRadioButton* button = qobject_cast<QRadioButton*>(sender());
	int configId = button->property("configId").toInt();
	setConfiguration(configId);
}

void ClassicMainWindow::onConfigHotkey()
{
	QPushButton* button = qobject_cast<QPushButton*>(sender());
	int configId = button->property("configId").toInt();

	char buf[16];
	sb_getInternalConfigHotkeyName(configId, buf);
	ts3Functions.requestHotkeyInputDialog(getPluginID(), buf, configId, this);
}


ClassicMainWindow::~ClassicMainWindow()
{
	m_model->remObserver(&m_modelObserver);
	delete ui;
}

void ClassicMainWindow::onSaveModel()
{
	QString fn = QFileDialog::getSaveFileName(this, tr("Choose File to Save"), QString(), tr("Ini Files (*.ini)"));
	if (fn.isNull())
		return;
	m_model->writeConfig(fn);
}

void ClassicMainWindow::onLoadModel()
{
	QString fn = QFileDialog::getOpenFileName(this, tr("Choose File to Load"), QString(), tr("Ini Files (*.ini)"));
	if (fn.isNull())
		return;
	m_model->readConfig(fn);
}

void ClassicMainWindow::closeEvent(QCloseEvent*)
{
	m_model->setWindowSize(size().width(), size().height());
}

void ClassicMainWindow::onClickedPlay()
{
	QPushButton* button = dynamic_cast<QPushButton*>(sender());
	size_t buttonId =
		std::find_if(m_buttons.begin(), m_buttons.end(), [button](SoundButton* b) { return b == button; }) -
		m_buttons.begin();

	playSound(buttonId);
}


void ClassicMainWindow::onClickedStop()
{
	// Fades out first if a fade time is set
	sb_stopPlaybackFaded();
}


void ClassicMainWindow::onUpdateVolumeLocal(int val)
{
	m_model->setVolumeLocal(val);
}


void ClassicMainWindow::onUpdateVolumeRemote(int val)
{
	m_model->setVolumeRemote(val);
}


void ClassicMainWindow::onUpdateMuteLocally(bool val)
{
	m_model->setPlaybackLocal(!val);
}


void ClassicMainWindow::onUpdateCols(int val)
{
	m_model->setCols(val);
}


void ClassicMainWindow::onUpdateRows(int val)
{
	m_model->setRows(val);
}


void ClassicMainWindow::onUpdateMuteMyself(bool val)
{
	m_model->setMuteMyselfDuringPb(val);
}


void ClassicMainWindow::createButtons()
{
	for (SoundButton* button : m_buttons)
		delete button;
	m_buttons.clear();

	int numRows = m_model->getRows();
	int numCols = m_model->getCols();

	for (int i = 0; i < numRows; i++)
	{
		for (int j = 0; j < numCols; j++)
		{
			SoundButton* elem = new SoundButton(this);
			elem->setProperty("buttonId", (int)m_buttons.size());
			elem->setText("(no file)");
			elem->setEnabled(true);
			QSizePolicy policy(QSizePolicy::Ignored, QSizePolicy::Expanding);
			policy.setRetainSizeWhenHidden(true);
			elem->setSizePolicy(policy);
			ui->gridLayout->addWidget(elem, i, j);
			connect(elem, SIGNAL(clicked()), this, SLOT(onClickedPlay()));
			elem->setContextMenuPolicy(Qt::CustomContextMenu);
			connect(
				elem, SIGNAL(customContextMenuRequested(const QPoint&)), this,
				SLOT(showButtonContextMenu(const QPoint&))
			);
			connect(elem, SIGNAL(fileDropped(QList<QUrl>)), this, SLOT(onButtonFileDropped(QList<QUrl>)));
			connect(elem, SIGNAL(buttonDropped(SoundButton*)), this, SLOT(onButtonDroppedOnButton(SoundButton*)));

			elem->updateGeometry();
			m_buttons.push_back(elem);
		}
	}

	for (int i = 0; i < (int)m_buttons.size(); i++)
		updateButtonText(i);

	if (m_buttonBubble)
		m_buttonBubble->attachTo(m_buttons[0]);
}


void ClassicMainWindow::createConfigButtons()
{
	for (int i = 0; i < NUM_CONFIGS; i++)
	{
		m_configRadioButtons[i] = new QRadioButton(this);
		m_configRadioButtons[i]->setText(m_model->getConfigName(i));
		m_configRadioButtons[i]->setProperty("configId", i);
		m_configRadioButtons[i]->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
		ui->configsGrid->addWidget(m_configRadioButtons[i], 0, i, Qt::AlignCenter);
		connect(m_configRadioButtons[i], SIGNAL(clicked()), this, SLOT(onSetConfig()));

		m_configHotkeyButtons[i] = new QPushButton(this);
		m_configHotkeyButtons[i]->setText("Set hotkey");
		m_configHotkeyButtons[i]->setProperty("configId", i);
		m_configHotkeyButtons[i]->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		m_configHotkeyButtons[i]->setToolTipDuration(0);
		m_configHotkeyButtons[i]->setToolTip(getConfigShortcutString(i));
		ui->configsGrid->addWidget(m_configHotkeyButtons[i], 1, i, Qt::AlignCenter);
		connect(m_configHotkeyButtons[i], SIGNAL(clicked()), this, SLOT(onConfigHotkey()));

		ui->configsWidget->updateGeometry();
	}
}


bool ClassicMainWindow::hotkeysEnabled()
{
	return m_model->getHotkeysEnabled();
}

void ClassicMainWindow::updateButtonText(int i)
{
	if (i >= (int)m_buttons.size())
		return;

	QString text;
	const SoundInfo* info = m_model->getSoundInfo(i);
	if (info && !info->filename.isEmpty())
	{
		if (!info->customText.isEmpty())
			text = unescapeCustomText(info->customText);
		else
			text = QFileInfo(info->filename).baseName();
	}
	else
		text = "(no file)";

	if (m_model->getShowHotkeysOnButtons())
	{
		QString shortcut = getShortcutString(i);
		if (shortcut.length() > 0)
			text = text + "\n" + shortcut;
	}
	m_buttons[i]->setText(text);
	m_buttons[i]->setBackgroundColor(info ? info->customColor : QColor(0, 0, 0, 0));
}


void ClassicMainWindow::showButtonContextMenu(const QPoint& point)
{
	QPushButton* button = dynamic_cast<QPushButton*>(sender());
	size_t buttonId =
		std::find_if(m_buttons.begin(), m_buttons.end(), [button](SoundButton* b) { return b == button; }) -
		m_buttons.begin();

	QString shortcutName = getShortcutString(buttonId);
	QString hotkeyText = "Set hotkey (Current: " + (shortcutName.isEmpty() ? QString("None") : shortcutName) + ")";
	actSetHotkey->setText(hotkeyText);

	QPoint globalPos = m_buttons[buttonId]->mapToGlobal(point);
	QAction* action = m_buttonContextMenu.exec(globalPos);
	if (action)
	{
		bool ok = false;
		int choice = action->data().toInt(&ok);
		if (ok)
		{
			switch (choice)
			{
			case BC_CHOOSE:
				chooseFile(buttonId);
				break;
			case BC_ADVANCED:
				openAdvanced(buttonId);
				break;
			case BC_SET_HOTKEY:
				openHotkeySetDialog(buttonId);
				break;
			case BC_SET_COLOR:
				openButtonColorDialog(buttonId);
				break;
			case BC_QUEUE:
				addToQueue(buttonId);
				break;
			case BC_DELETE:
				deleteButton(buttonId);
				break;
			default:
				break;
			}
		}
		else
			logError("Invalid user data in context menu");
	}
}


void ClassicMainWindow::setPlayingLabelIcon(int index)
{
	bool dark = themeIsDark(m_model->getThemeMode());
	ui->playingIconLabel->setPixmap(dark ? m_speakerPixmapsDark[index] : m_speakerPixmapsLight[index]);
}


void ClassicMainWindow::playSound(size_t buttonId)
{
	const SoundInfo* info = m_model->getSoundInfo(buttonId);
	if (info)
		sb_playFile(*info);
}


void ClassicMainWindow::chooseFile(size_t buttonId)
{
	QString filePath = m_model->getFileName(buttonId);
	QString fn = QFileDialog::getOpenFileName(this, tr("Choose File"), filePath, tr("Files (*.*)"));
	if (fn.isNull())
		return;
	setButtonFile(buttonId, fn);
}


void ClassicMainWindow::openAdvanced(size_t buttonId)
{
	const SoundInfo* buttonInfo = m_model->getSoundInfo(buttonId);
	SoundInfo defaultInfo;
	const SoundInfo& info = buttonInfo ? *buttonInfo : defaultInfo;
	SoundSettingsQt dlg(info, buttonId, this);
	dlg.setWindowTitle(QString("Sound %1 Settings").arg(QString::number(buttonId + 1)));
	if (dlg.exec() == QDialog::Accepted)
		m_model->setSoundInfo(buttonId, dlg.getSoundInfo());
}


void ClassicMainWindow::deleteButton(size_t buttonId)
{
	const SoundInfo* info = m_model->getSoundInfo(buttonId);
	if (info)
		m_model->setSoundInfo(buttonId, SoundInfo());
}


void ClassicMainWindow::createBubbles()
{
	m_notConnectedBubble = new SpeechBubble(this);
	m_notConnectedBubble->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Minimum);
	m_notConnectedBubble->setFixedSize(350, 110);
	m_notConnectedBubble->setBackgroundColor(QColor(255, 255, 255));
	m_notConnectedBubble->setBubbleStyle(false);
	m_notConnectedBubble->setClosable(false);
	m_notConnectedBubble->setText(
		"You are not connected to a server.\n"
		"RP Soundboard is disabled until you are connected properly."
	);
	m_notConnectedBubble->attachTo(this);

	if (m_model->getBubbleButtonsBuild() == 0)
	{
		m_buttonBubble = new SpeechBubble(this);
		m_buttonBubble->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Minimum);
		m_buttonBubble->setFixedSize(250, 80);
		m_buttonBubble->setText("Right click to choose sound file or open advanced options.");
		m_buttonBubble->attachTo(m_buttons[0]);
		m_buttonBubble->setTempHidden(true);
		connect(m_buttonBubble, &SpeechBubble::closePressed, [this]() {
			m_model->setBubbleButtonsBuild(buildinfo_getBuildNumber());
			m_buttonBubble = nullptr;
		});
	}

	if (m_model->getBubbleStopBuild() == 0)
	{
		m_stopBubble = new SpeechBubble(this);
		m_stopBubble->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Minimum);
		m_stopBubble->setFixedSize(220, 80);
		m_stopBubble->setText("Stop the currently playing sound.");
		m_stopBubble->attachTo(ui->b_stop);
		m_stopBubble->setTempHidden(true);
		connect(m_stopBubble, &SpeechBubble::closePressed, [this]() {
			m_model->setBubbleStopBuild(buildinfo_getBuildNumber());
			m_stopBubble = nullptr;
		});
	}

	if (m_model->getBubbleColsBuild() == 0)
	{
		settingsSection->setExpanded(true);
		m_colsBubble = new SpeechBubble(this);
		m_colsBubble->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Minimum);
		m_colsBubble->setFixedSize(250, 80);
		m_colsBubble->setText("Change the number of buttons on the soundboard.");
		m_colsBubble->attachTo(ui->sb_cols);
		m_colsBubble->setTempHidden(true);
		connect(m_colsBubble, &SpeechBubble::closePressed, [this]() {
			m_model->setBubbleColsBuild(buildinfo_getBuildNumber());
			m_colsBubble = nullptr;
		});
	}
}


void ClassicMainWindow::showStopButtonContextMenu(const QPoint& point)
{
	showSetHotkeyMenu(HOTKEY_STOP_ALL, ui->b_stop->mapToGlobal(point));
}


void ClassicMainWindow::showPauseButtonContextMenu(const QPoint& point)
{
	showSetHotkeyMenu(HOTKEY_PAUSE_ALL, ui->b_pause->mapToGlobal(point));
}


void ClassicMainWindow::showSetHotkeyMenu(const char* hotkeyName, const QPoint& point)
{
	QString hotkeyString = getShortcutString(hotkeyName);
	QString hotkeyText = "Set hotkey (Current: " + (hotkeyString.isEmpty() ? QString("None") : hotkeyString) + ")";

	QMenu menu;
	menu.addAction(hotkeyText);
	QAction* action = menu.exec(point);
	if (action)
		ts3Functions.requestHotkeyInputDialog(getPluginID(), hotkeyName, 0, this);
}


void ClassicMainWindow::onStartPlayingSound(bool preview, QString filename)
{
	QFileInfo info(filename);
	ui->playingLabel->setText(info.fileName());
	setPlayingLabelIcon(0);
	ui->playingIconLabel->show();
	playingIconIndex = 1;
	playingIconTimer->start();
	ui->b_stop->setEnabled(true);
	ui->b_pause->setEnabled(true);
	ui->b_pause->setIcon(m_pauseIcon);

	m_seekTimer->start();
	updateSeekBar(true);
}


void ClassicMainWindow::onStopPlayingSound()
{
	playingIconTimer->stop();
	ui->playingLabel->setText("");
	ui->playingIconLabel->hide();
	ui->b_pause->setIcon(m_pauseIcon);
	resetSeekBar();
}


void ClassicMainWindow::onPausePlayingSound()
{
	playingIconTimer->stop();
	ui->b_pause->setIcon(m_playIcon);
}


void ClassicMainWindow::onUnpausePlayingSound()
{
	playingIconTimer->start();
	ui->b_pause->setIcon(m_pauseIcon);
}


void ClassicMainWindow::onPlayingIconTimer()
{
	setPlayingLabelIcon(playingIconIndex);
	++playingIconIndex %= 4;
}


void ClassicMainWindow::createLogo()
{
	// Small icon + text, squeezed into the control line between the stop/pause buttons and the rest,
	// so it doesn't take up space that would otherwise go to the sound button grid
	const int logoHeight = 22; // in device independent pixels

	m_logoLabel = new QLabel(this);
	m_logoLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

	QPixmap logo(":/icon/img/vc_logo.png");
	if (!logo.isNull())
	{
		// Scale for the actual screen resolution so the logo stays sharp on high dpi displays
		const qreal dpr = devicePixelRatioF();
		QPixmap scaled = logo.scaledToHeight((int)(logoHeight * dpr + 0.5), Qt::SmoothTransformation);
		scaled.setDevicePixelRatio(dpr);
		m_logoLabel->setPixmap(scaled);
		m_logoLabel->setFixedSize(scaled.size() / dpr);
	}
	else
		m_logoLabel->hide();

	QLabel* copyrightLabel = new QLabel("CopyRighted By ViceCity 2026", this);
	copyrightLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
	QFont f = copyrightLabel->font();
	f.setBold(true);
	f.setPointSize(std::max(7, f.pointSize() - 1));
	copyrightLabel->setFont(f);

	// Right after the stop/pause button pair, before the playing-sound label
	int insertPos = ui->mainControlLineLayout->indexOf(ui->horizontalLayout_4) + 1;
	ui->mainControlLineLayout->insertWidget(insertPos, m_logoLabel);
	ui->mainControlLineLayout->insertWidget(insertPos + 1, copyrightLabel);
	ui->mainControlLineLayout->insertSpacing(insertPos + 2, 8);
}


void ClassicMainWindow::createSeekBar()
{
	m_seekDurationMs = 0;

	m_seekWidget = new QWidget(this);
	QHBoxLayout* seekLayout = new QHBoxLayout(m_seekWidget);
	seekLayout->setContentsMargins(9, 0, 9, 3);
	seekLayout->setSpacing(6);

	m_seekPositionLabel = new QLabel(formatPlaybackTime(0.0), m_seekWidget);
	m_seekPositionLabel->setMinimumWidth(50);
	m_seekPositionLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

	m_seekSlider = new SeekSlider(Qt::Horizontal, m_seekWidget);
	m_seekSlider->setRange(0, 0);
	m_seekSlider->setSingleStep(1000); // Arrow keys: 1 second
	m_seekSlider->setPageStep(10000); // Page up/down: 10 seconds
	m_seekSlider->setEnabled(false);
	m_seekSlider->setToolTip("Click or drag to jump to any position of the playing sound");

	m_seekDurationLabel = new QLabel(formatPlaybackTime(0.0), m_seekWidget);
	m_seekDurationLabel->setMinimumWidth(50);
	m_seekDurationLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);

	seekLayout->addWidget(m_seekPositionLabel);
	seekLayout->addWidget(m_seekSlider, 1);
	seekLayout->addWidget(m_seekDurationLabel);

	// Directly below the play/pause/stop line, so above the volume sliders
	ui->verticalLayout_2->insertWidget(ui->verticalLayout_2->indexOf(ui->mainControlLine) + 1, m_seekWidget);

	m_seekTimer = new QTimer(this);
	m_seekTimer->setInterval(100);
	connect(m_seekTimer, &QTimer::timeout, this, &ClassicMainWindow::onSeekTimer);

	// The handle is not seeking while it is dragged around, only when it is let go
	connect(m_seekSlider, &QSlider::sliderMoved, this, &ClassicMainWindow::onSeekSliderMoved);
	connect(m_seekSlider, &QSlider::sliderReleased, this, &ClassicMainWindow::onSeekSliderReleased);
	// Keyboard and mouse wheel
	connect(m_seekSlider, &QSlider::actionTriggered, this, &ClassicMainWindow::onSeekActionTriggered);
}



static QString symbol(ushort codepoint)
{
	return QString(QChar(codepoint));
}


void ClassicMainWindow::createExtrasRow()
{
	// One slim row under the seek bar, so the new features don't take much space.
	m_extrasWidget = new QWidget(this);
	m_extrasWidget->setStyleSheet(
		"QToolButton#vcPill { padding: 1px 10px; border: 1px solid rgba(128,128,128,130); border-radius: 9px; }"
		"QToolButton#vcPill:hover { border-color: #ff4ec7; }"
		"QToolButton#vcPill:checked { color: white; border: 1px solid #ff4ec7;"
		" background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #8b3dff, stop:1 #ff4ec7); }"
	);

	QHBoxLayout* row = new QHBoxLayout(m_extrasWidget);
	row->setContentsMargins(9, 0, 9, 3);
	row->setSpacing(6);

	m_shuffleButton = new QToolButton(m_extrasWidget);
	m_shuffleButton->setObjectName("vcPill");
	m_shuffleButton->setText("Shuffle");
	m_shuffleButton->setCheckable(true);
	m_shuffleButton->setCursor(Qt::PointingHandCursor);
	m_shuffleButton->setToolTip("Plays the sounds of this configuration in random order, one after another");

	QLabel* replayLabel = new QLabel("Replay", m_extrasWidget);
	m_replaySpin = new QSpinBox(m_extrasWidget);
	m_replaySpin->setRange(0, 99);
	m_replaySpin->setPrefix(symbol(0x00D7) + " ");
	m_replaySpin->setSpecialValueText("off");
	m_replaySpin->setFixedWidth(60);
	m_replaySpin->setToolTip("How many extra times every sound is repeated (0 = play once)");

	QLabel* fadeLabel = new QLabel("Fade", m_extrasWidget);
	m_fadeSpin = new QSpinBox(m_extrasWidget);
	m_fadeSpin->setRange(0, 60);
	m_fadeSpin->setSuffix(" s");
	m_fadeSpin->setSpecialValueText("off");
	m_fadeSpin->setFixedWidth(60);
	m_fadeSpin->setToolTip("Fade in at the start, fade out at the end and when you press Stop (seconds)");

	m_muteOthersCheck = new QCheckBox("Mute for others", m_extrasWidget);
	m_muteOthersCheck->setToolTip("Only you hear the sound, nobody else on the server");

	m_nextButton = new QToolButton(m_extrasWidget);
	m_nextButton->setObjectName("vcPill");
	m_nextButton->setText("Next " + symbol(0x00BB));
	m_nextButton->setCursor(Qt::PointingHandCursor);
	m_nextButton->setToolTip("Skip to the next sound of the queue (or a random one when shuffle is on)");

	row->addWidget(m_shuffleButton);
	row->addSpacing(4);
	row->addWidget(replayLabel);
	row->addWidget(m_replaySpin);
	row->addSpacing(4);
	row->addWidget(fadeLabel);
	row->addWidget(m_fadeSpin);
	row->addSpacing(4);
	row->addWidget(m_muteOthersCheck);
	row->addStretch(1);
	row->addWidget(m_nextButton);

	ui->verticalLayout_2->insertWidget(ui->verticalLayout_2->indexOf(m_seekWidget) + 1, m_extrasWidget);

	connect(m_shuffleButton, &QToolButton::toggled, this, &ClassicMainWindow::onShuffleToggled);
	connect(m_replaySpin, QOverload<int>::of(&QSpinBox::valueChanged), this, &ClassicMainWindow::onReplayChanged);
	connect(m_fadeSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, &ClassicMainWindow::onFadeChanged);
	connect(m_muteOthersCheck, &QCheckBox::toggled, this, &ClassicMainWindow::onMuteOthersToggled);
	connect(m_nextButton, &QToolButton::clicked, this, &ClassicMainWindow::onClickedNext);
}


void ClassicMainWindow::createQueueSection()
{
	// Collapsed by default: right click a sound button -> "Add to Queue"
	m_queueList = new QListWidget(this);
	m_queueList->setDragDropMode(QAbstractItemView::InternalMove);
	m_queueList->setDefaultDropAction(Qt::MoveAction);
	m_queueList->setSelectionMode(QAbstractItemView::SingleSelection);
	m_queueList->setAlternatingRowColors(true);
	m_queueList->setFixedHeight(92);
	m_queueList->setContextMenuPolicy(Qt::CustomContextMenu);
	m_queueList->setToolTip(
		"Top = plays first. Drag to change the priority, double-click to play now, right click for more."
	);

	auto makeButton = [this](const QString& text, const QString& tip)
	{
		QToolButton* b = new QToolButton(this);
		b->setText(text);
		b->setToolTip(tip);
		b->setAutoRaise(true);
		b->setCursor(Qt::PointingHandCursor);
		return b;
	};

	QToolButton* up = makeButton(symbol(0x25B2), "Move up (play earlier)");
	QToolButton* down = makeButton(symbol(0x25BC), "Move down (play later)");
	QToolButton* remove = makeButton(symbol(0x00D7), "Remove from queue");
	QToolButton* clear = makeButton("Clear", "Remove everything from the queue");
	QToolButton* play = makeButton("Play", "Play the first sound of the queue now");

	QToolButton* sort = makeButton("Sort", "Sort the queue");
	sort->setPopupMode(QToolButton::InstantPopup);
	QMenu* sortMenu = new QMenu(sort);
	sortMenu->addAction("Name A - Z", this, [this]() { sortQueue(0); });
	sortMenu->addAction("Name Z - A", this, [this]() { sortQueue(1); });
	sortMenu->addAction("Reverse order", this, [this]() { sortQueue(2); });
	sortMenu->addAction("Randomize", this, [this]() { sortQueue(3); });
	sort->setMenu(sortMenu);

	QHBoxLayout* buttons = new QHBoxLayout();
	buttons->setContentsMargins(0, 0, 0, 0);
	buttons->setSpacing(2);
	buttons->addWidget(up);
	buttons->addWidget(down);
	buttons->addWidget(remove);
	buttons->addSpacing(6);
	buttons->addWidget(sort);
	buttons->addWidget(clear);
	buttons->addStretch(1);
	buttons->addWidget(play);

	QVBoxLayout* content = new QVBoxLayout();
	content->setContentsMargins(9, 2, 9, 4);
	content->setSpacing(3);
	content->addWidget(m_queueList);
	content->addLayout(buttons);

	m_queueSection = new ExpandableSection("Queue (0)", 200, this);
	m_queueSection->setContentLayout(*content);
	ui->verticalLayout_2->insertWidget(ui->verticalLayout_2->indexOf(m_extrasWidget) + 1, m_queueSection);

	connect(up, &QToolButton::clicked, this, [this]() { onQueueMove(-1); });
	connect(down, &QToolButton::clicked, this, [this]() { onQueueMove(1); });
	connect(remove, &QToolButton::clicked, this, &ClassicMainWindow::onQueueRemove);
	connect(clear, &QToolButton::clicked, this, &ClassicMainWindow::onQueueClear);
	connect(play, &QToolButton::clicked, this, [this]() { playNextFromQueue(); });
	connect(m_queueList, &QListWidget::customContextMenuRequested, this, &ClassicMainWindow::onQueueContextMenu);
	connect(m_queueList, &QListWidget::itemDoubleClicked, this, &ClassicMainWindow::onQueueItemDoubleClicked);
	// Dragging changes the order, nothing else to do, but the title shows the amount of sounds
	connect(m_queueList->model(), &QAbstractItemModel::rowsMoved, this, [this]() { updateQueueTitle(); });
}


QString ClassicMainWindow::queueItemName(const SoundInfo& info)
{
	QString name;
	if (!info.customText.isEmpty())
		name = unescapeCustomText(info.customText).replace("\n", " ");
	else
		name = QFileInfo(info.filename).completeBaseName();
	return name;
}


void ClassicMainWindow::updateQueueTitle()
{
	m_queueSection->setTitle(QString("Queue (%1)").arg(m_queueList->count()));
}


void ClassicMainWindow::addToQueue(size_t buttonId)
{
	const SoundInfo* info = m_model->getSoundInfo(buttonId);
	if (!info || info->filename.isEmpty())
		return;

	QListWidgetItem* item = new QListWidgetItem(queueItemName(*info));
	item->setData(Qt::UserRole, QVariant::fromValue(*info));
	item->setToolTip(info->filename);
	m_queueList->addItem(item);
	updateQueueTitle();

	// Show where the sound went the first time
	if (!m_queueAutoOpened)
	{
		m_queueAutoOpened = true;
		m_queueSection->setExpanded(true);
	}
}


bool ClassicMainWindow::playQueueRow(int row)
{
	while (row >= 0 && row < m_queueList->count())
	{
		QListWidgetItem* item = m_queueList->takeItem(row);
		const SoundInfo info = item->data(Qt::UserRole).value<SoundInfo>();
		const int result = sb_playFile(info);
		if (result == 0)
		{
			delete item;
			updateQueueTitle();
			return true;
		}
		if (result == 2) // Not connected: keep the sound in the queue
		{
			m_queueList->insertItem(row, item);
			updateQueueTitle();
			return false;
		}
		// The file could not be opened, skip it and try the one behind it
		delete item;
		updateQueueTitle();
	}
	return false;
}


bool ClassicMainWindow::playNextFromQueue()
{
	return playQueueRow(0);
}


bool ClassicMainWindow::playRandomSound()
{
	const std::vector<SoundInfo>& sounds = static_cast<const ConfigModel*>(m_model)->sounds();
	const int cfg = m_model->getConfiguration();

	// Every sound is played once before one is repeated (and never the same one twice in a row)
	if (cfg != m_shuffleBagConfig)
	{
		m_shuffleBag.clear();
		m_shuffleBagConfig = cfg;
		m_lastShuffleIndex = -1;
	}

	for (int attempt = 0; attempt < 2; ++attempt)
	{
		if (m_shuffleBag.empty())
		{
			for (int i = 0; i < (int)sounds.size(); ++i)
				if (!sounds[i].filename.isEmpty())
					m_shuffleBag.push_back(i);
			std::shuffle(m_shuffleBag.begin(), m_shuffleBag.end(), m_rng);
			if (m_shuffleBag.size() > 1 && m_shuffleBag.back() == m_lastShuffleIndex)
				std::swap(m_shuffleBag.front(), m_shuffleBag.back());
		}

		while (!m_shuffleBag.empty())
		{
			const int index = m_shuffleBag.back();
			m_shuffleBag.pop_back();
			if (index >= (int)sounds.size() || sounds[index].filename.isEmpty())
				continue;

			const int result = sb_playFile(sounds[index]);
			if (result == 0)
			{
				m_lastShuffleIndex = index;
				return true;
			}
			if (result == 2) // Not connected
				return false;
		}
	}
	return false;
}


void ClassicMainWindow::onSoundFinished(bool preview)
{
	if (preview || !m_uiActive)
		return;

	Sampler* sampler = sb_getSampler();
	if (!sampler || sampler->getState() != Sampler::eSILENT)
		return; // Somebody already started something else

	// Order: replay the same sound -> next sound of the queue -> random sound
	if (sampler->takeReplay() && sampler->replayCurrent())
		return;

	if (playNextFromQueue())
		return;

	if (m_model->getShuffle())
		playRandomSound();
}


void ClassicMainWindow::onClickedNext()
{
	Sampler* sampler = sb_getSampler();
	if (!sampler)
		return;

	sampler->clearReplay();
	if (playNextFromQueue())
		return;
	if (m_model->getShuffle() && playRandomSound())
		return;
	sb_stopPlayback();
}


void ClassicMainWindow::onShuffleToggled(bool on)
{
	m_model->setShuffle(on);
	m_shuffleBag.clear();

	// Switching shuffle on while nothing is playing starts the show
	Sampler* sampler = sb_getSampler();
	if (m_uiActive && on && sampler && sampler->getState() == Sampler::eSILENT)
	{
		if (!playNextFromQueue())
			playRandomSound();
	}
}


void ClassicMainWindow::onReplayChanged(int value)
{
	m_model->setReplayCount(value);
}


void ClassicMainWindow::onFadeChanged(int value)
{
	m_model->setFadeSeconds(value);
}


void ClassicMainWindow::onMuteOthersToggled(bool on)
{
	m_model->setMuteOthers(on);
}


void ClassicMainWindow::onQueueMove(int delta)
{
	const int row = m_queueList->currentRow();
	const int target = row + delta;
	if (row < 0 || target < 0 || target >= m_queueList->count())
		return;

	QListWidgetItem* item = m_queueList->takeItem(row);
	m_queueList->insertItem(target, item);
	m_queueList->setCurrentRow(target);
}


void ClassicMainWindow::onQueueRemove()
{
	const int row = m_queueList->currentRow();
	if (row < 0)
		return;
	delete m_queueList->takeItem(row);
	updateQueueTitle();
}


void ClassicMainWindow::onQueueClear()
{
	m_queueList->clear();
	updateQueueTitle();
}


void ClassicMainWindow::onQueueContextMenu(const QPoint& point)
{
	QListWidgetItem* item = m_queueList->itemAt(point);
	if (!item)
		return;

	const int row = m_queueList->row(item);
	QMenu menu;
	QAction* actPlay = menu.addAction("Play now");
	QAction* actTop = menu.addAction("Move to top (highest priority)");
	QAction* actRemove = menu.addAction("Remove");
	QAction* chosen = menu.exec(m_queueList->viewport()->mapToGlobal(point));
	if (chosen == actPlay)
		playQueueRow(row);
	else if (chosen == actTop)
	{
		m_queueList->insertItem(0, m_queueList->takeItem(row));
		m_queueList->setCurrentRow(0);
	}
	else if (chosen == actRemove)
	{
		delete m_queueList->takeItem(row);
		updateQueueTitle();
	}
}


void ClassicMainWindow::onQueueItemDoubleClicked(QListWidgetItem* item)
{
	playQueueRow(m_queueList->row(item));
}


void ClassicMainWindow::sortQueue(int mode)
{
	std::vector<QListWidgetItem*> items;
	while (m_queueList->count() > 0)
		items.push_back(m_queueList->takeItem(0));

	QCollator collator;
	collator.setNumericMode(true);
	collator.setCaseSensitivity(Qt::CaseInsensitive);

	switch (mode)
	{
	case 0:
		std::stable_sort(
			items.begin(), items.end(),
			[&collator](QListWidgetItem* a, QListWidgetItem* b) { return collator.compare(a->text(), b->text()) < 0; }
		);
		break;
	case 1:
		std::stable_sort(
			items.begin(), items.end(),
			[&collator](QListWidgetItem* a, QListWidgetItem* b) { return collator.compare(a->text(), b->text()) > 0; }
		);
		break;
	case 2:
		std::reverse(items.begin(), items.end());
		break;
	default:
		std::shuffle(items.begin(), items.end(), m_rng);
		break;
	}

	for (QListWidgetItem* item : items)
		m_queueList->addItem(item);
}


QString ClassicMainWindow::formatPlaybackTime(double seconds)
{
	const int total = std::max(0, (int)seconds);
	const int h = total / 3600;
	const int m = (total / 60) % 60;
	const int s = total % 60;
	if (h > 0)
		return QString("%1:%2:%3").arg(h).arg(m, 2, 10, QChar('0')).arg(s, 2, 10, QChar('0'));
	return QString("%1:%2").arg(m).arg(s, 2, 10, QChar('0'));
}


void ClassicMainWindow::resetSeekBar()
{
	m_seekTimer->stop();
	m_seekDurationMs = 0;
	m_seekSlider->setEnabled(false);
	m_seekSlider->setRange(0, 0);
	m_seekSlider->setValue(0);
	m_seekPositionLabel->setText(formatPlaybackTime(0.0));
	m_seekDurationLabel->setText(formatPlaybackTime(0.0));
}


void ClassicMainWindow::updateSeekBar(bool force)
{
	Sampler* sampler = sb_getSampler();
	if (!sampler || !sampler->canSeek())
	{
		resetSeekBar();
		return;
	}

	const qint64 durationMs = (qint64)(sampler->getPlaybackDuration() * 1000.0 + 0.5);
	if (force || durationMs != m_seekDurationMs)
	{
		m_seekDurationMs = durationMs;
		m_seekSlider->setRange(0, (int)std::min<qint64>(durationMs, INT_MAX));
		m_seekDurationLabel->setText(formatPlaybackTime((double)durationMs / 1000.0));
	}
	m_seekSlider->setEnabled(true);

	// Don't fight the user while the handle is dragged around
	if (!m_seekSlider->isSliderDown())
	{
		const double position = sampler->getPlaybackPosition();
		m_seekSlider->setValue((int)std::min<qint64>((qint64)(position * 1000.0 + 0.5), INT_MAX));
		m_seekPositionLabel->setText(formatPlaybackTime(position));
	}
}


void ClassicMainWindow::seekToSliderPosition()
{
	Sampler* sampler = sb_getSampler();
	if (sampler)
		sampler->seekPlayback((double)m_seekSlider->sliderPosition() / 1000.0);

	// Show where we really ended up
	updateSeekBar(false);
}


void ClassicMainWindow::onSeekTimer()
{
	updateSeekBar(false);
}


void ClassicMainWindow::onSeekSliderMoved(int value)
{
	m_seekPositionLabel->setText(formatPlaybackTime((double)value / 1000.0));
}


void ClassicMainWindow::onSeekSliderReleased()
{
	seekToSliderPosition();
}


void ClassicMainWindow::onSeekActionTriggered(int action)
{
	// While dragging we seek on release, everything else (keys, mouse wheel) seeks right away
	if (action == QAbstractSlider::SliderNoAction || m_seekSlider->isSliderDown())
		return;
	seekToSliderPosition();
}


void ClassicMainWindow::openHotkeySetDialog(size_t buttonId)
{
	openHotkeySetDialog(buttonId, this);
}


void ClassicMainWindow::openButtonColorDialog(size_t buttonId)
{
	QColorDialog dialog;
	const SoundInfo* pinfo = m_model->getSoundInfo(buttonId);
	SoundInfo info = pinfo ? *pinfo : SoundInfo();
	dialog.setCurrentColor(info.customColor);
	dialog.setWindowTitle("Choose button color");
	if (dialog.exec())
	{
		info.customColor = dialog.currentColor();
		m_model->setSoundInfo(buttonId, info);
	}
}


QString ClassicMainWindow::unescapeCustomText(const QString& text)
{
	QString cpy = text;
	return cpy.replace("\\n", "\n");
}


void ClassicMainWindow::openHotkeySetDialog(size_t buttonId, QWidget* parent)
{
	char intName[16];
	sb_getInternalHotkeyName((int)buttonId, intName);
	ts3Functions.requestHotkeyInputDialog(getPluginID(), intName, 0, parent);
}


QString ClassicMainWindow::getShortcutString(const char* internalName)
{
	std::vector<char> name(128, 0);
	char* namePtr = name.data();
	unsigned int res = ts3Functions.getHotkeyFromKeyword(getPluginID(), &internalName, &namePtr, 1, 128);
	QString str = res == 0 ? QString(name.data()) : QString();
	return str;
}


QString ClassicMainWindow::getShortcutString(size_t buttonId)
{
	char intName[16];
	sb_getInternalHotkeyName((int)buttonId, intName);
	return getShortcutString(intName);
}

QString ClassicMainWindow::getConfigShortcutString(int cfg)
{
	char buf[16];
	sb_getInternalConfigHotkeyName(cfg, buf);
	QString shortcut = getShortcutString(buf);
	if (!shortcut.isEmpty())
		return shortcut;

	return QString("no hotkey");
}


void ClassicMainWindow::onHotkeyRecordedEvent(const char* keyword, const char* key)
{
	QString sKey = key;

	int configId = -1;
	if (sscanf(keyword, "config_%i", &configId) == 1)
	{
		if (configId >= 0 && configId < NUM_CONFIGS)
			m_configHotkeyButtons[configId]->setToolTip(sKey);
		else
			logError("Invalid hotkey keyword: %s", keyword);
	}
	else
	{
		QString sKeyword = keyword;

		emit hotkeyRecordedEvent(sKey, sKeyword);

		if (m_model->getShowHotkeysOnButtons())
			for (size_t i = 0; i < m_buttons.size(); i++)
				updateButtonText(i);
	}
}


void ClassicMainWindow::onUpdateShowHotkeysOnButtons(bool val)
{
	m_model->setShowHotkeysOnButtons(val);
}


void ClassicMainWindow::onUpdateHotkeysDisabled(bool val)
{
	m_model->setHotkeysEnabled(!val);
}


void ClassicMainWindow::showEvent(QShowEvent* evt)
{
	QWidget::showEvent(evt);

	for (size_t i = 0; i < m_buttons.size(); i++)
		updateButtonText(i);

	applyWindowsTitleBarTheme(window(), themeIsDark(m_model->getThemeMode()));
}


void ClassicMainWindow::onButtonFileDropped(const QList<QUrl>& urls)
{
	int buttonId = sender()->property("buttonId").toInt();
	int buttonNr = 0;

	for (int i = 0; i < urls.size(); i++)
	{
		if (buttonNr == 1)
		{
			QMessageBox msgbox(
				QMessageBox::Icon::Question, "Fill buttons?",
				"You dropped multiple files. Consecutively apply them to the buttons following the one you dropped "
				"your files on?",
				QMessageBox::Yes | QMessageBox::No, this
			);
			if (msgbox.exec() == QMessageBox::No)
				break;
		}

		if (urls[i].isLocalFile())
		{
			QFileInfo info(urls[i].toLocalFile());
			if (info.isFile())
			{
				setButtonFile(buttonId + buttonNr, urls[i].toLocalFile(), buttonNr == 0);
				++buttonNr;
			}
			else if (buttonNr == 0)
			{
				QMessageBox msgBox(
					QMessageBox::Icon::Critical, "Unsupported drop type", "Some things could not be dropped here :(",
					QMessageBox::Ok, this
				);
				msgBox.exec();
			}
		}
	}
}


void ClassicMainWindow::setButtonFile(size_t buttonId, const QString& fn, bool askForDisablingCrop)
{
	const SoundInfo* info = m_model->getSoundInfo(buttonId);
	if (askForDisablingCrop && info && info->cropEnabled && info->filename != fn)
	{
		QMessageBox mb(
			QMessageBox::Question, "Keep crop settings?",
			"You selected a new file for a button that has 'crop sound' enabled.", QMessageBox::NoButton, this
		);
		QPushButton* btnDisable = mb.addButton("Disable cropping (recommended)", QMessageBox::YesRole);
		QPushButton* btnKeep = mb.addButton("Keep old crop settings", QMessageBox::NoRole);
		mb.setDefaultButton(btnDisable);
		mb.exec();
		if (mb.clickedButton() != btnKeep)
		{
			SoundInfo newInfo(*info);
			newInfo.cropEnabled = false;
			m_model->setSoundInfo(buttonId, newInfo);
		}
	}
	m_model->setFileName(buttonId, fn);
}


void ClassicMainWindow::onButtonPausePressed()
{
	sb_pauseButtonPressed();
}


void ClassicMainWindow::onButtonDroppedOnButton(SoundButton* button)
{
	SoundButton* btn0 = button;
	SoundButton* btn1 = qobject_cast<SoundButton*>(sender());
	int bid0 = btn0->property("buttonId").toInt();
	int bid1 = btn1->property("buttonId").toInt();
	const SoundInfo* info0 = m_model->getSoundInfo(bid0);
	const SoundInfo* info1 = m_model->getSoundInfo(bid1);

	// Copy sound info
	SoundInfo infoCopy0;
	SoundInfo infoCopy1;
	if (info0)
		infoCopy0 = *info0;
	if (info1)
		infoCopy1 = *info1;

	// And switch em
	m_model->setSoundInfo(bid0, infoCopy1);
	m_model->setSoundInfo(bid1, infoCopy0);

	// Switch button position and then animate the buttons to slide into place
	const int animDuration = 300;
	QPropertyAnimation* anim0 = new QPropertyAnimation(btn0, "pos");
	anim0->setStartValue(btn1->pos());
	anim0->setEndValue(btn0->pos());
	anim0->setDuration(animDuration);

	QPropertyAnimation* anim1 = new QPropertyAnimation(btn1, "pos");
	anim1->setStartValue(btn0->pos());
	anim1->setEndValue(btn1->pos());
	anim1->setDuration(animDuration);

	anim0->start();
	anim1->start();
	btn0->raise();
	btn1->raise();
}


void ClassicMainWindow::onFilterEditTextChanged(const QString& text)
{
	QString filter = text.trimmed();
	for (auto& button : m_buttons)
	{
		int buttonId = button->property("buttonId").toInt();
		const SoundInfo* info = m_model->getSoundInfo(buttonId);
		bool hasFile = info && !info->filename.isEmpty();
		QString buttonText = button->text();
		bool pass = filter.length() == 0 || (hasFile && buttonText.contains(filter, Qt::CaseInsensitive));
		button->setVisible(pass);
	}
}


void ClassicMainWindow::onVolumeSliderContextMenuLocal(const QPoint& point)
{
	QString hotkeyStringIncr = getShortcutString(HOTKEY_VOLUME_INCREASE);
	QString hotkeyTextIncr =
		"Set 'increase 20%' hotkey (Current: " + (hotkeyStringIncr.isEmpty() ? QString("None") : hotkeyStringIncr) +
		")";

	QString hotkeyStringDecr = getShortcutString(HOTKEY_VOLUME_DECREASE);
	QString hotkeyTextDecr =
		"Set 'decrease 20%' hotkey (Current: " + (hotkeyStringDecr.isEmpty() ? QString("None") : hotkeyStringDecr) +
		")";

	QMenu menu;
	QAction* actIncr = menu.addAction(hotkeyTextIncr);
	QAction* actDecr = menu.addAction(hotkeyTextDecr);
	QAction* action = menu.exec(ui->sl_volumeLocal->mapToGlobal(point));
	if (action == actIncr)
		ts3Functions.requestHotkeyInputDialog(getPluginID(), HOTKEY_VOLUME_INCREASE, 0, this);
	else if (action == actDecr)
		ts3Functions.requestHotkeyInputDialog(getPluginID(), HOTKEY_VOLUME_DECREASE, 0, this);
}


void ClassicMainWindow::onVolumeSliderContextMenuRemote(const QPoint& point)
{
	QString hotkeyStringIncr = getShortcutString(HOTKEY_VOLUME_INCREASE);
	QString hotkeyTextIncr =
		"Set 'increase 20%' hotkey (Current: " + (hotkeyStringIncr.isEmpty() ? QString("None") : hotkeyStringIncr) +
		")";

	QString hotkeyStringDecr = getShortcutString(HOTKEY_VOLUME_DECREASE);
	QString hotkeyTextDecr =
		"Set 'decrease 20%' hotkey (Current: " + (hotkeyStringDecr.isEmpty() ? QString("None") : hotkeyStringDecr) +
		")";

	QMenu menu;
	QAction* actIncr = menu.addAction(hotkeyTextIncr);
	QAction* actDecr = menu.addAction(hotkeyTextDecr);
	QAction* action = menu.exec(ui->sl_volumeRemote->mapToGlobal(point));
	if (action == actIncr)
		ts3Functions.requestHotkeyInputDialog(getPluginID(), HOTKEY_VOLUME_INCREASE, 0, this);
	else if (action == actDecr)
		ts3Functions.requestHotkeyInputDialog(getPluginID(), HOTKEY_VOLUME_DECREASE, 0, this);
}

void ClassicMainWindow::applyTheme(ThemeMode mode)
{
	bool dark = themeIsDark(mode);
	setStyleSheet(dark ? darkThemeStylesheet() : lightThemeStylesheet());
	ui->gridWidget->setStyleSheet(dark ? darkGridStylesheet() : lightGridStylesheet());
	applyWindowsTitleBarTheme(window(), dark);
	// Sun = click to switch to light; Moon = click to switch to dark
	const int iconSize = 20;
	m_themeButton->setIcon(dark
		? QIcon(makeSunPixmap(iconSize, QColor(255, 208, 0)))
		: QIcon(makeMoonPixmap(iconSize, QColor(10, 29, 79))));
	m_themeButton->setStyleSheet(QString());
	if (!ui->playingIconLabel->isHidden())
		setPlayingLabelIcon(playingIconIndex);
}


void ClassicMainWindow::onThemeButtonClicked()
{
	bool currentlyDark = themeIsDark(m_model->getThemeMode());
	m_model->setThemeMode(currentlyDark ? ThemeMode::Light : ThemeMode::Dark);
}


void ClassicMainWindow::ModelObserver::notify(ConfigModel& model, ConfigModel::notifications_e what, int data)
{
	switch (what)
	{
	case ConfigModel::NOTIFY_SET_ROWS:
		p.ui->sb_rows->setValue(model.getRows());
		p.createButtons();
		break;
	case ConfigModel::NOTIFY_SET_COLS:
		p.ui->sb_cols->setValue(model.getCols());
		p.createButtons();
		break;
	case ConfigModel::NOTIFY_SET_VOLUME_LOCAL:
		if (p.ui->sl_volumeLocal->value() != model.getVolumeLocal())
			p.ui->sl_volumeLocal->setValue(model.getVolumeLocal());
		break;
	case ConfigModel::NOTIFY_SET_VOLUME_REMOTE:
		if (p.ui->sl_volumeRemote->value() != model.getVolumeRemote())
			p.ui->sl_volumeRemote->setValue(model.getVolumeRemote());
		break;
	case ConfigModel::NOTIFY_SET_PLAYBACK_LOCAL:
		if (p.ui->cb_mute_locally->isChecked() != !model.getPlaybackLocal())
			p.ui->cb_mute_locally->setChecked(!model.getPlaybackLocal());
		break;
	case ConfigModel::NOTIFY_SET_SOUND:
		p.updateButtonText(data);
		break;
	case ConfigModel::NOTIFY_SET_MUTE_MYSELF_DURING_PB:
		if (p.ui->cb_mute_myself->isChecked() != model.getMuteMyselfDuringPb())
			p.ui->cb_mute_myself->setChecked(model.getMuteMyselfDuringPb());
		break;
	case ConfigModel::NOTIFY_SET_FADE_SECONDS:
		if (p.m_fadeSpin->value() != model.getFadeSeconds())
			p.m_fadeSpin->setValue(model.getFadeSeconds());
		break;
	case ConfigModel::NOTIFY_SET_MUTE_OTHERS:
		if (p.m_muteOthersCheck->isChecked() != model.getMuteOthers())
			p.m_muteOthersCheck->setChecked(model.getMuteOthers());
		break;
	case ConfigModel::NOTIFY_SET_REPLAY_COUNT:
		if (p.m_replaySpin->value() != model.getReplayCount())
			p.m_replaySpin->setValue(model.getReplayCount());
		break;
	case ConfigModel::NOTIFY_SET_CONFIGS:
		// This interface only shows the first NUM_CONFIGS configurations
		for (int i = 0; i < NUM_CONFIGS; i++)
		{
			const bool exists = i < model.getNumConfigs();
			if (p.m_configRadioButtons[i])
			{
				p.m_configRadioButtons[i]->setText(model.getConfigName(i));
				p.m_configRadioButtons[i]->setEnabled(exists);
			}
			if (p.m_configHotkeyButtons[i])
				p.m_configHotkeyButtons[i]->setEnabled(exists);
		}
		break;
	case ConfigModel::NOTIFY_SET_SHUFFLE:
		if (p.m_shuffleButton->isChecked() != model.getShuffle())
		{
			QSignalBlocker blocker(p.m_shuffleButton);
			p.m_shuffleButton->setChecked(model.getShuffle());
		}
		break;
	case ConfigModel::NOTIFY_SET_WINDOW_SIZE:
	{
		QSize s = p.size();
		int w = 0, h = 0;
		model.getWindowSize(&w, &h);
		if (s.width() != w || s.height() != h)
			p.resize(w, h);
	}
	break;
	case ConfigModel::NOTIFY_SET_SHOW_HOTKEYS_ON_BUTTONS:
		if (p.ui->cb_show_hotkeys_on_buttons->isChecked() != model.getShowHotkeysOnButtons())
			p.ui->cb_show_hotkeys_on_buttons->setChecked(model.getShowHotkeysOnButtons());
		for (size_t i = 0; i < p.m_buttons.size(); i++)
			p.updateButtonText(i);
		break;
	case ConfigModel::NOTIFY_SET_HOTKEYS_ENABLED:
		if (p.ui->cb_disable_hotkeys->isChecked() == model.getHotkeysEnabled())
			p.ui->cb_disable_hotkeys->setChecked(!model.getHotkeysEnabled());
		break;
	case ConfigModel::NOTIFY_SET_THEME_MODE:
		p.applyTheme(static_cast<ThemeMode>(data));
		break;
	default:
		break;
	}
}

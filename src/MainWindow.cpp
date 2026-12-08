// src/MainWindow.cpp
//----------------------------------
// RP Soundboard Source Code
// Copyright (c) 2015 Marius Graefe
// All rights reserved
// Contact: rp_soundboard@mgraefe.de
//----------------------------------

#include "common.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCollator>
#include <QColorDialog>
#include <QDir>
#include <QDirIterator>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <functional>
#include <QImage>
#include <QInputDialog>
#include <QMenu>
#include <QScrollBar>
#include <QLinearGradient>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSettings>
#include <QShortcut>
#include <QStyle>
#include <QStyleOptionSlider>
#include <QVBoxLayout>
#include <algorithm>
#include <climits>
#include <cmath>

#include "MainWindow.h"
#include "ClassicMainWindow.h"
#include "ConfigModel.h"
#include "Theme.h"
#include "main.h"
#include "SoundSettings.h"
#include "ts3log.h"
#include "SpeechBubble.h"
#include "buildinfo.h"
#include "plugin.h"
#include "samples.h"
#include "SoundGrid.h"
#include "QueuePopup.h"
#include "CoverCache.h"
#include "ModernStyle.h"
#include "UiSettings.h"

#ifdef _WIN32
#include "Windows.h"
#endif

Q_DECLARE_METATYPE(SoundInfo)

enum slot_menu_choices_e
{
	BC_CHOOSE = 0,
	BC_ADVANCED,
	BC_SET_HOTKEY,
	BC_SET_COLOR,
	BC_QUEUE,
	BC_DELETE,
	BC_COVER,
	BC_COVER_RESET,
	BC_FAVORITE,
};

static const int kMaxSlots = 1000;


/**
 * Slider that jumps straight to the position that was clicked, instead of moving one page step towards it.
 * Dragging the handle still works as usual afterwards.
 */
class JumpSlider : public QSlider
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


static QString symbol(ushort codepoint)
{
	return QString(QChar(codepoint));
}


// Rounded square picture for a sound: the cover if there is one, otherwise a colored gradient with a note
static QPixmap makeCoverPixmap(const QPixmap& cover, const QString& file, int size, int radius)
{
	const qreal dpr = 2.0;
	QPixmap out((int)(size * dpr), (int)(size * dpr));
	out.setDevicePixelRatio(dpr);
	out.fill(Qt::transparent);

	QPainter p(&out);
	p.setRenderHint(QPainter::Antialiasing);
	p.setRenderHint(QPainter::SmoothPixmapTransform);
	QPainterPath clip;
	clip.addRoundedRect(QRectF(0, 0, size, size), radius, radius);
	p.setClipPath(clip);

	if (!cover.isNull())
		p.drawPixmap(QRect(0, 0, size, size), cover);
	else
	{
		QLinearGradient g(0, 0, size, size);
		if (file.isEmpty())
		{
			g.setColorAt(0.0, QColor(124, 58, 237));
			g.setColorAt(1.0, QColor(42, 31, 80));
		}
		else
		{
			g.setColorAt(0.0, QColor::fromHsv((int)(qHash(file) % 360), 150, 150));
			g.setColorAt(1.0, QColor::fromHsv((int)(qHash(file + "x") % 360), 190, 70));
		}
		p.fillRect(QRect(0, 0, size, size), g);
		QFont f = p.font();
		f.setPixelSize(size / 2);
		p.setFont(f);
		p.setPen(QColor(255, 255, 255, 110));
		p.drawText(QRect(0, 0, size, size), Qt::AlignCenter, QString(QChar(0x266A)));
	}
	return out;
}


MainWindow::MainWindow(ConfigModel* model, QWidget* parent /*= 0*/) :
	QWidget(parent),
	m_model(model),
	m_modelObserver(*this),
	m_buttonBubble(nullptr)
{
	/* Ensure resources are loaded */
	Q_INIT_RESOURCE(qtres);


	setWindowTitle("RP Soundboard");
	setMinimumSize(940, 600);
	resize(1180, 720);

	m_rng.seed(std::random_device{}());
	qRegisterMetaType<SoundInfo>("SoundInfo");

	loadUiPrefs();
	buildUi();

	// Cover images arrive in the background
	connect(&CoverCache::instance(), &CoverCache::coverReady, this, &MainWindow::onCoverReady);

	Sampler* sampler = sb_getSampler();
	connect(
		sampler, SIGNAL(onStartPlaying(bool, QString)), this, SLOT(onStartPlayingSound(bool, QString)),
		Qt::QueuedConnection
	);
	connect(sampler, SIGNAL(onStopPlaying()), this, SLOT(onStopPlayingSound()), Qt::QueuedConnection);
	connect(sampler, &Sampler::onSoundFinished, this, &MainWindow::onSoundFinished, Qt::QueuedConnection);
	connect(
		sampler, SIGNAL(onPausePlaying()), this, SLOT(onPausePlayingSound())
	); // No queued connection since signal is emitted from GUI Thread
	connect(
		sampler, SIGNAL(onUnpausePlaying()), this, SLOT(onUnpausePlayingSound())
	); // No queued connection since signal is emitted from GUI Thread

	createBubbles();

	m_model->addObserver(&m_modelObserver);

	// Shuffle never survives a TeamSpeak restart
	m_model->setShuffle(false);

	/* Force configuration 0 */
	setConfiguration(0);

	applyTheme(m_model->getThemeMode());
	refreshNow();
	setClassicUi(m_classicUi);
}


MainWindow::~MainWindow()
{
	// TeamSpeak is closing: shuffle must be off next time
	m_model->setShuffle(false);
	m_model->remObserver(&m_modelObserver);
}


void MainWindow::loadUiPrefs()
{
	QSettings s(rpsbUiIniPath(), QSettings::IniFormat);
	s.beginGroup("ui");
	m_levelTarget = std::min(100, std::max(0, s.value("level_target", 40).toInt()));
	m_levelSeconds = std::min(30, std::max(1, s.value("level_seconds", 3).toInt()));
	m_classicUi = s.value("classic_ui", false).toBool();
	s.endGroup();
}


void MainWindow::saveUiPrefs()
{
	QSettings s(rpsbUiIniPath(), QSettings::IniFormat);
	s.beginGroup("ui");
	s.setValue("level_target", m_levelTarget);
	s.setValue("level_seconds", m_levelSeconds);
	s.setValue("classic_ui", m_classicUi);
	if (m_view)
	{
		s.setValue("card_size", m_view->cardSize());
		s.setValue("list_mode", m_view->listMode());
	}
	s.endGroup();
}


// ----------------------------------------------------------------------------------------------------------------
// Building the interface
// ----------------------------------------------------------------------------------------------------------------

void MainWindow::buildUi()
{
	m_slotModel = new SoundSlotModel(m_model, this);
	m_slotModel->setHotkeyProvider([](int slot) { return MainWindow::getShortcutString((size_t)slot); });
	m_proxy = new SoundFilterProxy(this);
	m_proxy->setSourceModel(m_slotModel);

	m_refreshTimer = new QTimer(this);
	m_refreshTimer->setSingleShot(true);
	m_refreshTimer->setInterval(0);
	connect(m_refreshTimer, &QTimer::timeout, this, &MainWindow::refreshNow);

	// This window hosts two complete interfaces: the new one and the original one
	QVBoxLayout* outer = new QVBoxLayout(this);
	outer->setContentsMargins(0, 0, 0, 0);
	outer->setSpacing(0);

	m_classicStrip = new QWidget(this);
	QHBoxLayout* stripLayout = new QHBoxLayout(m_classicStrip);
	stripLayout->setContentsMargins(6, 4, 6, 4);
	stripLayout->addStretch(1);
	QPushButton* backBtn = new QPushButton("Switch to the new look", m_classicStrip);
	backBtn->setCursor(Qt::PointingHandCursor);
	stripLayout->addWidget(backBtn);
	connect(backBtn, &QPushButton::clicked, this, &MainWindow::onStyleButtonClicked);
	outer->addWidget(m_classicStrip);

	m_uiStack = new QStackedWidget(this);
	outer->addWidget(m_uiStack, 1);

	m_modernRoot = new QWidget(m_uiStack);
	m_modernRoot->setObjectName("MainWindowRoot");
	m_modernRoot->setAttribute(Qt::WA_StyledBackground, true);
	m_uiStack->addWidget(m_modernRoot);

	QVBoxLayout* root = new QVBoxLayout(m_modernRoot);
	root->setContentsMargins(14, 14, 14, 14);
	root->setSpacing(12);

	root->addWidget(createTopBar());

	QHBoxLayout* body = new QHBoxLayout();
	body->setSpacing(12);
	body->addWidget(createSidebar());

	m_pages = new QStackedWidget(m_modernRoot);
	m_pages->addWidget(createLibraryPage());
	m_pages->addWidget(createSettingsPage());
	body->addWidget(m_pages, 1);

	body->addWidget(createRightPanel());
	root->addLayout(body, 1);

	root->addWidget(createPlayerBar());

	createQueuePopup();

	QShortcut* searchShortcut = new QShortcut(QKeySequence("Ctrl+K"), this);
	connect(
		searchShortcut, &QShortcut::activated, this,
		[this]()
		{
			setPage(0);
			m_search->setFocus();
			m_search->selectAll();
		}
	);

	m_navGroup->button(0)->setChecked(true);
	setPage(0);

	// The original interface is only created when it is shown (see setClassicUi), because it updates
	// hundreds of buttons on every change of the model and would slow the new interface down
}


void MainWindow::ensureClassic()
{
	if (m_classic)
		return;
	m_classic = new ClassicMainWindow(m_model, m_uiStack);
	m_uiStack->addWidget(m_classic);
	connect(m_classic, &ClassicMainWindow::configurationChanged, this, &MainWindow::onClassicConfigChanged);
	m_classic->setServerConnected(m_connected);
}


void MainWindow::destroyClassic()
{
	if (!m_classic)
		return;
	m_uiStack->removeWidget(m_classic);
	m_classic->deleteLater();
	m_classic = nullptr;
}


QWidget* MainWindow::createTopBar()
{
	QFrame* bar = new QFrame(this);
	bar->setObjectName("topBar");
	QHBoxLayout* l = new QHBoxLayout(bar);
	l->setContentsMargins(16, 10, 16, 10);
	l->setSpacing(14);

	QPixmap logo(":/icon/img/vc_logo.png");
	if (!logo.isNull())
	{
		QLabel* logoLabel = new QLabel(bar);
		const qreal dpr = devicePixelRatioF();
		QPixmap scaled = logo.scaledToHeight((int)(40 * dpr + 0.5), Qt::SmoothTransformation);
		scaled.setDevicePixelRatio(dpr);
		logoLabel->setPixmap(scaled);
		logoLabel->setFixedSize(scaled.size() / dpr);
		l->addWidget(logoLabel);
	}

	QVBoxLayout* titles = new QVBoxLayout();
	titles->setSpacing(0);
	QLabel* title = new QLabel("RP Soundboard", bar);
	title->setObjectName("appTitle");
	title->setToolTip("Play " + symbol(0x2022) + " Roleplay " + symbol(0x2022) + " Enjoy");
	QLabel* brand = new QLabel(
		"Copyrighted By VcTs.ir  |  Site: <a href=\"https://ViceCityCo.ir\" style=\"color:#a855f7;text-decoration:none;\">"
		"ViceCityCo.ir</a>",
		bar
	);
	brand->setObjectName("brand");
	brand->setTextFormat(Qt::RichText);
	brand->setOpenExternalLinks(true);
	titles->addWidget(title);
	titles->addWidget(brand);
	l->addLayout(titles);

	m_search = new QLineEdit(bar);
	m_search->setObjectName("search");
	m_search->setPlaceholderText("Search for sounds...  (Ctrl+K)");
	m_search->setClearButtonEnabled(true);
	m_search->setMinimumWidth(220);
	l->addWidget(m_search, 1);

	m_addButton = new QPushButton("Add sounds", bar);
	m_addButton->setObjectName("accentBtn");
	m_addButton->setCursor(Qt::PointingHandCursor);
	m_addButton->setToolTip("Add many sound files at once. They fill the free slots.");
	QMenu* addMenu = new QMenu(m_addButton);
	addMenu->addAction("Add files...", this, &MainWindow::onAddFiles);
	addMenu->addAction("Add whole folder...", this, &MainWindow::onAddFolder);
	m_addButton->setMenu(addMenu);
	l->addWidget(m_addButton);

	m_queueButton = new QPushButton("Queue (0)", bar);
	m_queueButton->setObjectName("iconBtn");
	m_queueButton->setCursor(Qt::PointingHandCursor);
	m_queueButton->setToolTip("Show or hide the floating queue. Drag sounds from the grid into it.");
	l->addWidget(m_queueButton);

	m_themeButton = new QPushButton(bar);
	m_themeButton->setObjectName("iconBtn");
	m_themeButton->setCursor(Qt::PointingHandCursor);
	m_themeButton->setToolTip("Toggle dark/light mode");
	l->addWidget(m_themeButton);

	m_styleButton = new QPushButton(bar);
	m_styleButton->setObjectName("iconBtn");
	m_styleButton->setCursor(Qt::PointingHandCursor);
	l->addWidget(m_styleButton);

	connect(m_search, &QLineEdit::textChanged, this, &MainWindow::onSearchTextChanged);
	connect(m_queueButton, &QPushButton::clicked, this, [this]() { toggleQueuePopup(); });
	connect(m_themeButton, &QPushButton::clicked, this, &MainWindow::onThemeButtonClicked);
	connect(m_styleButton, &QPushButton::clicked, this, &MainWindow::onStyleButtonClicked);
	return bar;
}


QWidget* MainWindow::createSidebar()
{
	QFrame* side = new QFrame(this);
	side->setObjectName("sidebar");
	side->setFixedWidth(200);
	QVBoxLayout* l = new QVBoxLayout(side);
	l->setContentsMargins(12, 14, 12, 14);
	l->setSpacing(4);

	m_navGroup = new QButtonGroup(this);
	m_navGroup->setExclusive(true);

	struct Item
	{
		Glyph glyph;
		const char* title;
	};
	const Item items[4] = {{Glyph::Home, "Home"}, {Glyph::Star, "Favorites"}, {Glyph::Clock, "Recents"},
						   {Glyph::Gear, "Settings"}};

	for (int i = 0; i < 4; ++i)
	{
		QPushButton* b = new QPushButton(items[i].title, side);
		b->setObjectName("nav");
		b->setCheckable(true);
		b->setCursor(Qt::PointingHandCursor);
		b->setIconSize(QSize(20, 20));
		m_navGroup->addButton(b, i);
		l->addWidget(b);
		m_nav.push_back({b, (int)items[i].glyph, QString(items[i].title)});
		connect(b, &QPushButton::clicked, this, [this, i]() { setPage(i); });

		if (i == 2)
			l->addSpacing(14);
	}

	l->addStretch(1);

	return side;
}


QWidget* MainWindow::createLibraryPage()
{
	QWidget* page = new QWidget(this);
	QVBoxLayout* v = new QVBoxLayout(page);
	v->setContentsMargins(0, 0, 0, 0);
	v->setSpacing(8);

	QHBoxLayout* tb = new QHBoxLayout();
	tb->setContentsMargins(4, 0, 4, 0);
	tb->setSpacing(8);

	m_libTitle = new QLabel("All Sounds", page);
	m_libTitle->setObjectName("sectionTitle");

	m_gridModeBtn = new QToolButton(page);
	m_gridModeBtn->setObjectName("iconBtn");
	m_gridModeBtn->setCheckable(true);
	m_gridModeBtn->setAutoExclusive(true);
	m_gridModeBtn->setToolTip("Grid with covers");
	m_gridModeBtn->setIconSize(QSize(20, 20));
	m_listModeBtn = new QToolButton(page);
	m_listModeBtn->setObjectName("iconBtn");
	m_listModeBtn->setCheckable(true);
	m_listModeBtn->setAutoExclusive(true);
	m_listModeBtn->setToolTip("Compact list (best for very many sounds)");
	m_listModeBtn->setIconSize(QSize(20, 20));

	m_sizeSlider = new JumpSlider(Qt::Horizontal, page);
	m_sizeSlider->setRange(100, 240);
	m_sizeSlider->setFixedWidth(120);
	m_sizeSlider->setToolTip("Size of the cards");

	m_statusLabel = new QLabel("Configuration 1", page);
	m_statusLabel->setObjectName("muted");
	m_countLabel = new QLabel("Total Sounds: 0", page);
	m_countLabel->setObjectName("countLabel");

	tb->addWidget(m_libTitle);
	tb->addSpacing(8);
	tb->addWidget(m_gridModeBtn);
	tb->addWidget(m_listModeBtn);
	tb->addWidget(m_sizeSlider);
	tb->addStretch(1);
	tb->addWidget(m_statusLabel);
	tb->addSpacing(10);
	tb->addWidget(m_countLabel);
	v->addLayout(tb);

	m_view = new SoundGridView(page);
	m_view->setModel(m_proxy);
	v->addWidget(m_view, 1);

	QSettings s(rpsbUiIniPath(), QSettings::IniFormat);
	s.beginGroup("ui");
	const int cardSize = s.value("card_size", 150).toInt();
	const bool listMode = s.value("list_mode", false).toBool();
	s.endGroup();
	m_view->setCardSize(cardSize);
	m_view->setListMode(listMode);
	m_sizeSlider->setValue(m_view->cardSize());
	m_gridModeBtn->setChecked(!listMode);
	m_listModeBtn->setChecked(listMode);
	m_sizeSlider->setEnabled(!listMode);

	connect(m_view, &SoundGridView::clicked, this, &MainWindow::onGridClicked);
	connect(m_view, &SoundGridView::customContextMenuRequested, this, &MainWindow::onGridContextMenu);
	connect(m_view, &SoundGridView::favoriteToggled, this, &MainWindow::onGridFavoriteToggled);
	connect(m_view, &SoundGridView::slotsDropped, this, &MainWindow::onGridSlotsDropped);
	connect(m_view, &SoundGridView::filesDropped, this, &MainWindow::onGridFilesDropped);
	connect(m_view, &SoundGridView::dragStarted, this, [this]() { showQueuePopup(); });

	connect(m_sizeSlider, &QSlider::valueChanged, this,
			[this](int v)
			{
				m_view->setCardSize(v);
				saveUiPrefs();
			});
	connect(m_gridModeBtn, &QToolButton::clicked, this,
			[this]()
			{
				m_view->setListMode(false);
				m_sizeSlider->setEnabled(true);
				saveUiPrefs();
			});
	connect(m_listModeBtn, &QToolButton::clicked, this,
			[this]()
			{
				m_view->setListMode(true);
				m_sizeSlider->setEnabled(false);
				saveUiPrefs();
			});
	return page;
}


QWidget* MainWindow::createSettingsPage()
{
	QScrollArea* scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);

	QWidget* content = new QWidget(scroll);
	content->setObjectName("settingsPage");
	QVBoxLayout* vl = new QVBoxLayout(content);
	vl->setContentsMargins(0, 0, 8, 0);
	vl->setSpacing(12);

	auto makeGroup = [&](const QString& title) -> QVBoxLayout*
	{
		QFrame* g = new QFrame(content);
		g->setObjectName("settingsGroup");
		QVBoxLayout* gl = new QVBoxLayout(g);
		gl->setContentsMargins(18, 14, 18, 16);
		gl->setSpacing(10);
		QLabel* t = new QLabel(title, g);
		t->setObjectName("sectionTitle");
		gl->addWidget(t);
		vl->addWidget(g);
		return gl;
	};
	auto addRow = [&](QVBoxLayout* gl, const QString& text, QWidget* w, const QString& tip)
	{
		QHBoxLayout* row = new QHBoxLayout();
		QLabel* label = new QLabel(text);
		label->setToolTip(tip);
		w->setToolTip(tip);
		row->addWidget(label, 1);
		row->addWidget(w);
		gl->addLayout(row);
	};

	// Sounds
	QVBoxLayout* g1 = makeGroup("Sound slots");
	m_rowsSpin = new QSpinBox(content);
	m_rowsSpin->setRange(1, 100);
	m_colsSpin = new QSpinBox(content);
	m_colsSpin->setRange(1, 9999);
	addRow(g1, "Rows", m_rowsSpin, "Rows times columns is the number of slots of this configuration (max 1000)");
	addRow(g1, "Columns", m_colsSpin, "Rows times columns is the number of slots of this configuration (max 1000)");
	m_slotsLabel = new QLabel("0 slots", content);
	m_slotsLabel->setObjectName("muted");
	g1->addWidget(m_slotsLabel);
	m_showHotkeysCheck = new QCheckBox("Show hotkeys on the sound cards", content);
	m_disableHotkeysCheck = new QCheckBox("Disable all hotkeys", content);
	g1->addWidget(m_showHotkeysCheck);
	g1->addWidget(m_disableHotkeysCheck);

	// Fades
	QVBoxLayout* g2 = makeGroup("Fade");
	m_fadeSpin = new QSpinBox(content);
	m_fadeSpin->setRange(0, 60);
	m_fadeSpin->setSuffix(" s");
	m_fadeSpin->setSpecialValueText("off");
	addRow(g2, "Fade in at the start, fade out at the end and on Stop", m_fadeSpin,
		   "Fade in at the start, fade out at the end and when you press Stop (seconds)");
	m_levelSecondsSpin = new QSpinBox(content);
	m_levelSecondsSpin->setRange(1, 30);
	m_levelSecondsSpin->setSuffix(" s");
	m_levelSecondsSpin->setValue(m_levelSeconds);
	addRow(g2, "Duration of \"Fade to\" in the player bar", m_levelSecondsSpin,
		   "How long the volume needs to glide to the chosen level while a sound is playing");

	// Presets
	QVBoxLayout* g3 = makeGroup("Configuration file");
	QHBoxLayout* fileRow = new QHBoxLayout();
	QPushButton* save = new QPushButton("Save to file...", content);
	QPushButton* load = new QPushButton("Load from file...", content);
	fileRow->addWidget(save);
	fileRow->addWidget(load);
	fileRow->addStretch(1);
	g3->addLayout(fileRow);

	vl->addStretch(1);
	scroll->setWidget(content);

	connect(m_rowsSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, &MainWindow::onUpdateRows);
	connect(m_colsSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, &MainWindow::onUpdateCols);
	connect(m_showHotkeysCheck, &QCheckBox::clicked, this, &MainWindow::onUpdateShowHotkeysOnButtons);
	connect(m_disableHotkeysCheck, &QCheckBox::clicked, this, &MainWindow::onUpdateHotkeysDisabled);
	connect(m_fadeSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, &MainWindow::onFadeChanged);
	connect(m_levelSecondsSpin, QOverload<int>::of(&QSpinBox::valueChanged), this,
			[this](int v)
			{
				m_levelSeconds = v;
				saveUiPrefs();
			});
	connect(save, &QPushButton::clicked, this, &MainWindow::onSaveModel);
	connect(load, &QPushButton::clicked, this, &MainWindow::onLoadModel);
	return scroll;
}


QWidget* MainWindow::createRightPanel()
{
	QFrame* panel = new QFrame(this);
	panel->setObjectName("rightPanel");
	panel->setFixedWidth(230);
	QVBoxLayout* l = new QVBoxLayout(panel);
	l->setContentsMargins(14, 14, 14, 14);
	l->setSpacing(6);

	QLabel* title = new QLabel("Configurations", panel);
	title->setObjectName("sectionTitle");
	l->addWidget(title);

	m_configGroup = new QButtonGroup(this);
	m_configGroup->setExclusive(true);

	// The list scrolls, so any number of configurations fits
	QScrollArea* listScroll = new QScrollArea(panel);
	listScroll->setWidgetResizable(true);
	listScroll->setFrameShape(QFrame::NoFrame);
	listScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	listScroll->setMinimumHeight(120);
	m_configListHost = new QWidget();
	m_configListHost->setObjectName("cfgHost");
	m_configListHost->setAttribute(Qt::WA_StyledBackground, false);
	listScroll->viewport()->setAutoFillBackground(false);
	m_configListHost->setAutoFillBackground(false);
	m_configListLayout = new QVBoxLayout(m_configListHost);
	m_configListLayout->setContentsMargins(0, 0, 4, 0);
	m_configListLayout->setSpacing(6);
	m_configListLayout->addStretch(1);
	listScroll->setWidget(m_configListHost);
	l->addWidget(listScroll, 1);

	m_addConfigButton = new QPushButton("+  Add config", panel);
	m_addConfigButton->setCursor(Qt::PointingHandCursor);
	m_addConfigButton->setToolTip("Add a new configuration. Double-click a config to rename it, right-click to delete it.");
	connect(m_addConfigButton, &QPushButton::clicked, this, &MainWindow::onAddConfig);
	l->addWidget(m_addConfigButton);

	syncConfigList();

	l->addSpacing(16);
	QLabel* audio = new QLabel("Audio", panel);
	audio->setObjectName("sectionTitle");
	l->addWidget(audio);

	m_muteLocallyCheck = new QCheckBox("Mute on my client", panel);
	m_muteMyselfCheck = new QCheckBox("Mute myself during playback", panel);
	m_muteOthersCheck = new QCheckBox("Mute for others", panel);
	m_muteOthersCheck->setToolTip("Only you hear the sound, nobody else on the server");
	m_muteLocallyCheck->setContextMenuPolicy(Qt::CustomContextMenu);
	m_muteMyselfCheck->setContextMenuPolicy(Qt::CustomContextMenu);
	l->addWidget(m_muteLocallyCheck);
	l->addWidget(m_muteMyselfCheck);
	l->addWidget(m_muteOthersCheck);

	connect(m_muteLocallyCheck, &QCheckBox::clicked, this, &MainWindow::onUpdateMuteLocally);
	connect(m_muteMyselfCheck, &QCheckBox::clicked, this, &MainWindow::onUpdateMuteMyself);
	connect(m_muteOthersCheck, &QCheckBox::toggled, this, &MainWindow::onMuteOthersToggled);
	connect(m_muteLocallyCheck, &QCheckBox::customContextMenuRequested, this,
			[this](const QPoint& point)
			{ showSetHotkeyMenu(HOTKEY_MUTE_ON_MY_CLIENT, m_muteLocallyCheck->mapToGlobal(point)); });
	connect(m_muteMyselfCheck, &QCheckBox::customContextMenuRequested, this,
			[this](const QPoint& point)
			{ showSetHotkeyMenu(HOTKEY_MUTE_MYSELF, m_muteMyselfCheck->mapToGlobal(point)); });
	return panel;
}


namespace
{
	// A config button that also reacts to a double-click (used for renaming)
	class ConfigButton : public QPushButton
	{
	  public:
		using QPushButton::QPushButton;
		std::function<void()> onDoubleClick;

	  protected:
		void mouseDoubleClickEvent(QMouseEvent* evt) override
		{
			QPushButton::mouseDoubleClickEvent(evt);
			if (onDoubleClick)
				onDoubleClick();
		}
	};
} // namespace


QString MainWindow::configStatusText(int cfg) const
{
	if (m_model->hasCustomConfigName(cfg))
		return QString("Configuration: %1").arg(m_model->getConfigName(cfg));
	return QString("Configuration %1").arg(cfg + 1);
}


void MainWindow::addConfigRow(int i)
{
	QWidget* rowWidget = new QWidget(m_configListHost);
	QHBoxLayout* row = new QHBoxLayout(rowWidget);
	row->setContentsMargins(0, 0, 0, 0);
	row->setSpacing(4);

	ConfigButton* button = new ConfigButton(m_model->getConfigName(i), rowWidget);
	button->setObjectName("cfg");
	button->setCheckable(true);
	button->setCursor(Qt::PointingHandCursor);
	button->setToolTip("Click to open. Double-click to rename, right-click for more.");
	button->setContextMenuPolicy(Qt::CustomContextMenu);
	m_configGroup->addButton(button, i);
	row->addWidget(button, 1);

	QToolButton* hotkeyButton = nullptr;
	if (i < NUM_CONFIG_HOTKEYS)
	{
		hotkeyButton = new QToolButton(rowWidget);
		hotkeyButton->setObjectName("iconBtn");
		hotkeyButton->setCursor(Qt::PointingHandCursor);
		hotkeyButton->setIconSize(QSize(18, 18));
		hotkeyButton->setToolTipDuration(0);
		hotkeyButton->setToolTip("Set hotkey: " + getConfigShortcutString(i));
		hotkeyButton->setIcon(makeGlyphIcon(Glyph::Keyboard, m_dark ? QColor(236, 232, 255) : QColor(30, 21, 54), 18));
		row->addWidget(hotkeyButton);

		connect(hotkeyButton, &QToolButton::clicked, this,
				[this, i]()
				{
					char buf[16];
					sb_getInternalConfigHotkeyName(i, buf);
					ts3Functions.requestHotkeyInputDialog(getPluginID(), buf, i, this);
				});
	}

	connect(button, &QPushButton::clicked, this, [this, i]() { setConfiguration(i); });
	button->onDoubleClick = [this, i]() { renameConfig(i); };
	connect(button, &QPushButton::customContextMenuRequested, this,
			[this, i, button](const QPoint& pt)
			{
				QMenu menu(this);
				QAction* rename = menu.addAction("Rename...");
				QAction* reset = nullptr;
				if (m_model->hasCustomConfigName(i))
					reset = menu.addAction("Reset name");
				menu.addSeparator();
				QAction* del = menu.addAction("Delete config...");
				del->setEnabled(m_model->getNumConfigs() > 1);
				QAction* chosen = menu.exec(button->mapToGlobal(pt));
				if (chosen == rename)
					renameConfig(i);
				else if (chosen && chosen == reset)
					m_model->setConfigName(i, QString());
				else if (chosen && chosen == del)
					deleteConfig(i);
			});

	// Keep the new row above the stretch at the end of the list
	m_configListLayout->insertWidget(m_configListLayout->count() - 1, rowWidget);
	m_configRows.push_back(rowWidget);
	m_configButtons.push_back(button);
	m_configHotkeyButtons.push_back(hotkeyButton);
}


void MainWindow::syncConfigList()
{
	if (!m_configListLayout)
		return;

	const int wanted = m_model->getNumConfigs();

	// Fewer configurations than rows (a smaller file was loaded)
	while ((int)m_configButtons.size() > wanted)
	{
		m_configGroup->removeButton(m_configButtons.back());
		delete m_configRows.back();
		m_configRows.pop_back();
		m_configButtons.pop_back();
		m_configHotkeyButtons.pop_back();
	}
	while ((int)m_configButtons.size() < wanted)
		addConfigRow((int)m_configButtons.size());

	for (int i = 0; i < wanted; i++)
	{
		if (m_configButtons[i]->text() != m_model->getConfigName(i))
			m_configButtons[i]->setText(m_model->getConfigName(i));
		if (m_configHotkeyButtons[i])
			m_configHotkeyButtons[i]->setToolTip("Set hotkey: " + getConfigShortcutString(i));
	}

	const int active = m_model->getConfiguration();
	if (active >= 0 && active < (int)m_configButtons.size() && !m_configButtons[active]->isChecked())
		m_configButtons[active]->setChecked(true);
	if (m_statusLabel && active >= 0 && active < wanted)
		m_statusLabel->setText(configStatusText(active));
}


void MainWindow::renameConfig(int index)
{
	if (index < 0 || index >= m_model->getNumConfigs())
		return;
	bool ok = false;
	const QString name = QInputDialog::getText(
		this, "Rename configuration", "Name (empty = default):", QLineEdit::Normal,
		m_model->hasCustomConfigName(index) ? m_model->getConfigName(index) : QString(), &ok
	);
	if (ok)
		m_model->setConfigName(index, name);
}


void MainWindow::deleteConfig(int index)
{
	if (index < 0 || index >= m_model->getNumConfigs() || m_model->getNumConfigs() <= 1)
		return;

	QMessageBox mb(
		QMessageBox::Question, "Delete config",
		QString("Delete \"%1\" with all its sound slots?").arg(m_model->getConfigName(index)), QMessageBox::NoButton, this
	);
	mb.setInformativeText("The sound files on your disk are not touched. Hotkeys of the configs after it move up by one.");
	QPushButton* del = mb.addButton("Delete", QMessageBox::DestructiveRole);
	mb.addButton("Cancel", QMessageBox::RejectRole);
	mb.exec();
	if (mb.clickedButton() != del)
		return;

	sb_stopPlayback();
	m_model->removeConfiguration(index);
	syncConfigList();
	if (m_classic)
		m_classic->syncConfiguration(m_model->getConfiguration());
}


void MainWindow::onAddConfig()
{
	const int idx = m_model->addConfiguration();
	if (idx < 0)
	{
		QMessageBox::information(this, "Add config", "There can be at most 1000 configurations.");
		return;
	}
	syncConfigList();
	setConfiguration(idx);
	if (m_configListHost && m_configListHost->parentWidget())
	{
		// Scroll the new config into view
		if (QScrollArea* area = qobject_cast<QScrollArea*>(m_configListHost->parentWidget()->parentWidget()))
			area->ensureWidgetVisible(m_configButtons[idx]);
	}
}


QWidget* MainWindow::createPlayerBar()
{
	QFrame* bar = new QFrame(this);
	bar->setObjectName("playerBar");
	bar->setFixedHeight(104);
	QHBoxLayout* l = new QHBoxLayout(bar);
	l->setContentsMargins(16, 10, 16, 10);
	l->setSpacing(18);

	// Left: what is playing
	m_nowCover = new QLabel(bar);
	m_nowCover->setObjectName("cover");
	m_nowCover->setFixedSize(60, 60);
	QVBoxLayout* nowText = new QVBoxLayout();
	nowText->setSpacing(2);
	nowText->addStretch(1);
	m_nowTitle = new QLabel(bar);
	m_nowTitle->setObjectName("nowTitle");
	m_nowSub = new QLabel(bar);
	m_nowSub->setObjectName("muted");
	nowText->addWidget(m_nowTitle);
	nowText->addWidget(m_nowSub);
	nowText->addStretch(1);
	QWidget* nowBox = new QWidget(bar);
	QHBoxLayout* nowLayout = new QHBoxLayout(nowBox);
	nowLayout->setContentsMargins(0, 0, 0, 0);
	nowLayout->setSpacing(12);
	nowLayout->addWidget(m_nowCover);
	nowLayout->addLayout(nowText);
	nowBox->setFixedWidth(270);
	l->addWidget(nowBox);

	// Center: buttons and seek bar
	QVBoxLayout* center = new QVBoxLayout();
	center->setSpacing(4);

	m_shuffleButton = new QToolButton(bar);
	m_shuffleButton->setObjectName("pill");
	m_shuffleButton->setText("Shuffle");
	m_shuffleButton->setCheckable(true);
	m_shuffleButton->setCursor(Qt::PointingHandCursor);
	m_shuffleButton->setToolTip("Plays the sounds of this configuration in random order, one after another");

	m_stopBtn = new QPushButton(bar);
	m_stopBtn->setObjectName("round");
	m_stopBtn->setIconSize(QSize(20, 20));
	m_stopBtn->setCursor(Qt::PointingHandCursor);
	m_stopBtn->setToolTip("Stop the currently playing sound (fades out if a fade time is set)");
	m_stopBtn->setContextMenuPolicy(Qt::CustomContextMenu);
	m_stopBtn->setEnabled(false);

	m_pauseBtn = new QPushButton(bar);
	m_pauseBtn->setObjectName("primary");
	m_pauseBtn->setIconSize(QSize(24, 24));
	m_pauseBtn->setCursor(Qt::PointingHandCursor);
	m_pauseBtn->setToolTip("Pause / continue");
	m_pauseBtn->setContextMenuPolicy(Qt::CustomContextMenu);
	m_pauseBtn->setEnabled(false);

	m_nextBtn = new QPushButton(bar);
	m_nextBtn->setObjectName("round");
	m_nextBtn->setIconSize(QSize(20, 20));
	m_nextBtn->setCursor(Qt::PointingHandCursor);
	m_nextBtn->setToolTip("Skip to the next sound of the queue (or a random one when shuffle is on)");

	QLabel* replayLabel = new QLabel("Replay", bar);
	m_replaySpin = new QSpinBox(bar);
	m_replaySpin->setRange(0, 99);
	m_replaySpin->setPrefix(symbol(0x00D7) + " ");
	m_replaySpin->setSpecialValueText("off");
	m_replaySpin->setFixedWidth(64);
	m_replaySpin->setToolTip("How many extra times every sound is repeated (0 = play once)");

	QLabel* speedLabel = new QLabel("Speed", bar);
	m_speedBox = new QComboBox(bar);
	const char* speedNames[] = {"0.5x", "0.75x", "1x", "1.25x", "1.5x", "1.75x", "2x"};
	const double speedValues[] = {0.5, 0.75, 1.0, 1.25, 1.5, 1.75, 2.0};
	for (int i = 0; i < 7; ++i)
		m_speedBox->addItem(speedNames[i], speedValues[i]);
	m_speedBox->setCurrentIndex(2);
	m_speedBox->setFixedWidth(70);
	m_speedBox->setToolTip("Playback speed of the sound (the pitch changes with it)");

	QHBoxLayout* buttons = new QHBoxLayout();
	buttons->setSpacing(12);
	buttons->addWidget(m_shuffleButton);
	buttons->addStretch(1);
	buttons->addWidget(m_stopBtn);
	buttons->addWidget(m_pauseBtn);
	buttons->addWidget(m_nextBtn);
	buttons->addStretch(1);
	buttons->addWidget(speedLabel);
	buttons->addWidget(m_speedBox);
	buttons->addWidget(replayLabel);
	buttons->addWidget(m_replaySpin);
	center->addLayout(buttons);

	QHBoxLayout* seek = new QHBoxLayout();
	seek->setSpacing(8);
	m_seekPositionLabel = new QLabel(formatPlaybackTime(0.0), bar);
	m_seekPositionLabel->setObjectName("timeLabel");
	m_seekPositionLabel->setMinimumWidth(46);
	m_seekPositionLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
	m_seekSlider = new JumpSlider(Qt::Horizontal, bar);
	m_seekSlider->setRange(0, 0);
	m_seekSlider->setSingleStep(1000); // Arrow keys: 1 second
	m_seekSlider->setPageStep(10000); // Page up/down: 10 seconds
	m_seekSlider->setEnabled(false);
	m_seekSlider->setToolTip("Click or drag to jump to any position of the playing sound");
	m_seekDurationLabel = new QLabel(formatPlaybackTime(0.0), bar);
	m_seekDurationLabel->setObjectName("timeLabel");
	m_seekDurationLabel->setMinimumWidth(46);
	seek->addWidget(m_seekPositionLabel);
	seek->addWidget(m_seekSlider, 1);
	seek->addWidget(m_seekDurationLabel);
	center->addLayout(seek);
	l->addLayout(center, 1);

	// Right: fade to level and volumes
	QGridLayout* right = new QGridLayout();
	right->setHorizontalSpacing(8);
	right->setVerticalSpacing(5);

	QLabel* fadeLabel = new QLabel("Fade to", bar);
	m_levelSpin = new QSpinBox(bar);
	m_levelSpin->setRange(0, 100);
	m_levelSpin->setSuffix(" %");
	m_levelSpin->setValue(m_levelTarget);
	m_levelSpin->setFixedWidth(72);
	m_levelSpin->setToolTip(
		"Type a volume (for example 40) and press Enter or Fade: the running sound glides down to that level"
	);
	m_levelBtn = new QPushButton("Fade", bar);
	m_levelBtn->setObjectName("accentBtn");
	m_levelBtn->setCursor(Qt::PointingHandCursor);
	m_levelBtn->setToolTip("Lower or raise the volume of the running sound smoothly");
	m_levelResetBtn = new QPushButton("100 %", bar);
	m_levelResetBtn->setCursor(Qt::PointingHandCursor);
	m_levelResetBtn->setToolTip("Bring the running sound smoothly back to its normal volume");
	m_levelInfo = new QLabel(bar);
	m_levelInfo->setObjectName("countLabel");

	QHBoxLayout* fadeRow = new QHBoxLayout();
	fadeRow->setSpacing(6);
	fadeRow->addWidget(m_levelSpin);
	fadeRow->addWidget(m_levelBtn);
	fadeRow->addWidget(m_levelResetBtn);
	fadeRow->addWidget(m_levelInfo);
	right->addWidget(fadeLabel, 0, 0);
	right->addLayout(fadeRow, 0, 1);

	m_volLocal = new JumpSlider(Qt::Horizontal, bar);
	m_volLocal->setRange(0, 100);
	m_volLocal->setContextMenuPolicy(Qt::CustomContextMenu);
	m_volRemote = new JumpSlider(Qt::Horizontal, bar);
	m_volRemote->setRange(0, 100);
	m_volRemote->setContextMenuPolicy(Qt::CustomContextMenu);
	m_volLocal->setToolTip("Volume you hear");
	m_volRemote->setToolTip("Volume the others hear");
	right->addWidget(new QLabel("You", bar), 1, 0);
	right->addWidget(m_volLocal, 1, 1);
	right->addWidget(new QLabel("Others", bar), 2, 0);
	right->addWidget(m_volRemote, 2, 1);

	QWidget* rightBox = new QWidget(bar);
	rightBox->setLayout(right);
	rightBox->setFixedWidth(330);
	l->addWidget(rightBox);

	// Connections
	m_seekTimer = new QTimer(this);
	m_seekTimer->setInterval(100);
	connect(m_seekTimer, &QTimer::timeout, this, &MainWindow::onSeekTimer);
	connect(m_seekSlider, &QSlider::sliderMoved, this, &MainWindow::onSeekSliderMoved);
	connect(m_seekSlider, &QSlider::sliderReleased, this, &MainWindow::onSeekSliderReleased);
	connect(m_seekSlider, &QSlider::actionTriggered, this, &MainWindow::onSeekActionTriggered);

	connect(m_stopBtn, &QPushButton::clicked, this, &MainWindow::onClickedStop);
	connect(m_pauseBtn, &QPushButton::clicked, this, &MainWindow::onButtonPausePressed);
	connect(m_nextBtn, &QPushButton::clicked, this, &MainWindow::onClickedNext);
	connect(m_stopBtn, &QPushButton::customContextMenuRequested, this,
			[this](const QPoint& point) { showSetHotkeyMenu(HOTKEY_STOP_ALL, m_stopBtn->mapToGlobal(point)); });
	connect(m_pauseBtn, &QPushButton::customContextMenuRequested, this,
			[this](const QPoint& point) { showSetHotkeyMenu(HOTKEY_PAUSE_ALL, m_pauseBtn->mapToGlobal(point)); });

	connect(m_shuffleButton, &QToolButton::toggled, this, &MainWindow::onShuffleToggled);
	connect(m_replaySpin, QOverload<int>::of(&QSpinBox::valueChanged), this, &MainWindow::onReplayChanged);

	connect(m_speedBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::onSpeedChanged);
	connect(m_levelBtn, &QPushButton::clicked, this, &MainWindow::onFadeToLevel);
	connect(m_levelResetBtn, &QPushButton::clicked, this, &MainWindow::onFadeToNormal);
	if (QLineEdit* levelEdit = m_levelSpin->findChild<QLineEdit*>())
		connect(levelEdit, &QLineEdit::returnPressed, this, &MainWindow::onFadeToLevel);

	connect(m_volLocal, &QSlider::valueChanged, this, &MainWindow::onUpdateVolumeLocal);
	connect(m_volRemote, &QSlider::valueChanged, this, &MainWindow::onUpdateVolumeRemote);

	auto volumeMenu = [this](QSlider* slider, const QPoint& point)
	{
		QString hotkeyStringIncr = getShortcutString(HOTKEY_VOLUME_INCREASE);
		QString hotkeyTextIncr = "Set 'increase 20%' hotkey (Current: " +
								 (hotkeyStringIncr.isEmpty() ? QString("None") : hotkeyStringIncr) + ")";
		QString hotkeyStringDecr = getShortcutString(HOTKEY_VOLUME_DECREASE);
		QString hotkeyTextDecr = "Set 'decrease 20%' hotkey (Current: " +
								 (hotkeyStringDecr.isEmpty() ? QString("None") : hotkeyStringDecr) + ")";

		QMenu menu;
		QAction* actIncr = menu.addAction(hotkeyTextIncr);
		QAction* actDecr = menu.addAction(hotkeyTextDecr);
		QAction* action = menu.exec(slider->mapToGlobal(point));
		if (action == actIncr)
			ts3Functions.requestHotkeyInputDialog(getPluginID(), HOTKEY_VOLUME_INCREASE, 0, this);
		else if (action == actDecr)
			ts3Functions.requestHotkeyInputDialog(getPluginID(), HOTKEY_VOLUME_DECREASE, 0, this);
	};
	connect(m_volLocal, &QSlider::customContextMenuRequested, this,
			[this, volumeMenu](const QPoint& p) { volumeMenu(m_volLocal, p); });
	connect(m_volRemote, &QSlider::customContextMenuRequested, this,
			[this, volumeMenu](const QPoint& p) { volumeMenu(m_volRemote, p); });

	setNowText(QString(), "Nothing playing");
	updateNowCover();
	return bar;
}


void MainWindow::createQueuePopup()
{
	m_queuePopup = new QueuePopup(m_modernRoot);
	m_queueList = m_queuePopup->list();

	QMenu* sortMenu = new QMenu(m_queuePopup->sortButton());
	sortMenu->addAction("Name A - Z", this, [this]() { sortQueue(0); });
	sortMenu->addAction("Name Z - A", this, [this]() { sortQueue(1); });
	sortMenu->addAction("Reverse order", this, [this]() { sortQueue(2); });
	sortMenu->addAction("Randomize", this, [this]() { sortQueue(3); });
	m_queuePopup->sortButton()->setMenu(sortMenu);

	connect(m_queuePopup->upButton(), &QToolButton::clicked, this, [this]() { onQueueMove(-1); });
	connect(m_queuePopup->downButton(), &QToolButton::clicked, this, [this]() { onQueueMove(1); });
	connect(m_queuePopup->removeButton(), &QToolButton::clicked, this, &MainWindow::onQueueRemove);
	connect(m_queuePopup->clearButton(), &QToolButton::clicked, this, &MainWindow::onQueueClear);
	connect(m_queuePopup->playButton(), &QToolButton::clicked, this, [this]() { playNextFromQueue(); });
	connect(m_queuePopup, &QueuePopup::closeRequested, m_queuePopup, &QWidget::hide);
	connect(m_queuePopup, &QueuePopup::slotDropped, this, &MainWindow::onQueueSlotDropped);
	connect(m_queueList, &QListWidget::customContextMenuRequested, this, &MainWindow::onQueueContextMenu);
	connect(m_queueList, &QListWidget::itemDoubleClicked, this, &MainWindow::onQueueItemDoubleClicked);

	// Whatever changes the amount of rows (add, remove, drop, drag) updates the title
	connect(m_queueList->model(), &QAbstractItemModel::rowsInserted, this, [this]() { updateQueueTitle(); });
	connect(m_queueList->model(), &QAbstractItemModel::rowsRemoved, this, [this]() { updateQueueTitle(); });
	connect(m_queueList->model(), &QAbstractItemModel::rowsMoved, this, [this]() { updateQueueTitle(); });
	updateQueueTitle();
}


void MainWindow::toggleQueuePopup()
{
	if (m_queuePopup->isVisible())
		m_queuePopup->hide();
	else
		showQueuePopup();
}


void MainWindow::showQueuePopup()
{
	m_queuePopup->showPopup();
}


void MainWindow::resizeEvent(QResizeEvent* evt)
{
	QWidget::resizeEvent(evt);
	if (m_queuePopup && m_queuePopup->isVisible())
		m_queuePopup->keepInsideParent();
}


void MainWindow::setConfiguration(int cfg)
{
	if (cfg < 0 || cfg >= m_model->getNumConfigs() || cfg >= (int)m_configButtons.size())
	{
		logError("Invalid config id: %i", cfg);
		return;
	}

	m_configButtons[cfg]->setChecked(true);
	m_model->setConfiguration(cfg);
	m_statusLabel->setText(configStatusText(cfg));
	if (m_classic)
		m_classic->syncConfiguration(cfg);
}


void MainWindow::onClassicConfigChanged(int cfg)
{
	// Selected in the original interface: show it here too (the model was already switched there)
	if (cfg < 0 || cfg >= (int)m_configButtons.size())
		return;
	m_configButtons[cfg]->setChecked(true);
	m_statusLabel->setText(configStatusText(cfg));
}

void MainWindow::setServerConnected(bool connected)
{
	m_notConnectedBubble->setTempHidden(connected);
	for (SpeechBubble* bubble : {m_buttonBubble, m_stopBubble, m_colsBubble})
		if (bubble)
			bubble->setTempHidden(!connected);

	// Not the whole window, so the button that switches the interface keeps working
	m_connected = connected;
	m_modernRoot->setEnabled(connected);
	if (m_classic)
		m_classic->setServerConnected(connected);
}


void MainWindow::onSaveModel()
{
	QString fn = QFileDialog::getSaveFileName(this, tr("Choose File to Save"), QString(), tr("Ini Files (*.ini)"));
	if (fn.isNull())
		return;
	m_model->writeConfig(fn);
}

void MainWindow::onLoadModel()
{
	QString fn = QFileDialog::getOpenFileName(this, tr("Choose File to Load"), QString(), tr("Ini Files (*.ini)"));
	if (fn.isNull())
		return;
	m_model->readConfig(fn);
}

void MainWindow::closeEvent(QCloseEvent*)
{
	m_model->setWindowSize(size().width(), size().height());
	saveUiPrefs();
}


void MainWindow::onClickedStop()
{
	// Fades out first if a fade time is set
	sb_stopPlaybackFaded();
}


void MainWindow::onUpdateVolumeLocal(int val)
{
	m_volLocal->setToolTip(QString("Volume you hear: %1 %").arg(val));
	m_model->setVolumeLocal(val);
}


void MainWindow::onUpdateVolumeRemote(int val)
{
	m_volRemote->setToolTip(QString("Volume the others hear: %1 %").arg(val));
	m_model->setVolumeRemote(val);
}


void MainWindow::onUpdateMuteLocally(bool val)
{
	m_model->setPlaybackLocal(!val);
}


void MainWindow::onUpdateCols(int val)
{
	m_model->setCols(val);
}


void MainWindow::onUpdateRows(int val)
{
	m_model->setRows(val);
}


void MainWindow::onUpdateMuteMyself(bool val)
{
	m_model->setMuteMyselfDuringPb(val);
}


bool MainWindow::hotkeysEnabled()
{
	return m_model->getHotkeysEnabled();
}


// ----------------------------------------------------------------------------------------------------------------
// Grid
// ----------------------------------------------------------------------------------------------------------------

void MainWindow::scheduleRefresh()
{
	if (m_refreshTimer && !m_refreshTimer->isActive())
		m_refreshTimer->start();
}


void MainWindow::refreshNow()
{
	const int rows = std::max(1, m_model->getRows());
	const int cols = std::max(1, m_model->getCols());
	const int slotTotal = std::min(kMaxSlots, rows * cols);
	m_slotModel->setSlotCount(slotTotal);
	m_slotModel->refreshAll();
	m_slotsLabel->setText(QString("%1 slots (rows x columns, max %2)").arg(slotTotal).arg(kMaxSlots));
	updateCounts();
}


void MainWindow::updateCounts()
{
	if (!m_slotModel)
		return;

	const int filled = m_slotModel->filledCount();
	const int fav = m_slotModel->favoriteCount();
	const int recent = m_slotModel->recentCount();

	for (NavEntry& e : m_nav)
	{
		if (e.title == "Favorites")
			e.button->setText(QString("Favorites  (%1)").arg(fav));
		else if (e.title == "Recents")
			e.button->setText(QString("Recents  (%1)").arg(recent));
	}

	if (!m_search->text().trimmed().isEmpty())
		m_countLabel->setText(QString("%1 found").arg(m_proxy->rowCount()));
	else if (m_proxy->mode() == SoundFilterProxy::ModeAll)
		m_countLabel->setText(QString("Total Sounds: %1").arg(filled));
	else
		m_countLabel->setText(QString("%1 sounds").arg(m_proxy->rowCount()));
}


void MainWindow::setPage(int navIndex)
{
	if (navIndex == 3)
	{
		m_pages->setCurrentIndex(1);
		return;
	}

	m_pages->setCurrentIndex(0);
	switch (navIndex)
	{
	case 1:
		m_proxy->setMode(SoundFilterProxy::ModeFavorites);
		m_libTitle->setText("Favorites");
		break;
	case 2:
		m_proxy->setMode(SoundFilterProxy::ModeRecents);
		m_libTitle->setText("Recents");
		break;
	default:
		m_proxy->setMode(SoundFilterProxy::ModeAll);
		m_libTitle->setText("All Sounds");
		break;
	}
	updateCounts();
}


void MainWindow::onSearchTextChanged(const QString& text)
{
	m_proxy->setText(text);
	if (m_pages->currentIndex() != 0)
		setPage(0);
	updateCounts();
}


void MainWindow::onGridClicked(const QModelIndex& index)
{
	if (!index.isValid())
		return;
	const int slot = index.data(SlotRole).toInt();
	if (index.data(HasFileRole).toBool())
		playSound(slot);
	else
		chooseFile(slot);
}


void MainWindow::onGridContextMenu(const QPoint& point)
{
	const int slot = m_view->slotAt(m_view->viewport()->mapFrom(m_view, point));
	if (slot < 0)
		return;
	showSlotContextMenu(slot, m_view->mapToGlobal(point));
}


void MainWindow::onGridFavoriteToggled(int slot)
{
	const SoundInfo* info = m_model->getSoundInfo(slot);
	if (!info || info->filename.isEmpty())
		return;
	m_slotModel->toggleFavorite(info->filename);
	updateCounts();
}


void MainWindow::onGridSlotsDropped(int source, int target)
{
	const SoundInfo* info0 = m_model->getSoundInfo(source);
	const SoundInfo* info1 = m_model->getSoundInfo(target);

	// Copy sound info
	SoundInfo infoCopy0;
	SoundInfo infoCopy1;
	if (info0)
		infoCopy0 = *info0;
	if (info1)
		infoCopy1 = *info1;

	// And switch them
	m_model->setSoundInfo(source, infoCopy1);
	m_model->setSoundInfo(target, infoCopy0);
}


QStringList MainWindow::collectAudioFiles(const QString& path) const
{
	static const QStringList filters = {"*.mp3", "*.wav", "*.ogg", "*.flac", "*.m4a", "*.aac",
										"*.opus", "*.wma", "*.mp2", "*.webm", "*.mp4"};
	QStringList files;
	const QFileInfo info(path);
	if (info.isFile())
		files << info.absoluteFilePath();
	else if (info.isDir())
	{
		QDirIterator it(info.absoluteFilePath(), filters, QDir::Files, QDirIterator::Subdirectories);
		while (it.hasNext())
			files << it.next();
	}

	QCollator collator;
	collator.setNumericMode(true);
	collator.setCaseSensitivity(Qt::CaseInsensitive);
	std::sort(files.begin(), files.end(),
			  [&collator](const QString& a, const QString& b) { return collator.compare(a, b) < 0; });
	return files;
}


void MainWindow::onGridFilesDropped(int target, const QList<QUrl>& urls)
{
	QStringList files;
	for (const QUrl& url : urls)
		if (url.isLocalFile())
			files << collectAudioFiles(url.toLocalFile());

	if (files.isEmpty())
	{
		QMessageBox msgBox(
			QMessageBox::Icon::Critical, "Unsupported drop type", "Some things could not be dropped here :(",
			QMessageBox::Ok, this
		);
		msgBox.exec();
		return;
	}

	// Dropped somewhere between the cards: put everything into free slots
	if (target < 0)
	{
		fillSlots(files);
		return;
	}

	// Dropped on a card: this one and the ones behind it
	int count = 0;
	for (int i = 0; i < files.size(); i++)
	{
		if (count == 1)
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
		if (target + count >= m_slotModel->slotCount())
			break;
		setButtonFile(target + count, files[i], count == 0);
		++count;
	}
}


void MainWindow::onAddFiles()
{
	const QStringList files = QFileDialog::getOpenFileNames(
		this, tr("Choose sound files"), QString(),
		tr("Sounds (*.mp3 *.wav *.ogg *.flac *.m4a *.aac *.opus *.wma *.mp2 *.webm *.mp4);;All files (*.*)")
	);
	fillSlots(files);
}


void MainWindow::onAddFolder()
{
	const QString dir = QFileDialog::getExistingDirectory(this, tr("Choose a folder with sounds"));
	if (dir.isEmpty())
		return;
	QApplication::setOverrideCursor(Qt::WaitCursor);
	const QStringList files = collectAudioFiles(dir);
	QApplication::restoreOverrideCursor();
	if (files.isEmpty())
	{
		QMessageBox::information(this, "No sounds found", "There are no sound files in this folder.");
		return;
	}
	fillSlots(files);
}


void MainWindow::fillSlots(const QStringList& files)
{
	if (files.isEmpty())
		return;

	const int cols = std::max(1, m_model->getCols());
	const int total = m_slotModel->slotCount();

	std::vector<int> freeSlots;
	for (int i = 0; i < total; ++i)
	{
		const SoundInfo* info = m_model->getSoundInfo(i);
		if (!info || info->filename.isEmpty())
			freeSlots.push_back(i);
	}

	// Not enough free slots: add rows
	const int missing = files.size() - (int)freeSlots.size();
	if (missing > 0 && total < kMaxSlots)
	{
		const int wanted = std::min(kMaxSlots, total + missing);
		int newRows = (wanted + cols - 1) / cols;
		while (newRows > 1 && newRows * cols > kMaxSlots)
			--newRows;
		m_model->setRows(newRows);
		for (int i = total; i < newRows * cols && i < kMaxSlots; ++i)
			freeSlots.push_back(i);
	}

	QApplication::setOverrideCursor(Qt::WaitCursor);
	int used = 0;
	for (const QString& file : files)
	{
		if (used >= (int)freeSlots.size())
			break;
		setButtonFile(freeSlots[used], file, false);
		++used;
	}
	QApplication::restoreOverrideCursor();

	if (used < files.size())
		QMessageBox::warning(
			this, "No free slots left",
			QString("%1 of %2 files were added. There are at most %3 slots.").arg(used).arg(files.size()).arg(kMaxSlots)
		);
}


void MainWindow::showSlotContextMenu(int slot, const QPoint& globalPos)
{
	const SoundInfo* info = m_model->getSoundInfo(slot);
	const bool has = info && !info->filename.isEmpty();

	const QString shortcutName = getShortcutString((size_t)slot);
	const QString hotkeyText = "Set hotkey (Current: " + (shortcutName.isEmpty() ? QString("None") : shortcutName) + ")";

	QMenu menu;
	auto add = [&menu](const QString& text, int id)
	{
		QAction* a = menu.addAction(text);
		a->setData(id);
		return a;
	};

	add("Choose File", BC_CHOOSE);
	add("Advanced Options", BC_ADVANCED);
	add(hotkeyText, BC_SET_HOTKEY);
	add("Set Color", BC_SET_COLOR);
	if (has)
	{
		menu.addSeparator();
		add("Set Cover Image...", BC_COVER);
		if (!CoverCache::instance().customCover(info->filename).isEmpty())
			add("Remove Cover Image", BC_COVER_RESET);
		add(m_slotModel->isFavorite(info->filename) ? "Remove from Favorites" : "Add to Favorites", BC_FAVORITE);
		add("Add to Queue", BC_QUEUE);
	}
	menu.addSeparator();
	add("Danger: Reset Button", BC_DELETE);

	QAction* action = menu.exec(globalPos);
	if (!action)
		return;

	bool ok = false;
	const int choice = action->data().toInt(&ok);
	if (!ok)
	{
		logError("Invalid user data in context menu");
		return;
	}

	switch (choice)
	{
	case BC_CHOOSE:
		chooseFile(slot);
		break;
	case BC_ADVANCED:
		openAdvanced(slot);
		break;
	case BC_SET_HOTKEY:
		openHotkeySetDialog(slot);
		break;
	case BC_SET_COLOR:
		openButtonColorDialog(slot);
		break;
	case BC_QUEUE:
		addToQueue(slot);
		break;
	case BC_COVER:
		chooseCover(slot);
		break;
	case BC_COVER_RESET:
		if (has)
			CoverCache::instance().setCustomCover(info->filename, QString());
		break;
	case BC_FAVORITE:
		onGridFavoriteToggled(slot);
		break;
	case BC_DELETE:
		deleteButton(slot);
		break;
	default:
		break;
	}
}


void MainWindow::playSound(size_t buttonId)
{
	const SoundInfo* info = m_model->getSoundInfo(buttonId);
	if (info)
		sb_playFile(*info);
}


void MainWindow::chooseFile(size_t buttonId)
{
	QString filePath = m_model->getFileName(buttonId);
	QString fn = QFileDialog::getOpenFileName(this, tr("Choose File"), filePath, tr("Files (*.*)"));
	if (fn.isNull())
		return;
	setButtonFile(buttonId, fn);
}


void MainWindow::chooseCover(size_t buttonId)
{
	const SoundInfo* info = m_model->getSoundInfo(buttonId);
	if (!info || info->filename.isEmpty())
		return;
	const QString start = CoverCache::instance().customCover(info->filename);
	const QString fn = QFileDialog::getOpenFileName(
		this, tr("Choose cover image"), start.isEmpty() ? QFileInfo(info->filename).absolutePath() : start,
		tr("Images (*.png *.jpg *.jpeg *.webp *.bmp)")
	);
	if (fn.isNull())
		return;
	CoverCache::instance().setCustomCover(info->filename, fn);
}


void MainWindow::openAdvanced(size_t buttonId)
{
	const SoundInfo* buttonInfo = m_model->getSoundInfo(buttonId);
	SoundInfo defaultInfo;
	const SoundInfo& info = buttonInfo ? *buttonInfo : defaultInfo;
	SoundSettingsQt dlg(info, buttonId, this);
	dlg.setWindowTitle(QString("Sound %1 Settings").arg(QString::number(buttonId + 1)));
	if (dlg.exec() == QDialog::Accepted)
		m_model->setSoundInfo(buttonId, dlg.getSoundInfo());
}


void MainWindow::deleteButton(size_t buttonId)
{
	const SoundInfo* info = m_model->getSoundInfo(buttonId);
	if (info)
		m_model->setSoundInfo(buttonId, SoundInfo());
}


void MainWindow::createBubbles()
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
		m_buttonBubble->setText("Right click a card to choose a sound file or open advanced options.");
		m_buttonBubble->attachTo(m_view);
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
		m_stopBubble->attachTo(m_stopBtn);
		m_stopBubble->setTempHidden(true);
		connect(m_stopBubble, &SpeechBubble::closePressed, [this]() {
			m_model->setBubbleStopBuild(buildinfo_getBuildNumber());
			m_stopBubble = nullptr;
		});
	}

	if (m_model->getBubbleColsBuild() == 0)
	{
		m_colsBubble = new SpeechBubble(this);
		m_colsBubble->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Minimum);
		m_colsBubble->setFixedSize(250, 80);
		m_colsBubble->setText("Change the number of sound slots in Settings.");
		m_colsBubble->attachTo(m_nav[3].button);
		m_colsBubble->setTempHidden(true);
		connect(m_colsBubble, &SpeechBubble::closePressed, [this]() {
			m_model->setBubbleColsBuild(buildinfo_getBuildNumber());
			m_colsBubble = nullptr;
		});
	}
}


void MainWindow::showSetHotkeyMenu(const char* hotkeyName, const QPoint& point)
{
	QString hotkeyString = getShortcutString(hotkeyName);
	QString hotkeyText = "Set hotkey (Current: " + (hotkeyString.isEmpty() ? QString("None") : hotkeyString) + ")";

	QMenu menu;
	menu.addAction(hotkeyText);
	QAction* action = menu.exec(point);
	if (action)
		ts3Functions.requestHotkeyInputDialog(getPluginID(), hotkeyName, 0, this);
}


// ----------------------------------------------------------------------------------------------------------------
// Playback state
// ----------------------------------------------------------------------------------------------------------------

QString MainWindow::titleForFile(const QString& filename) const
{
	const std::vector<SoundInfo>& sounds = static_cast<const ConfigModel*>(m_model)->sounds();
	for (const SoundInfo& info : sounds)
		if (info.filename == filename)
		{
			const QString t = SoundSlotModel::titleFor(info);
			if (!t.isEmpty())
				return t;
		}
	return QFileInfo(filename).completeBaseName();
}


void MainWindow::setNowText(const QString& title, const QString& sub)
{
	m_nowTitleFull = title;
	const QString shown = title.isEmpty() ? QString("RP Soundboard") : title;
	m_nowTitle->setText(QFontMetrics(m_nowTitle->font()).elidedText(shown, Qt::ElideRight, 170));
	m_nowTitle->setToolTip(title);
	m_nowSub->setText(sub);
}


void MainWindow::updateNowCover()
{
	QPixmap cover;
	if (!m_nowFile.isEmpty())
		cover = CoverCache::instance().cover(m_nowFile);
	m_nowCover->setPixmap(makeCoverPixmap(cover, m_nowFile, 60, 12));
}


void MainWindow::onCoverReady(const QString& filename)
{
	m_view->viewport()->update();
	if (filename == m_nowFile)
		updateNowCover();
	refreshQueueIcons();
}


void MainWindow::onStartPlayingSound(bool preview, QString filename)
{
	m_nowFile = filename;
	setNowText(titleForFile(filename), preview ? "Preview" : "Playing");
	updateNowCover();

	m_view->setPlayingFile(filename);
	m_view->setPaused(false);
	if (!preview)
	{
		m_slotModel->addRecent(filename);
		updateCounts();
	}

	m_stopBtn->setEnabled(true);
	m_pauseBtn->setEnabled(true);
	m_pauseBtn->setIcon(m_pauseIcon);

	m_seekTimer->start();
	updateSeekBar(true);
}


void MainWindow::onStopPlayingSound()
{
	m_nowFile.clear();
	setNowText(QString(), "Nothing playing");
	updateNowCover();
	m_view->setPlayingFile(QString());
	m_levelInfo->clear();

	m_stopBtn->setEnabled(false);
	m_pauseBtn->setEnabled(false);
	m_pauseBtn->setIcon(m_pauseIcon);
	resetSeekBar();
}


void MainWindow::onPausePlayingSound()
{
	m_view->setPaused(true);
	m_nowSub->setText("Paused");
	m_pauseBtn->setIcon(m_playIcon);
}


void MainWindow::onUnpausePlayingSound()
{
	m_view->setPaused(false);
	m_nowSub->setText("Playing");
	m_pauseBtn->setIcon(m_pauseIcon);
}


void MainWindow::onButtonPausePressed()
{
	sb_pauseButtonPressed();
}


// ----------------------------------------------------------------------------------------------------------------
// Fade to level
// ----------------------------------------------------------------------------------------------------------------

void MainWindow::onFadeToLevel()
{
	m_levelSpin->interpretText();
	m_levelTarget = m_levelSpin->value();
	saveUiPrefs();

	Sampler* sampler = sb_getSampler();
	if (sampler)
		sampler->fadeToLevel(m_levelTarget, (double)m_levelSeconds);
}


void MainWindow::onSpeedChanged(int index)
{
	Sampler* sampler = sb_getSampler();
	if (sampler && index >= 0)
		sampler->setPlaybackRate(m_speedBox->itemData(index).toDouble());
}


void MainWindow::onFadeToNormal()
{
	Sampler* sampler = sb_getSampler();
	if (sampler)
		sampler->fadeToLevel(100, (double)m_levelSeconds);
}


void MainWindow::onFadeChanged(int value)
{
	m_model->setFadeSeconds(value);
}


// ----------------------------------------------------------------------------------------------------------------
// Queue
// ----------------------------------------------------------------------------------------------------------------

QString MainWindow::queueItemName(const SoundInfo& info)
{
	return SoundSlotModel::titleFor(info);
}


QListWidgetItem* MainWindow::makeQueueItem(const SoundInfo& info)
{
	QListWidgetItem* item = new QListWidgetItem(queueItemName(info));
	const int key = m_queueNextKey++;
	m_queueInfos.insert(key, info);
	item->setData(Qt::UserRole, key);
	item->setToolTip(info.filename);
	item->setIcon(QIcon(makeCoverPixmap(CoverCache::instance().cover(info.filename), info.filename, 38, 8)));
	item->setSizeHint(QSize(0, 48));
	return item;
}


SoundInfo MainWindow::queueInfo(const QListWidgetItem* item) const
{
	return m_queueInfos.value(item->data(Qt::UserRole).toInt());
}


void MainWindow::dropQueueItem(QListWidgetItem* item)
{
	if (!item)
		return;
	m_queueInfos.remove(item->data(Qt::UserRole).toInt());
	delete item;
}


void MainWindow::refreshQueueIcons()
{
	if (!m_queueList)
		return;
	for (int i = 0; i < m_queueList->count(); ++i)
	{
		QListWidgetItem* item = m_queueList->item(i);
		const SoundInfo info = queueInfo(item);
		item->setIcon(QIcon(makeCoverPixmap(CoverCache::instance().cover(info.filename), info.filename, 38, 8)));
	}
}


void MainWindow::updateQueueTitle()
{
	const int n = m_queueList->count();
	m_queuePopup->setTitleCount(n);
	m_queueButton->setText(QString("Queue (%1)").arg(n));
}


void MainWindow::addToQueue(size_t buttonId)
{
	const SoundInfo* info = m_model->getSoundInfo(buttonId);
	if (!info || info->filename.isEmpty())
		return;

	m_queueList->addItem(makeQueueItem(*info));
	updateQueueTitle();

	// Show where the sound went the first time
	if (!m_queueAutoOpened)
	{
		m_queueAutoOpened = true;
		showQueuePopup();
	}
}


void MainWindow::onQueueSlotDropped(int slot, int row)
{
	const SoundInfo* info = m_model->getSoundInfo(slot);
	if (!info || info->filename.isEmpty())
		return;

	QListWidgetItem* item = makeQueueItem(*info);
	if (row < 0 || row > m_queueList->count())
		m_queueList->addItem(item);
	else
		m_queueList->insertItem(row, item);
	updateQueueTitle();
}


bool MainWindow::playQueueRow(int row)
{
	while (row >= 0 && row < m_queueList->count())
	{
		QListWidgetItem* item = m_queueList->takeItem(row);
		const SoundInfo info = queueInfo(item);
		const int result = sb_playFile(info);
		if (result == 0)
		{
			dropQueueItem(item);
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
		dropQueueItem(item);
		updateQueueTitle();
	}
	return false;
}


bool MainWindow::playNextFromQueue()
{
	return playQueueRow(0);
}


bool MainWindow::playRandomSound()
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


void MainWindow::onSoundFinished(bool preview)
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


void MainWindow::onClickedNext()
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


void MainWindow::onShuffleToggled(bool on)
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


void MainWindow::onReplayChanged(int value)
{
	m_model->setReplayCount(value);
}


void MainWindow::onMuteOthersToggled(bool on)
{
	m_model->setMuteOthers(on);
}


void MainWindow::onQueueMove(int delta)
{
	const int row = m_queueList->currentRow();
	const int target = row + delta;
	if (row < 0 || target < 0 || target >= m_queueList->count())
		return;

	QListWidgetItem* item = m_queueList->takeItem(row);
	m_queueList->insertItem(target, item);
	m_queueList->setCurrentRow(target);
}


void MainWindow::onQueueRemove()
{
	const int row = m_queueList->currentRow();
	if (row < 0)
		return;
	dropQueueItem(m_queueList->takeItem(row));
	updateQueueTitle();
}


void MainWindow::onQueueClear()
{
	m_queueList->clear();
	m_queueInfos.clear();
	updateQueueTitle();
}


void MainWindow::onQueueContextMenu(const QPoint& point)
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
		dropQueueItem(m_queueList->takeItem(row));
		updateQueueTitle();
	}
}


void MainWindow::onQueueItemDoubleClicked(QListWidgetItem* item)
{
	playQueueRow(m_queueList->row(item));
}


void MainWindow::sortQueue(int mode)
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
	updateQueueTitle();
}


// ----------------------------------------------------------------------------------------------------------------
// Seek bar
// ----------------------------------------------------------------------------------------------------------------

QString MainWindow::formatPlaybackTime(double seconds)
{
	const int total = std::max(0, (int)seconds);
	const int h = total / 3600;
	const int m = (total / 60) % 60;
	const int s = total % 60;
	if (h > 0)
		return QString("%1:%2:%3").arg(h).arg(m, 2, 10, QChar('0')).arg(s, 2, 10, QChar('0'));
	return QString("%1:%2").arg(m).arg(s, 2, 10, QChar('0'));
}


void MainWindow::resetSeekBar()
{
	m_seekTimer->stop();
	m_seekDurationMs = 0;
	m_seekSlider->setEnabled(false);
	m_seekSlider->setRange(0, 0);
	m_seekSlider->setValue(0);
	m_seekPositionLabel->setText(formatPlaybackTime(0.0));
	m_seekDurationLabel->setText(formatPlaybackTime(0.0));
}


void MainWindow::updateSeekBar(bool force)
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


void MainWindow::seekToSliderPosition()
{
	Sampler* sampler = sb_getSampler();
	if (sampler)
		sampler->seekPlayback((double)m_seekSlider->sliderPosition() / 1000.0);

	// Show where we really ended up
	updateSeekBar(false);
}


void MainWindow::onSeekTimer()
{
	updateSeekBar(false);

	// Show where the "fade to" is heading while it is not at the normal volume
	Sampler* sampler = sb_getSampler();
	const int target = sampler ? sampler->getLevelTarget() : 100;
	m_levelInfo->setText(target == 100 ? QString() : QString("-> %1 %").arg(target));
}


void MainWindow::onSeekSliderMoved(int value)
{
	m_seekPositionLabel->setText(formatPlaybackTime((double)value / 1000.0));
}


void MainWindow::onSeekSliderReleased()
{
	seekToSliderPosition();
}


void MainWindow::onSeekActionTriggered(int action)
{
	// While dragging we seek on release, everything else (keys, mouse wheel) seeks right away
	if (action == QAbstractSlider::SliderNoAction || m_seekSlider->isSliderDown())
		return;
	seekToSliderPosition();
}


// ----------------------------------------------------------------------------------------------------------------
// Hotkeys
// ----------------------------------------------------------------------------------------------------------------

void MainWindow::openHotkeySetDialog(size_t buttonId)
{
	openHotkeySetDialog(buttonId, this);
}


void MainWindow::openButtonColorDialog(size_t buttonId)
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


void MainWindow::openHotkeySetDialog(size_t buttonId, QWidget* parent)
{
	char intName[16];
	sb_getInternalHotkeyName((int)buttonId, intName);
	ts3Functions.requestHotkeyInputDialog(getPluginID(), intName, 0, parent);
}


QString MainWindow::getShortcutString(const char* internalName)
{
	std::vector<char> name(128, 0);
	char* namePtr = name.data();
	unsigned int res = ts3Functions.getHotkeyFromKeyword(getPluginID(), &internalName, &namePtr, 1, 128);
	QString str = res == 0 ? QString(name.data()) : QString();
	return str;
}


QString MainWindow::getShortcutString(size_t buttonId)
{
	char intName[16];
	sb_getInternalHotkeyName((int)buttonId, intName);
	return getShortcutString(intName);
}

QString MainWindow::getConfigShortcutString(int cfg)
{
	char buf[16];
	sb_getInternalConfigHotkeyName(cfg, buf);
	QString shortcut = getShortcutString(buf);
	if (!shortcut.isEmpty())
		return shortcut;

	return QString("no hotkey");
}


void MainWindow::onHotkeyRecordedEvent(const char* keyword, const char* key)
{
	if (m_classic)
		m_classic->onHotkeyRecordedEvent(keyword, key);

	QString sKey = key;

	int configId = -1;
	if (sscanf(keyword, "config_%i", &configId) == 1)
	{
		if (configId >= 0 && configId < (int)m_configHotkeyButtons.size())
		{
			if (m_configHotkeyButtons[configId])
				m_configHotkeyButtons[configId]->setToolTip("Set hotkey: " + sKey);
		}
		else
			logError("Invalid hotkey keyword: %s", keyword);
	}
	else
	{
		QString sKeyword = keyword;

		emit hotkeyRecordedEvent(sKey, sKeyword);

		if (m_model->getShowHotkeysOnButtons())
			m_slotModel->clearHotkeyCache();
	}
}


void MainWindow::onUpdateShowHotkeysOnButtons(bool val)
{
	m_model->setShowHotkeysOnButtons(val);
}


void MainWindow::onUpdateHotkeysDisabled(bool val)
{
	m_model->setHotkeysEnabled(!val);
}


void MainWindow::showEvent(QShowEvent* evt)
{
	QWidget::showEvent(evt);

	if (!m_shownOnce)
	{
		m_shownOnce = true;
		setWindowState(windowState() | Qt::WindowMaximized);
	}

	m_slotModel->clearHotkeyCache();
	applyWindowsTitleBarTheme(window(), themeIsDark(m_model->getThemeMode()));
}


void MainWindow::setButtonFile(size_t buttonId, const QString& fn, bool askForDisablingCrop)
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


// ----------------------------------------------------------------------------------------------------------------
// Theme
// ----------------------------------------------------------------------------------------------------------------

void MainWindow::refreshIcons()
{
	const QColor fg = m_dark ? QColor(236, 232, 255) : QColor(30, 21, 54);
	const QColor onAccent = Qt::white;

	for (const NavEntry& e : m_nav)
		e.button->setIcon(makeToggleIcon((Glyph)e.glyph, fg, onAccent, 20));

	m_gridModeBtn->setIcon(makeToggleIcon(Glyph::Grid, fg, onAccent, 20));
	m_listModeBtn->setIcon(makeToggleIcon(Glyph::List, fg, onAccent, 20));

	m_addButton->setIcon(makeGlyphIcon(Glyph::Plus, onAccent, 18));
	m_queueButton->setIcon(makeGlyphIcon(Glyph::Queue, fg, 18));
	m_themeButton->setIcon(makeGlyphIcon(m_dark ? Glyph::Sun : Glyph::Moon, m_dark ? QColor(255, 208, 0) : QColor(10, 29, 79), 20));

	m_stopBtn->setIcon(makeGlyphIcon(Glyph::Stop, fg, 20));
	m_nextBtn->setIcon(makeGlyphIcon(Glyph::Next, fg, 20));

	m_pauseIcon = makeGlyphIcon(Glyph::Pause, onAccent, 24);
	m_playIcon = makeGlyphIcon(Glyph::Play, onAccent, 24);
	Sampler* sampler = sb_getSampler();
	const bool paused = sampler && sampler->getState() == Sampler::ePAUSED;
	m_pauseBtn->setIcon(paused ? m_playIcon : m_pauseIcon);

	for (QToolButton* b : m_configHotkeyButtons)
		if (b)
			b->setIcon(makeGlyphIcon(Glyph::Keyboard, fg, 18));
}


void MainWindow::applyTheme(ThemeMode mode)
{
	m_dark = themeIsDark(mode);
	// Only the new interface gets the purple style sheet, the original one keeps its own look
	m_modernRoot->setStyleSheet(buildModernStyleSheet(m_dark));
	m_styleButton->setText("Classic look");
	m_styleButton->setToolTip("Switch to the original RP Soundboard interface");
	m_view->setDark(m_dark);
	applyWindowsTitleBarTheme(window(), m_dark);
	refreshIcons();
}


void MainWindow::onThemeButtonClicked()
{
	bool currentlyDark = themeIsDark(m_model->getThemeMode());
	m_model->setThemeMode(currentlyDark ? ThemeMode::Light : ThemeMode::Dark);
}


void MainWindow::onStyleButtonClicked()
{
	setClassicUi(!m_classicUi);
	saveUiPrefs();
}


void MainWindow::setClassicUi(bool classic)
{
	m_classicUi = classic;
	m_uiActive = !classic;
	m_classicStrip->setVisible(classic);

	if (classic)
	{
		ensureClassic();
		m_classic->setUiActive(true);
		m_uiStack->setCurrentWidget(m_classic);
		m_queuePopup->hide();
	}
	else
	{
		m_uiStack->setCurrentWidget(m_modernRoot);
		destroyClassic();
		applyTheme(m_model->getThemeMode());
		scheduleRefresh();
	}
}


void MainWindow::ModelObserver::notify(ConfigModel& model, ConfigModel::notifications_e what, int data)
{
	switch (what)
	{
	case ConfigModel::NOTIFY_SET_ROWS:
		if (p.m_rowsSpin->value() != model.getRows())
			p.m_rowsSpin->setValue(model.getRows());
		p.scheduleRefresh();
		break;
	case ConfigModel::NOTIFY_SET_COLS:
		if (p.m_colsSpin->value() != model.getCols())
			p.m_colsSpin->setValue(model.getCols());
		p.scheduleRefresh();
		break;
	case ConfigModel::NOTIFY_SET_VOLUME_LOCAL:
		if (p.m_volLocal->value() != model.getVolumeLocal())
			p.m_volLocal->setValue(model.getVolumeLocal());
		break;
	case ConfigModel::NOTIFY_SET_VOLUME_REMOTE:
		if (p.m_volRemote->value() != model.getVolumeRemote())
			p.m_volRemote->setValue(model.getVolumeRemote());
		break;
	case ConfigModel::NOTIFY_SET_PLAYBACK_LOCAL:
		if (p.m_muteLocallyCheck->isChecked() != !model.getPlaybackLocal())
			p.m_muteLocallyCheck->setChecked(!model.getPlaybackLocal());
		break;
	case ConfigModel::NOTIFY_SET_SOUND:
		p.scheduleRefresh();
		break;
	case ConfigModel::NOTIFY_SET_MUTE_MYSELF_DURING_PB:
		if (p.m_muteMyselfCheck->isChecked() != model.getMuteMyselfDuringPb())
			p.m_muteMyselfCheck->setChecked(model.getMuteMyselfDuringPb());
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
		p.syncConfigList();
		break;
	case ConfigModel::NOTIFY_SET_SHUFFLE:
		// A value loaded from the config file must never start playback or stay on after a restart
		if (!p.m_shuffleStartupDone)
		{
			p.m_shuffleStartupDone = true;
			if (model.getShuffle())
			{
				model.setShuffle(false);
				break;
			}
		}
		if (p.m_shuffleButton->isChecked() != model.getShuffle())
		{
			QSignalBlocker blocker(p.m_shuffleButton);
			p.m_shuffleButton->setChecked(model.getShuffle());
		}
		break;
	case ConfigModel::NOTIFY_SET_WINDOW_SIZE:
	{
		// Sizes saved by the old small window are ignored, the new interface needs more room
		int w = 0, h = 0;
		model.getWindowSize(&w, &h);
		if (!p.isMaximized() && w >= p.minimumWidth() && h >= p.minimumHeight() && (p.width() != w || p.height() != h))
			p.resize(w, h);
	}
	break;
	case ConfigModel::NOTIFY_SET_SHOW_HOTKEYS_ON_BUTTONS:
		if (p.m_showHotkeysCheck->isChecked() != model.getShowHotkeysOnButtons())
			p.m_showHotkeysCheck->setChecked(model.getShowHotkeysOnButtons());
		p.m_slotModel->setShowHotkeys(model.getShowHotkeysOnButtons());
		break;
	case ConfigModel::NOTIFY_SET_HOTKEYS_ENABLED:
		if (p.m_disableHotkeysCheck->isChecked() == model.getHotkeysEnabled())
			p.m_disableHotkeysCheck->setChecked(!model.getHotkeysEnabled());
		break;
	case ConfigModel::NOTIFY_SET_THEME_MODE:
		p.applyTheme(static_cast<ThemeMode>(data));
		break;
	default:
		break;
	}
}

// src/SoundGrid.cpp

#include "common.h"

#include "SoundGrid.h"
#include "CoverCache.h"
#include "SoundInfo.h"
#include "UiSettings.h"

#include <QApplication>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QFontMetrics>
#include <QLinearGradient>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QSettings>
#include <algorithm>

namespace
{

const int kMaxRecents = 40;

QPainterPath heartPath(const QRectF& r)
{
	const qreal w = r.width();
	const qreal h = r.height();
	QPainterPath path;
	path.moveTo(r.center().x(), r.bottom());
	path.cubicTo(
		r.left() - w * 0.15, r.top() + h * 0.62, r.left() + w * 0.05, r.top() - h * 0.05, r.center().x(),
		r.top() + h * 0.28
	);
	path.cubicTo(
		r.right() - w * 0.05, r.top() - h * 0.05, r.right() + w * 0.15, r.top() + h * 0.62, r.center().x(),
		r.bottom()
	);
	return path;
}

void drawHeart(QPainter* p, const QRect& rect, bool filled)
{
	p->save();
	p->setRenderHint(QPainter::Antialiasing);
	const QRectF inner = QRectF(rect).adjusted(6, 6, -6, -6);
	p->setPen(Qt::NoPen);
	p->setBrush(QColor(8, 4, 20, 150));
	p->drawEllipse(QRectF(rect));
	if (filled)
	{
		p->setBrush(QColor(255, 78, 140));
		p->setPen(Qt::NoPen);
	}
	else
	{
		p->setBrush(Qt::NoBrush);
		p->setPen(QPen(QColor(255, 255, 255, 230), 1.6));
	}
	p->drawPath(heartPath(inner));
	p->restore();
}

QColor hashColor(const QString& s, int sat, int val)
{
	const uint h = qHash(s);
	return QColor::fromHsv((int)(h % 360), sat, val);
}

} // namespace


// ----------------------------------------------------------------------------------------------------------------
// SoundSlotModel
// ----------------------------------------------------------------------------------------------------------------

SoundSlotModel::SoundSlotModel(const ConfigModel* cfg, QObject* parent) :
	QAbstractListModel(parent),
	m_cfg(cfg)
{
	loadPrefs();

	// Favorites and recents are written a moment after the last change, not on every single sound
	m_saveTimer = new QTimer(this);
	m_saveTimer->setSingleShot(true);
	m_saveTimer->setInterval(1500);
	connect(m_saveTimer, &QTimer::timeout, this, [this]() { savePrefs(); });
}


SoundSlotModel::~SoundSlotModel()
{
	if (m_saveTimer && m_saveTimer->isActive())
		savePrefs(); // Don't lose the last change
}


void SoundSlotModel::scheduleSave()
{
	m_saveTimer->start();
}


void SoundSlotModel::loadPrefs()
{
	QSettings s(rpsbUiIniPath(), QSettings::IniFormat);
	m_favorites = QSet<QString>::fromList(s.value("favorites").toStringList());
	m_recents = s.value("recents").toStringList();
}


void SoundSlotModel::savePrefs()
{
	QSettings s(rpsbUiIniPath(), QSettings::IniFormat);
	s.setValue("favorites", QStringList(m_favorites.toList()));
	s.setValue("recents", m_recents);
}


int SoundSlotModel::rowCount(const QModelIndex& parent) const
{
	return parent.isValid() ? 0 : m_slots;
}


QString SoundSlotModel::titleFor(const SoundInfo& info)
{
	QString name;
	if (!info.customText.isEmpty())
	{
		name = info.customText;
		name.replace("\\n", " ");
		name.replace("\n", " ");
	}
	else
		name = QFileInfo(info.filename).completeBaseName();
	return name;
}


QVariant SoundSlotModel::data(const QModelIndex& index, int role) const
{
	if (!index.isValid() || index.row() < 0 || index.row() >= m_slots)
		return QVariant();

	const int slot = index.row();
	const SoundInfo* info = m_cfg->getSoundInfo(slot);
	const bool has = info && !info->filename.isEmpty();

	switch (role)
	{
	case SlotRole:
		return slot;
	case HasFileRole:
		return has;
	case FileRole:
		return has ? info->filename : QString();
	case Qt::DisplayRole:
	case TitleRole:
		return has ? titleFor(*info) : QString();
	case ColorRole:
		return has ? QVariant::fromValue(info->customColor) : QVariant::fromValue(QColor(0, 0, 0, 0));
	case HotkeyRole:
	{
		if (!m_showHotkeys || !m_hotkeyProvider)
			return QString();
		auto it = m_hotkeyCache.constFind(slot);
		if (it != m_hotkeyCache.constEnd())
			return it.value();
		const QString hk = m_hotkeyProvider(slot);
		m_hotkeyCache.insert(slot, hk);
		return hk;
	}
	case FavoriteRole:
		return has && m_favorites.contains(info->filename);
	case RecentRankRole:
		return has ? m_recents.indexOf(info->filename) : -1;
	default:
		break;
	}
	return QVariant();
}


Qt::ItemFlags SoundSlotModel::flags(const QModelIndex& index) const
{
	if (!index.isValid())
		return Qt::NoItemFlags;
	Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
	const SoundInfo* info = m_cfg->getSoundInfo(index.row());
	if (info && !info->filename.isEmpty())
		f |= Qt::ItemIsDragEnabled;
	return f;
}


void SoundSlotModel::setSlotCount(int n)
{
	n = std::max(0, n);
	if (n == m_slots)
		return;
	beginResetModel();
	m_slots = n;
	m_hotkeyCache.clear();
	endResetModel();
}


void SoundSlotModel::refreshAll()
{
	if (m_slots > 0)
		emit dataChanged(index(0), index(m_slots - 1));
}


void SoundSlotModel::setShowHotkeys(bool show)
{
	m_showHotkeys = show;
	refreshAll();
}


void SoundSlotModel::setHotkeyProvider(std::function<QString(int)> provider)
{
	m_hotkeyProvider = provider;
}


void SoundSlotModel::clearHotkeyCache()
{
	m_hotkeyCache.clear();
	refreshAll();
}


bool SoundSlotModel::isFavorite(const QString& file) const
{
	return m_favorites.contains(file);
}


void SoundSlotModel::toggleFavorite(const QString& file)
{
	if (file.isEmpty())
		return;
	if (m_favorites.contains(file))
		m_favorites.remove(file);
	else
		m_favorites.insert(file);
	scheduleSave();
	refreshAll();
}


void SoundSlotModel::addRecent(const QString& file)
{
	if (file.isEmpty())
		return;
	m_recents.removeAll(file);
	m_recents.prepend(file);
	while (m_recents.size() > kMaxRecents)
		m_recents.removeLast();
	scheduleSave();
	refreshAll();
}


int SoundSlotModel::recentRank(const QString& file) const
{
	return m_recents.indexOf(file);
}


int SoundSlotModel::favoriteCount() const
{
	int n = 0;
	for (int i = 0; i < m_slots; ++i)
	{
		const SoundInfo* info = m_cfg->getSoundInfo(i);
		if (info && !info->filename.isEmpty() && m_favorites.contains(info->filename))
			++n;
	}
	return n;
}


int SoundSlotModel::recentCount() const
{
	int n = 0;
	for (int i = 0; i < m_slots; ++i)
	{
		const SoundInfo* info = m_cfg->getSoundInfo(i);
		if (info && !info->filename.isEmpty() && m_recents.contains(info->filename))
			++n;
	}
	return n;
}


int SoundSlotModel::filledCount() const
{
	int n = 0;
	for (int i = 0; i < m_slots; ++i)
	{
		const SoundInfo* info = m_cfg->getSoundInfo(i);
		if (info && !info->filename.isEmpty())
			++n;
	}
	return n;
}


// ----------------------------------------------------------------------------------------------------------------
// SoundFilterProxy
// ----------------------------------------------------------------------------------------------------------------

SoundFilterProxy::SoundFilterProxy(QObject* parent) :
	QSortFilterProxyModel(parent)
{
	setDynamicSortFilter(true);
}


void SoundFilterProxy::setMode(Mode mode)
{
	m_mode = mode;
	invalidateFilter();
	if (mode == ModeRecents)
		sort(0, Qt::AscendingOrder);
	else
		sort(-1);
}


void SoundFilterProxy::setText(const QString& text)
{
	m_text = text.trimmed();
	invalidateFilter();
}


bool SoundFilterProxy::filterAcceptsRow(int row, const QModelIndex& parent) const
{
	const QModelIndex idx = sourceModel()->index(row, 0, parent);
	const bool has = idx.data(HasFileRole).toBool();

	if (m_mode == ModeFavorites && !(has && idx.data(FavoriteRole).toBool()))
		return false;
	if (m_mode == ModeRecents && (!has || idx.data(RecentRankRole).toInt() < 0))
		return false;

	if (!m_text.isEmpty())
	{
		if (!has)
			return false;
		const QString title = idx.data(TitleRole).toString();
		const QString file = QFileInfo(idx.data(FileRole).toString()).fileName();
		return title.contains(m_text, Qt::CaseInsensitive) || file.contains(m_text, Qt::CaseInsensitive);
	}
	return true;
}


bool SoundFilterProxy::lessThan(const QModelIndex& left, const QModelIndex& right) const
{
	if (m_mode == ModeRecents)
		return left.data(RecentRankRole).toInt() < right.data(RecentRankRole).toInt();
	return left.row() < right.row();
}


// ----------------------------------------------------------------------------------------------------------------
// SoundCardDelegate
// ----------------------------------------------------------------------------------------------------------------

SoundCardDelegate::SoundCardDelegate(QObject* parent) :
	QStyledItemDelegate(parent)
{
}


QSize SoundCardDelegate::sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const
{
	return m_cell;
}


QRect SoundCardDelegate::heartRect(const QRect& cell, bool list)
{
	if (list)
	{
		const QRect row = cell.adjusted(4, 4, -4, -4);
		return QRect(row.right() - 40, row.center().y() - 13, 26, 26);
	}
	const QRect card = cell.adjusted(7, 7, -7, -7);
	return QRect(card.right() - 32, card.top() + 6, 26, 26);
}


void SoundCardDelegate::paintCover(QPainter* p, const QRect& rect, const QModelIndex& index) const
{
	const bool has = index.data(HasFileRole).toBool();
	const QString file = index.data(FileRole).toString();

	if (!has)
		return;

	const QPixmap cover = CoverCache::instance().cover(file);
	if (!cover.isNull())
	{
		p->drawPixmap(rect, cover, cover.rect());
		return;
	}

	// No picture (yet): colored gradient that is always the same for the same file, with a note on it
	QLinearGradient g(rect.topLeft(), rect.bottomRight());
	g.setColorAt(0.0, hashColor(file, 150, 150));
	g.setColorAt(1.0, hashColor(file + "x", 190, 70));
	p->fillRect(rect, g);

	QFont f = p->font();
	f.setPixelSize(std::max(14, std::min(rect.width(), rect.height()) / 2));
	p->setFont(f);
	p->setPen(QColor(255, 255, 255, 70));
	p->drawText(rect.adjusted(0, 0, 0, -rect.height() / 6), Qt::AlignCenter, QString(QChar(0x266A)));
}


void SoundCardDelegate::paintEqualizer(QPainter* p, const QRect& area) const
{
	p->save();
	p->setRenderHint(QPainter::Antialiasing);
	p->setPen(Qt::NoPen);
	p->setBrush(QColor(8, 4, 20, 190));
	p->drawRoundedRect(area, 8, 8);

	static const int kPattern[4][3] = {{4, 9, 6}, {8, 5, 10}, {10, 7, 4}, {6, 10, 8}};
	const int frame = m_paused ? 0 : (m_phase % 4);
	const int barW = 3;
	const int gap = 3;
	const int totalW = 3 * barW + 2 * gap;
	int x = area.center().x() - totalW / 2;
	const int bottom = area.bottom() - 5;
	p->setBrush(QColor(196, 140, 255));
	for (int i = 0; i < 3; ++i)
	{
		const int h = kPattern[frame][i];
		p->drawRoundedRect(QRect(x, bottom - h, barW, h), 1, 1);
		x += barW + gap;
	}
	p->restore();
}


void SoundCardDelegate::paintCard(QPainter* p, const QRect& card, const QModelIndex& index, bool hover, bool selected)
	const
{
	const bool has = index.data(HasFileRole).toBool();
	const QString file = index.data(FileRole).toString();
	const bool playing = has && !m_playing.isEmpty() && file == m_playing;
	const int slot = index.data(SlotRole).toInt();
	const qreal radius = 14;

	QPainterPath path;
	path.addRoundedRect(QRectF(card), radius, radius);

	if (!has)
	{
		p->setPen(QPen(m_dark ? QColor(124, 92, 220, 120) : QColor(124, 92, 220, 150), 1.4, Qt::DashLine));
		p->setBrush(m_dark ? QColor(30, 22, 58, 120) : QColor(255, 255, 255, 150));
		p->drawRoundedRect(QRectF(card).adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);

		p->setPen(m_dark ? QColor(170, 150, 240, 190) : QColor(110, 80, 200));
		QFont f = p->font();
		f.setPixelSize(std::max(18, card.height() / 3));
		p->setFont(f);
		p->drawText(card.adjusted(0, 0, 0, -card.height() / 5), Qt::AlignCenter, "+");
		f.setPixelSize(11);
		p->setFont(f);
		p->drawText(card.adjusted(8, 0, -8, -10), Qt::AlignHCenter | Qt::AlignBottom, "Empty slot");

		if (slot == m_dropSlot)
		{
			p->setBrush(Qt::NoBrush);
			p->setPen(QPen(QColor(196, 140, 255), 2.5));
			p->drawRoundedRect(QRectF(card).adjusted(1, 1, -1, -1), radius, radius);
		}
		return;
	}

	p->save();
	p->setClipPath(path);
	paintCover(p, card, index);

	const QColor tint = index.data(ColorRole).value<QColor>();
	if (tint.alpha() > 0)
		p->fillRect(card, QColor(tint.red(), tint.green(), tint.blue(), 95));

	QLinearGradient shade(card.left(), card.bottom() - card.height() * 0.55, card.left(), card.bottom());
	shade.setColorAt(0.0, QColor(8, 4, 20, 0));
	shade.setColorAt(1.0, QColor(8, 4, 20, 240));
	p->fillRect(card, shade);

	if (hover || selected)
		p->fillRect(card, QColor(255, 255, 255, 18));
	p->restore();

	// Title
	QFont f = p->font();
	f.setPixelSize(13);
	f.setBold(true);
	p->setFont(f);
	p->setPen(Qt::white);
	const QRect textRect(card.left() + 8, card.bottom() - 34, card.width() - 16, 28);
	const QString title = QFontMetrics(f).elidedText(index.data(TitleRole).toString(), Qt::ElideRight, textRect.width());
	p->drawText(textRect, Qt::AlignHCenter | Qt::AlignVCenter, title);

	// Badges: equalizer while playing, hotkey
	int badgeX = card.left() + 8;
	if (playing)
	{
		const QRect eq(badgeX, card.top() + 8, 30, 20);
		paintEqualizer(p, eq);
		badgeX += eq.width() + 5;
	}
	const QString hotkey = index.data(HotkeyRole).toString();
	if (!hotkey.isEmpty())
	{
		QFont hf = p->font();
		hf.setPixelSize(10);
		hf.setBold(true);
		p->setFont(hf);
		const int w = std::min(card.width() - 60, QFontMetrics(hf).width(hotkey) + 12);
		const QRect hr(badgeX, card.top() + 8, std::max(20, w), 18);
		p->setPen(Qt::NoPen);
		p->setBrush(QColor(8, 4, 20, 190));
		p->drawRoundedRect(hr, 7, 7);
		p->setPen(QColor(220, 200, 255));
		p->drawText(hr, Qt::AlignCenter, QFontMetrics(hf).elidedText(hotkey, Qt::ElideRight, hr.width() - 6));
	}

	// Heart
	const bool fav = index.data(FavoriteRole).toBool();
	if (fav || hover)
		drawHeart(p, heartRect(card.adjusted(-7, -7, 7, 7), false), fav);

	// Border
	p->setBrush(Qt::NoBrush);
	if (slot == m_dropSlot)
	{
		p->setPen(QPen(QColor(196, 140, 255), 3));
		p->drawRoundedRect(QRectF(card).adjusted(1.5, 1.5, -1.5, -1.5), radius, radius);
	}
	else if (playing)
	{
		p->setPen(QPen(QColor(168, 85, 247, 90), 6));
		p->drawRoundedRect(QRectF(card).adjusted(1, 1, -1, -1), radius, radius);
		p->setPen(QPen(QColor(196, 140, 255), 2.2));
		p->drawRoundedRect(QRectF(card).adjusted(1.5, 1.5, -1.5, -1.5), radius, radius);
	}
	else if (hover || selected)
	{
		p->setPen(QPen(QColor(168, 85, 247, 220), 1.8));
		p->drawRoundedRect(QRectF(card).adjusted(1, 1, -1, -1), radius, radius);
	}
	else
	{
		p->setPen(QPen(m_dark ? QColor(255, 255, 255, 28) : QColor(60, 30, 120, 40), 1));
		p->drawRoundedRect(QRectF(card).adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
	}
}


void SoundCardDelegate::paintRow(QPainter* p, const QRect& row, const QModelIndex& index, bool hover, bool selected)
	const
{
	const bool has = index.data(HasFileRole).toBool();
	const QString file = index.data(FileRole).toString();
	const bool playing = has && !m_playing.isEmpty() && file == m_playing;
	const int slot = index.data(SlotRole).toInt();

	p->setPen(Qt::NoPen);
	if (playing)
		p->setBrush(m_dark ? QColor(76, 40, 140, 200) : QColor(222, 205, 255));
	else if (hover || selected)
		p->setBrush(m_dark ? QColor(44, 32, 88, 220) : QColor(236, 228, 255));
	else
		p->setBrush(m_dark ? QColor(26, 20, 50, 200) : QColor(255, 255, 255, 220));
	p->drawRoundedRect(row, 10, 10);

	const QRect thumb(row.left() + 6, row.top() + 6, row.height() - 12, row.height() - 12);

	if (!has)
	{
		p->setPen(m_dark ? QColor(170, 150, 240, 190) : QColor(110, 80, 200));
		p->drawText(row.adjusted(row.height() + 4, 0, -10, 0), Qt::AlignVCenter | Qt::AlignLeft, "+  Empty slot");
		if (slot == m_dropSlot)
		{
			p->setBrush(Qt::NoBrush);
			p->setPen(QPen(QColor(196, 140, 255), 2));
			p->drawRoundedRect(row.adjusted(1, 1, -1, -1), 10, 10);
		}
		return;
	}

	p->save();
	QPainterPath tp;
	tp.addRoundedRect(QRectF(thumb), 8, 8);
	p->setClipPath(tp);
	p->setRenderHint(QPainter::Antialiasing);
	paintCover(p, thumb, index);
	const QColor tint = index.data(ColorRole).value<QColor>();
	if (tint.alpha() > 0)
		p->fillRect(thumb, QColor(tint.red(), tint.green(), tint.blue(), 95));
	p->restore();

	const QColor textColor = m_dark ? QColor(236, 232, 255) : QColor(30, 21, 54);
	const QColor mutedColor = m_dark ? QColor(154, 144, 196) : QColor(107, 95, 148);

	QFont f = p->font();
	f.setPixelSize(13);
	f.setBold(true);
	p->setFont(f);
	p->setPen(textColor);
	const int textLeft = thumb.right() + 12;
	const int textRight = row.right() - 54;

	int eqW = 0;
	if (playing)
	{
		eqW = 36;
		paintEqualizer(p, QRect(textLeft, row.center().y() - 10, 30, 20));
	}

	const QRect titleRect(textLeft + eqW, row.top(), std::max(10, textRight - textLeft - eqW), row.height());
	const QString hotkey = index.data(HotkeyRole).toString();
	const QString title = QFontMetrics(f).elidedText(index.data(TitleRole).toString(), Qt::ElideRight, titleRect.width());
	p->drawText(titleRect, Qt::AlignVCenter | Qt::AlignLeft, title);

	if (!hotkey.isEmpty())
	{
		QFont hf = p->font();
		hf.setPixelSize(11);
		hf.setBold(false);
		p->setFont(hf);
		p->setPen(mutedColor);
		p->drawText(
			QRect(row.right() - 200, row.top(), 150, row.height()), Qt::AlignVCenter | Qt::AlignRight, hotkey
		);
	}

	const bool fav = index.data(FavoriteRole).toBool();
	if (fav || hover)
		drawHeart(p, heartRect(row.adjusted(-4, -4, 4, 4), true), fav);

	if (slot == m_dropSlot)
	{
		p->setBrush(Qt::NoBrush);
		p->setPen(QPen(QColor(196, 140, 255), 2));
		p->drawRoundedRect(row.adjusted(1, 1, -1, -1), 10, 10);
	}
}


void SoundCardDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
	painter->save();
	painter->setRenderHint(QPainter::Antialiasing);
	painter->setRenderHint(QPainter::SmoothPixmapTransform);

	const bool hover = option.state & QStyle::State_MouseOver;
	const bool selected = option.state & QStyle::State_Selected;

	if (m_list)
		paintRow(painter, option.rect.adjusted(4, 4, -4, -4), index, hover, selected);
	else
		paintCard(painter, option.rect.adjusted(7, 7, -7, -7), index, hover, selected);

	painter->restore();
}


// ----------------------------------------------------------------------------------------------------------------
// SoundGridView
// ----------------------------------------------------------------------------------------------------------------

SoundGridView::SoundGridView(QWidget* parent) :
	QListView(parent)
{
	m_delegate = new SoundCardDelegate(this);
	setItemDelegate(m_delegate);

	setViewMode(QListView::IconMode);
	setResizeMode(QListView::Adjust);
	setMovement(QListView::Static);
	setFlow(QListView::LeftToRight);
	setWrapping(true);
	setSpacing(0);
	setUniformItemSizes(true);
	setSelectionMode(QAbstractItemView::SingleSelection);
	setEditTriggers(QAbstractItemView::NoEditTriggers);
	setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
	setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	setFrameShape(QFrame::NoFrame);
	setMouseTracking(true);
	setContextMenuPolicy(Qt::CustomContextMenu);
	setDragEnabled(true);
	setAcceptDrops(true);
	viewport()->setAcceptDrops(true);
	setDropIndicatorShown(false);
	setDragDropMode(QAbstractItemView::DragDrop);

	m_animTimer = new QTimer(this);
	m_animTimer->setInterval(140);
	connect(m_animTimer, &QTimer::timeout, this, &SoundGridView::onAnimTimer);

	updateGrid();
}


void SoundGridView::updateGrid()
{
	m_delegate->setListMode(m_list);
	if (m_list)
	{
		const int w = std::max(240, viewport()->width());
		const QSize cell(w, 62);
		m_delegate->setCellSize(cell);
		setGridSize(cell);
	}
	else
	{
		const QSize cell(m_cardSize + 14, m_cardSize + 14);
		m_delegate->setCellSize(cell);
		setGridSize(cell);
	}
	scheduleDelayedItemsLayout();
	viewport()->update();
}


void SoundGridView::setCardSize(int size)
{
	m_cardSize = std::min(260, std::max(96, size));
	updateGrid();
}


void SoundGridView::setListMode(bool list)
{
	m_list = list;
	updateGrid();
}


QModelIndex SoundGridView::findPlayingIndex() const
{
	if (m_playingFile.isEmpty() || !model())
		return QModelIndex();
	const int rows = model()->rowCount();
	for (int i = 0; i < rows; ++i)
	{
		const QModelIndex idx = model()->index(i, 0);
		if (idx.data(FileRole).toString() == m_playingFile)
			return idx;
	}
	return QModelIndex();
}


void SoundGridView::setPlayingFile(const QString& file)
{
	m_playingFile = file;
	m_playingIndex = QPersistentModelIndex(findPlayingIndex());
	m_delegate->setPlayingFile(file);
	m_hasPlaying = !file.isEmpty();
	if (m_hasPlaying && !m_paused)
		m_animTimer->start();
	else
		m_animTimer->stop();
	viewport()->update();
}


void SoundGridView::setPaused(bool paused)
{
	m_paused = paused;
	m_delegate->setPaused(paused);
	if (m_hasPlaying && !paused)
		m_animTimer->start();
	else
		m_animTimer->stop();
	viewport()->update();
}


void SoundGridView::setDark(bool dark)
{
	m_delegate->setDark(dark);
	viewport()->update();
}


void SoundGridView::onAnimTimer()
{
	m_delegate->setPhase(++m_phase);

	// Only the playing card changes (equalizer), repainting everything every tick would be wasteful
	if (!m_playingIndex.isValid() || m_playingIndex.data(FileRole).toString() != m_playingFile)
		m_playingIndex = QPersistentModelIndex(findPlayingIndex());
	if (m_playingIndex.isValid())
		viewport()->update(visualRect(QModelIndex(m_playingIndex)));
}


void SoundGridView::resizeEvent(QResizeEvent* event)
{
	QListView::resizeEvent(event);
	if (m_list)
		updateGrid();
}


int SoundGridView::slotAt(const QPoint& viewportPos) const
{
	const QModelIndex idx = indexAt(viewportPos);
	return idx.isValid() ? idx.data(SlotRole).toInt() : -1;
}


void SoundGridView::mouseReleaseEvent(QMouseEvent* event)
{
	if (event->button() == Qt::LeftButton)
	{
		const QModelIndex idx = indexAt(event->pos());
		if (idx.isValid() && idx.data(HasFileRole).toBool() &&
			SoundCardDelegate::heartRect(visualRect(idx), m_list).contains(event->pos()))
		{
			emit favoriteToggled(idx.data(SlotRole).toInt());
			return;
		}
	}
	QListView::mouseReleaseEvent(event);
}


void SoundGridView::startDrag(Qt::DropActions)
{
	const QModelIndex idx = currentIndex();
	if (!idx.isValid() || !idx.data(HasFileRole).toBool())
		return;

	QMimeData* mime = new QMimeData;
	mime->setData(kMimeSlot, QByteArray::number(idx.data(SlotRole).toInt()));

	QDrag* drag = new QDrag(this);
	drag->setMimeData(mime);
	QPixmap pm = viewport()->grab(visualRect(idx));
	if (!pm.isNull())
	{
		pm = pm.scaled(112, 112, Qt::KeepAspectRatio, Qt::SmoothTransformation);
		drag->setPixmap(pm);
		drag->setHotSpot(QPoint(pm.width() / 2, pm.height() / 2));
	}

	emit dragStarted();
	drag->exec(Qt::CopyAction | Qt::MoveAction, Qt::CopyAction);
	setDropHover(-1);
	clearSelection();
}


void SoundGridView::setDropHover(int slot)
{
	m_delegate->setDropSlot(slot);
	viewport()->update();
}


static bool acceptsMime(const QMimeData* mime)
{
	return mime && (mime->hasFormat(kMimeSlot) || mime->hasUrls());
}


void SoundGridView::dragEnterEvent(QDragEnterEvent* event)
{
	if (acceptsMime(event->mimeData()))
		event->acceptProposedAction();
	else
		event->ignore();
}


void SoundGridView::dragMoveEvent(QDragMoveEvent* event)
{
	if (!acceptsMime(event->mimeData()))
	{
		event->ignore();
		return;
	}
	event->acceptProposedAction();

	const QPoint pos = event->pos();
	setDropHover(slotAt(pos));

	// Scroll when the mouse is near the upper or lower edge
	QScrollBar* bar = verticalScrollBar();
	if (pos.y() < 36)
		bar->setValue(bar->value() - 22);
	else if (pos.y() > viewport()->height() - 36)
		bar->setValue(bar->value() + 22);
}


void SoundGridView::dragLeaveEvent(QDragLeaveEvent* event)
{
	setDropHover(-1);
	event->accept();
}


void SoundGridView::dropEvent(QDropEvent* event)
{
	const QMimeData* mime = event->mimeData();
	const int target = slotAt(event->pos());
	setDropHover(-1);

	if (mime && mime->hasFormat(kMimeSlot))
	{
		bool ok = false;
		const int source = mime->data(kMimeSlot).toInt(&ok);
		if (ok && target >= 0 && target != source)
			emit slotsDropped(source, target);
		event->acceptProposedAction();
	}
	else if (mime && mime->hasUrls())
	{
		emit filesDropped(target, mime->urls());
		event->acceptProposedAction();
	}
	else
		event->ignore();
}

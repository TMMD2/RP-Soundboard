// src/SoundGrid.h
// Model, filter, card painter and view for the grid of sounds. The view only paints what is visible, so
// hundreds of sounds with cover images stay fast.

#pragma once

#include <QAbstractListModel>
#include <QColor>
#include <QHash>
#include <QListView>
#include <QSet>
#include <QSortFilterProxyModel>
#include <QStringList>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QUrl>
#include <functional>

#include "ConfigModel.h"

// Drag & drop of a sound slot (from the grid to the queue or onto another slot)
static const char* const kMimeSlot = "application/x-rpsb-slot";

enum SoundRoles
{
	SlotRole = Qt::UserRole + 1,
	FileRole,
	TitleRole,
	HasFileRole,
	ColorRole,
	HotkeyRole,
	FavoriteRole,
	RecentRankRole,
};


class SoundSlotModel : public QAbstractListModel
{
	Q_OBJECT

  public:
	explicit SoundSlotModel(const ConfigModel* cfg, QObject* parent = nullptr);
	~SoundSlotModel() override;

	int rowCount(const QModelIndex& parent = QModelIndex()) const override;
	QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
	Qt::ItemFlags flags(const QModelIndex& index) const override;

	void setSlotCount(int n);
	int slotCount() const
	{
		return m_slots;
	}
	void refreshAll();

	void setShowHotkeys(bool show);
	void setHotkeyProvider(std::function<QString(int)> provider);
	void clearHotkeyCache();

	bool isFavorite(const QString& file) const;
	void toggleFavorite(const QString& file);
	void addRecent(const QString& file);
	int recentRank(const QString& file) const;

	int favoriteCount() const;
	int recentCount() const;
	int filledCount() const;

	static QString titleFor(const SoundInfo& info);

  private:
	void loadPrefs();
	void savePrefs();
	void scheduleSave();

	const ConfigModel* m_cfg;
	int m_slots = 0;
	bool m_showHotkeys = false;
	std::function<QString(int)> m_hotkeyProvider;
	mutable QHash<int, QString> m_hotkeyCache;
	QSet<QString> m_favorites;
	QStringList m_recents; // Newest first
	QTimer* m_saveTimer = nullptr;
};


class SoundFilterProxy : public QSortFilterProxyModel
{
	Q_OBJECT

  public:
	enum Mode
	{
		ModeAll,
		ModeFavorites,
		ModeRecents,
	};

	explicit SoundFilterProxy(QObject* parent = nullptr);
	void setMode(Mode mode);
	Mode mode() const
	{
		return m_mode;
	}
	void setText(const QString& text);

  protected:
	bool filterAcceptsRow(int row, const QModelIndex& parent) const override;
	bool lessThan(const QModelIndex& left, const QModelIndex& right) const override;

  private:
	Mode m_mode = ModeAll;
	QString m_text;
};


class SoundCardDelegate : public QStyledItemDelegate
{
	Q_OBJECT

  public:
	explicit SoundCardDelegate(QObject* parent = nullptr);

	void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
	QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;

	void setListMode(bool list)
	{
		m_list = list;
	}
	void setCellSize(const QSize& size)
	{
		m_cell = size;
	}
	void setPlayingFile(const QString& file)
	{
		m_playing = file;
	}
	void setPaused(bool paused)
	{
		m_paused = paused;
	}
	void setPhase(int phase)
	{
		m_phase = phase;
	}
	void setDropSlot(int slot)
	{
		m_dropSlot = slot;
	}
	void setDark(bool dark)
	{
		m_dark = dark;
	}

	static QRect heartRect(const QRect& cell, bool list);

  private:
	void paintCard(QPainter* p, const QRect& card, const QModelIndex& index, bool hover, bool selected) const;
	void paintRow(QPainter* p, const QRect& row, const QModelIndex& index, bool hover, bool selected) const;
	void paintCover(QPainter* p, const QRect& rect, const QModelIndex& index) const;
	void paintEqualizer(QPainter* p, const QRect& area) const;

	bool m_list = false;
	bool m_paused = false;
	bool m_dark = true;
	int m_phase = 0;
	int m_dropSlot = -1;
	QSize m_cell = QSize(160, 160);
	QString m_playing;
};


class SoundGridView : public QListView
{
	Q_OBJECT

  public:
	explicit SoundGridView(QWidget* parent = nullptr);

	void setCardSize(int size);
	int cardSize() const
	{
		return m_cardSize;
	}
	void setListMode(bool list);
	bool listMode() const
	{
		return m_list;
	}
	void setPlayingFile(const QString& file);
	void setPaused(bool paused);
	void setDark(bool dark);
	int slotAt(const QPoint& viewportPos) const; // -1 if there is none

  signals:
	void favoriteToggled(int slot);
	void slotsDropped(int sourceSlot, int targetSlot);
	void filesDropped(int targetSlot, const QList<QUrl>& urls);
	void dragStarted();

  protected:
	void resizeEvent(QResizeEvent* event) override;
	void mouseReleaseEvent(QMouseEvent* event) override;
	void startDrag(Qt::DropActions supported) override;
	void dragEnterEvent(QDragEnterEvent* event) override;
	void dragMoveEvent(QDragMoveEvent* event) override;
	void dragLeaveEvent(QDragLeaveEvent* event) override;
	void dropEvent(QDropEvent* event) override;

  private slots:
	void onAnimTimer();

  private:
	void updateGrid();
	void setDropHover(int slot);
	QModelIndex findPlayingIndex() const;

	SoundCardDelegate* m_delegate;
	QTimer* m_animTimer;
	int m_cardSize = 150;
	bool m_list = false;
	bool m_paused = false;
	int m_phase = 0;
	bool m_hasPlaying = false;
	QString m_playingFile;
	QPersistentModelIndex m_playingIndex;
};

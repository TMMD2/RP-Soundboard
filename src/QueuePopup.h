// src/QueuePopup.h
// The queue as a floating panel above the window. It does not take any space of the layout,
// can be moved by its title bar and accepts sounds that are dragged out of the grid.

#pragma once

#include <QFrame>
#include <QListWidget>
#include <QLabel>
#include <QPoint>
#include <QToolButton>

#include "SoundGrid.h"


class QueueListWidget : public QListWidget
{
	Q_OBJECT

  public:
	explicit QueueListWidget(QWidget* parent = nullptr);

  signals:
	// A slot of the grid was dropped at this row (-1 = at the end)
	void slotDropped(int slot, int row);

  protected:
	void dragEnterEvent(QDragEnterEvent* event) override;
	void dragMoveEvent(QDragMoveEvent* event) override;
	void dropEvent(QDropEvent* event) override;

  private:
	int dropRow(const QPoint& pos) const;
};


class QueuePopup : public QFrame
{
	Q_OBJECT

  public:
	explicit QueuePopup(QWidget* parent = nullptr);

	QueueListWidget* list() const
	{
		return m_list;
	}
	QToolButton* upButton() const
	{
		return m_up;
	}
	QToolButton* downButton() const
	{
		return m_down;
	}
	QToolButton* removeButton() const
	{
		return m_remove;
	}
	QToolButton* clearButton() const
	{
		return m_clear;
	}
	QToolButton* playButton() const
	{
		return m_play;
	}
	QToolButton* sortButton() const
	{
		return m_sort;
	}

	void setTitleCount(int count);
	void showPopup();
	void keepInsideParent();

  signals:
	void closeRequested();
	void slotDropped(int slot, int row);

  protected:
	bool eventFilter(QObject* watched, QEvent* event) override;

  private:
	QueueListWidget* m_list;
	QLabel* m_title;
	QWidget* m_header;
	QToolButton *m_up, *m_down, *m_remove, *m_clear, *m_play, *m_sort, *m_close;
	QPoint m_dragOffset;
	bool m_dragging = false;
	bool m_placed = false;
};

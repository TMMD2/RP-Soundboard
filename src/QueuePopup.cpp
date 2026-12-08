// src/QueuePopup.cpp

#include "common.h"

#include "QueuePopup.h"

#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QHBoxLayout>
#include <QMimeData>
#include <QMouseEvent>
#include <QVBoxLayout>
#include <algorithm>


QueueListWidget::QueueListWidget(QWidget* parent) :
	QListWidget(parent)
{
	setAcceptDrops(true);
	viewport()->setAcceptDrops(true);
	setDragEnabled(true);
	setDragDropMode(QAbstractItemView::InternalMove);
	setDefaultDropAction(Qt::MoveAction);
	setDropIndicatorShown(true);
	setSelectionMode(QAbstractItemView::SingleSelection);
	setIconSize(QSize(38, 38));
	setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
	setFrameShape(QFrame::NoFrame);
	setContextMenuPolicy(Qt::CustomContextMenu);
	setSpacing(2);
}


int QueueListWidget::dropRow(const QPoint& pos) const
{
	const QModelIndex idx = indexAt(pos);
	if (!idx.isValid())
		return -1;
	const QRect r = visualRect(idx);
	return pos.y() > r.center().y() ? idx.row() + 1 : idx.row();
}


void QueueListWidget::dragEnterEvent(QDragEnterEvent* event)
{
	if (event->mimeData()->hasFormat(kMimeSlot))
		event->acceptProposedAction();
	else
		QListWidget::dragEnterEvent(event);
}


void QueueListWidget::dragMoveEvent(QDragMoveEvent* event)
{
	if (event->mimeData()->hasFormat(kMimeSlot))
		event->acceptProposedAction();
	else
		QListWidget::dragMoveEvent(event);
}


void QueueListWidget::dropEvent(QDropEvent* event)
{
	if (event->mimeData()->hasFormat(kMimeSlot))
	{
		bool ok = false;
		const int slot = event->mimeData()->data(kMimeSlot).toInt(&ok);
		if (ok)
			emit slotDropped(slot, dropRow(event->pos()));
		event->acceptProposedAction();
		return;
	}
	QListWidget::dropEvent(event);
}


QueuePopup::QueuePopup(QWidget* parent) :
	QFrame(parent)
{
	setObjectName("queuePopup");
	setFixedSize(350, 440);
	setAttribute(Qt::WA_StyledBackground, true);
	hide();

	auto makeButton = [this](const QString& text, const QString& tip)
	{
		QToolButton* b = new QToolButton(this);
		b->setText(text);
		b->setToolTip(tip);
		b->setAutoRaise(true);
		b->setCursor(Qt::PointingHandCursor);
		return b;
	};

	m_header = new QWidget(this);
	m_header->setObjectName("queueHeader");
	m_header->setAttribute(Qt::WA_StyledBackground, true);
	m_header->setCursor(Qt::SizeAllCursor);
	m_header->installEventFilter(this);

	m_title = new QLabel("Queue (0)", m_header);
	m_title->setObjectName("queueTitle");
	m_title->setAttribute(Qt::WA_TransparentForMouseEvents, true);

	m_sort = makeButton("Sort", "Sort the queue");
	m_sort->setPopupMode(QToolButton::InstantPopup);
	m_clear = makeButton("Clear", "Remove everything from the queue");
	m_close = makeButton(QString(QChar(0x2715)), "Close (the queue keeps its sounds)");

	QHBoxLayout* hl = new QHBoxLayout(m_header);
	hl->setContentsMargins(14, 8, 8, 8);
	hl->setSpacing(4);
	hl->addWidget(m_title, 1);
	hl->addWidget(m_sort);
	hl->addWidget(m_clear);
	hl->addWidget(m_close);

	m_list = new QueueListWidget(this);
	m_list->setObjectName("queueList");
	m_list->setToolTip("Top = plays first. Drag sounds here from the grid, drag rows to reorder, double-click to play.");

	m_up = makeButton(QString(QChar(0x25B2)), "Move up (play earlier)");
	m_down = makeButton(QString(QChar(0x25BC)), "Move down (play later)");
	m_remove = makeButton(QString(QChar(0x00D7)), "Remove from queue");
	m_play = makeButton("Play", "Play the first sound of the queue now");
	m_play->setObjectName("queuePlay");

	QHBoxLayout* fl = new QHBoxLayout();
	fl->setContentsMargins(10, 6, 10, 10);
	fl->setSpacing(2);
	fl->addWidget(m_up);
	fl->addWidget(m_down);
	fl->addWidget(m_remove);
	fl->addStretch(1);
	fl->addWidget(m_play);

	QVBoxLayout* vl = new QVBoxLayout(this);
	vl->setContentsMargins(0, 0, 0, 0);
	vl->setSpacing(0);
	vl->addWidget(m_header);
	vl->addWidget(m_list, 1);
	vl->addLayout(fl);

	connect(m_close, &QToolButton::clicked, this, &QueuePopup::closeRequested);
	connect(m_list, &QueueListWidget::slotDropped, this, &QueuePopup::slotDropped);
}


void QueuePopup::setTitleCount(int count)
{
	m_title->setText(QString("Queue (%1)").arg(count));
}


void QueuePopup::keepInsideParent()
{
	QWidget* p = parentWidget();
	if (!p)
		return;
	const int x = std::min(std::max(0, pos().x()), std::max(0, p->width() - width()));
	const int y = std::min(std::max(0, pos().y()), std::max(0, p->height() - height()));
	move(x, y);
}


void QueuePopup::showPopup()
{
	QWidget* p = parentWidget();
	if (p && !m_placed)
	{
		// First time: bottom right, above the player bar
		move(p->width() - width() - 24, p->height() - height() - 110);
		m_placed = true;
	}
	keepInsideParent();
	show();
	raise();
}


bool QueuePopup::eventFilter(QObject* watched, QEvent* event)
{
	if (watched == m_header)
	{
		switch (event->type())
		{
		case QEvent::MouseButtonPress:
		{
			QMouseEvent* me = static_cast<QMouseEvent*>(event);
			if (me->button() == Qt::LeftButton)
			{
				m_dragging = true;
				m_dragOffset = me->globalPos() - pos();
				return true;
			}
			break;
		}
		case QEvent::MouseMove:
			if (m_dragging)
			{
				QMouseEvent* me = static_cast<QMouseEvent*>(event);
				move(me->globalPos() - m_dragOffset);
				keepInsideParent();
				return true;
			}
			break;
		case QEvent::MouseButtonRelease:
			m_dragging = false;
			break;
		default:
			break;
		}
	}
	return QFrame::eventFilter(watched, event);
}

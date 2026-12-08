// src/ModernStyle.cpp

#include "common.h"

#include "ModernStyle.h"

#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <cmath>

static const double kPi = 3.14159265358979323846;


QString buildModernStyleSheet(bool dark)
{
	struct Pal
	{
		const char *bg0, *panel, *panel2, *border, *text, *muted, *accent, *accent2, *hover, *input;
	};
	const Pal d = {"#0b0817", "#130e25", "#1c1535", "#2c2252", "#ece8ff", "#9a90c4",
				   "#7c3aed", "#a855f7", "#2a1f50", "#1a1331"};
	const Pal l = {"#f1edff", "#ffffff", "#ece6ff", "#d9cff7", "#1e1536", "#6b5f94",
				   "#7c3aed", "#a855f7", "#e4dbff", "#f7f4ff"};
	const Pal& p = dark ? d : l;

	QString css = R"(
QWidget#MainWindowRoot { background: @bg0; }
QWidget { color: @text; font-size: 13px; }
QLabel { background: transparent; }
QToolTip { background: @panel2; color: @text; border: 1px solid @accent; padding: 4px 6px; }

QFrame#topBar, QFrame#playerBar { background: @panel; border: 1px solid @border; border-radius: 16px; }
QFrame#sidebar, QFrame#rightPanel { background: @panel; border: 1px solid @border; border-radius: 16px; }
QFrame#library { background: transparent; }
QLabel#appTitle { font-size: 20px; font-weight: 700; }
QLabel#appSubtitle, QLabel#muted { color: @muted; }
QLabel#brand { color: @muted; font-size: 10px; }
QComboBox { background: @input; border: 1px solid @border; border-radius: 8px; padding: 3px 8px; }
QComboBox:hover { border-color: @accent2; }
QComboBox::drop-down { border: none; width: 18px; }
QComboBox QAbstractItemView { background: @panel; border: 1px solid @border; selection-background-color: @accent; selection-color: white; outline: none; }
QLabel#sectionTitle { font-size: 15px; font-weight: 700; padding: 2px 4px; }
QLabel#countLabel { color: @accent2; font-weight: 600; }
QLabel#nowTitle { font-size: 14px; font-weight: 700; }
QLabel#cover { background: @panel2; border-radius: 10px; }
QLabel#timeLabel { color: @muted; font-size: 11px; }

QLineEdit#search { background: @input; border: 1px solid @border; border-radius: 14px; padding: 8px 14px; selection-background-color: @accent; }
QLineEdit#search:focus { border: 1px solid @accent2; }

QPushButton { background: @panel2; border: 1px solid @border; border-radius: 10px; padding: 6px 14px; }
QPushButton:hover { border-color: @accent2; background: @hover; }
QPushButton:disabled { color: @muted; }
QPushButton#nav { text-align: left; padding: 10px 14px; border: none; background: transparent; font-weight: 600; border-radius: 12px; }
QPushButton#nav:hover { background: @hover; }
QPushButton#nav:checked { color: white; background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 @accent, stop:1 @accent2); }
QPushButton#cfg { text-align: left; padding: 9px 12px; border-radius: 12px; border: 1px solid transparent; background: transparent; font-weight: 600; }
QPushButton#cfg:hover { background: @hover; }
QPushButton#cfg:checked { color: white; background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 @accent, stop:1 @accent2); }
QPushButton#iconBtn, QToolButton#iconBtn { background: @panel2; border: 1px solid @border; border-radius: 12px; padding: 6px; min-width: 22px; min-height: 22px; }
QPushButton#iconBtn:hover, QToolButton#iconBtn:hover { border-color: @accent2; background: @hover; }
QPushButton#iconBtn:checked, QToolButton#iconBtn:checked { background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 @accent, stop:1 @accent2); border-color: @accent2; }
QPushButton#primary { background: qlineargradient(x1:0,y1:0,x2:1,y2:1, stop:0 @accent, stop:1 @accent2); border: none; border-radius: 26px; min-width: 52px; max-width: 52px; min-height: 52px; max-height: 52px; padding: 0; }
QPushButton#primary:hover { background: qlineargradient(x1:0,y1:0,x2:1,y2:1, stop:0 @accent2, stop:1 @accent); }
QPushButton#round { background: @panel2; border: 1px solid @border; border-radius: 20px; min-width: 40px; max-width: 40px; min-height: 40px; max-height: 40px; padding: 0; }
QPushButton#round:hover { border-color: @accent2; background: @hover; }
QPushButton#accentBtn { color: white; border: none; background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 @accent, stop:1 @accent2); font-weight: 600; }
QPushButton#accentBtn:hover { background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 @accent2, stop:1 @accent); }
QToolButton#pill { padding: 5px 14px; border: 1px solid @border; border-radius: 14px; background: @panel2; }
QToolButton#pill:hover { border-color: @accent2; }
QToolButton#pill:checked { color: white; border: 1px solid @accent2; background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 @accent, stop:1 @accent2); }

QSpinBox { background: @input; border: 1px solid @border; border-radius: 8px; padding: 4px 6px; }
QSpinBox:focus { border-color: @accent2; }
QCheckBox { spacing: 8px; }
QCheckBox::indicator { width: 16px; height: 16px; border-radius: 5px; border: 1px solid @border; background: @input; }
QCheckBox::indicator:checked { background: @accent; border-color: @accent2; }

QSlider::groove:horizontal { height: 5px; border-radius: 2px; background: @panel2; }
QSlider::sub-page:horizontal { border-radius: 2px; background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 @accent, stop:1 @accent2); }
QSlider::handle:horizontal { width: 14px; height: 14px; margin: -5px 0; border-radius: 7px; background: white; border: 2px solid @accent2; }
QSlider::handle:horizontal:disabled { border-color: @border; }

QScrollBar:vertical { background: transparent; width: 10px; margin: 2px; }
QScrollBar::handle:vertical { background: @border; border-radius: 4px; min-height: 30px; }
QScrollBar::handle:vertical:hover { background: @accent; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
QScrollArea { background: transparent; border: none; }
QWidget#settingsPage { background: transparent; }
QFrame#settingsGroup { background: @panel; border: 1px solid @border; border-radius: 14px; }

QMenu { background: @panel; border: 1px solid @border; padding: 6px; border-radius: 10px; }
QMenu::item { padding: 7px 22px; border-radius: 6px; }
QMenu::item:selected { background: @accent; color: white; }
QMenu::separator { height: 1px; background: @border; margin: 5px 8px; }

QFrame#queuePopup { background: @panel; border: 1px solid @accent2; border-radius: 16px; }
QWidget#queueHeader { background: @panel2; border-top-left-radius: 16px; border-top-right-radius: 16px; }
QLabel#queueTitle { font-size: 15px; font-weight: 700; }
QListWidget#queueList { background: transparent; border: none; outline: none; }
QListWidget#queueList::item { padding: 5px 8px; border-radius: 10px; }
QListWidget#queueList::item:selected { background: @accent; color: white; }
QListWidget#queueList::item:hover:!selected { background: @hover; }
QToolButton { border-radius: 8px; padding: 4px 8px; }
QToolButton:hover { background: @hover; }
QToolButton#queuePlay { color: white; padding: 5px 16px; background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 @accent, stop:1 @accent2); }
)";

	css.replace("@bg0", p.bg0);
	css.replace("@panel2", p.panel2);
	css.replace("@panel", p.panel);
	css.replace("@border", p.border);
	css.replace("@text", p.text);
	css.replace("@muted", p.muted);
	css.replace("@accent2", p.accent2);
	css.replace("@accent", p.accent);
	css.replace("@hover", p.hover);
	css.replace("@input", p.input);
	return css;
}


QPixmap makeGlyphPixmap(Glyph glyph, const QColor& color, int size)
{
	const qreal dpr = 2.0;
	QPixmap pm((int)(size * dpr), (int)(size * dpr));
	pm.setDevicePixelRatio(dpr);
	pm.fill(Qt::transparent);

	QPainter p(&pm);
	p.setRenderHint(QPainter::Antialiasing);
	const qreal s = size;
	const QRectF r(0, 0, s, s);
	QPen pen(color, std::max(1.6, s * 0.09));
	pen.setCapStyle(Qt::RoundCap);
	pen.setJoinStyle(Qt::RoundJoin);

	auto fillPath = [&](const QPainterPath& path)
	{
		p.setPen(Qt::NoPen);
		p.setBrush(color);
		p.drawPath(path);
	};

	switch (glyph)
	{
	case Glyph::Play:
	{
		QPainterPath path;
		path.moveTo(s * 0.32, s * 0.2);
		path.lineTo(s * 0.8, s * 0.5);
		path.lineTo(s * 0.32, s * 0.8);
		path.closeSubpath();
		fillPath(path);
		break;
	}
	case Glyph::Pause:
	{
		QPainterPath path;
		path.addRoundedRect(QRectF(s * 0.25, s * 0.2, s * 0.17, s * 0.6), 1.5, 1.5);
		path.addRoundedRect(QRectF(s * 0.58, s * 0.2, s * 0.17, s * 0.6), 1.5, 1.5);
		fillPath(path);
		break;
	}
	case Glyph::Stop:
	{
		QPainterPath path;
		path.addRoundedRect(QRectF(s * 0.25, s * 0.25, s * 0.5, s * 0.5), 3, 3);
		fillPath(path);
		break;
	}
	case Glyph::Next:
	{
		QPainterPath path;
		path.moveTo(s * 0.2, s * 0.22);
		path.lineTo(s * 0.62, s * 0.5);
		path.lineTo(s * 0.2, s * 0.78);
		path.closeSubpath();
		path.addRoundedRect(QRectF(s * 0.68, s * 0.22, s * 0.13, s * 0.56), 1.5, 1.5);
		fillPath(path);
		break;
	}
	case Glyph::Plus:
		p.setPen(pen);
		p.drawLine(QPointF(s * 0.5, s * 0.22), QPointF(s * 0.5, s * 0.78));
		p.drawLine(QPointF(s * 0.22, s * 0.5), QPointF(s * 0.78, s * 0.5));
		break;
	case Glyph::Queue:
		p.setPen(pen);
		p.drawLine(QPointF(s * 0.2, s * 0.28), QPointF(s * 0.8, s * 0.28));
		p.drawLine(QPointF(s * 0.2, s * 0.5), QPointF(s * 0.8, s * 0.5));
		p.drawLine(QPointF(s * 0.2, s * 0.72), QPointF(s * 0.55, s * 0.72));
		break;
	case Glyph::Grid:
	{
		QPainterPath path;
		const qreal c = s * 0.28;
		path.addRoundedRect(QRectF(s * 0.16, s * 0.16, c, c), 3, 3);
		path.addRoundedRect(QRectF(s * 0.56, s * 0.16, c, c), 3, 3);
		path.addRoundedRect(QRectF(s * 0.16, s * 0.56, c, c), 3, 3);
		path.addRoundedRect(QRectF(s * 0.56, s * 0.56, c, c), 3, 3);
		fillPath(path);
		break;
	}
	case Glyph::List:
		p.setPen(pen);
		for (int i = 0; i < 3; ++i)
		{
			const qreal y = s * (0.27 + 0.23 * i);
			p.drawPoint(QPointF(s * 0.2, y));
			p.drawLine(QPointF(s * 0.34, y), QPointF(s * 0.82, y));
		}
		break;
	case Glyph::Home:
	{
		QPainterPath path;
		path.moveTo(s * 0.5, s * 0.15);
		path.lineTo(s * 0.88, s * 0.5);
		path.lineTo(s * 0.77, s * 0.5);
		path.lineTo(s * 0.77, s * 0.82);
		path.lineTo(s * 0.58, s * 0.82);
		path.lineTo(s * 0.58, s * 0.6);
		path.lineTo(s * 0.42, s * 0.6);
		path.lineTo(s * 0.42, s * 0.82);
		path.lineTo(s * 0.23, s * 0.82);
		path.lineTo(s * 0.23, s * 0.5);
		path.lineTo(s * 0.12, s * 0.5);
		path.closeSubpath();
		fillPath(path);
		break;
	}
	case Glyph::Star:
	{
		QPainterPath path;
		for (int i = 0; i < 10; ++i)
		{
			const qreal rad = (i % 2 == 0 ? 0.4 : 0.17) * s;
			const qreal a = -kPi / 2 + i * kPi / 5;
			const QPointF pt(s * 0.5 + rad * std::cos(a), s * 0.54 + rad * std::sin(a));
			if (i == 0)
				path.moveTo(pt);
			else
				path.lineTo(pt);
		}
		path.closeSubpath();
		fillPath(path);
		break;
	}
	case Glyph::Clock:
		p.setPen(pen);
		p.setBrush(Qt::NoBrush);
		p.drawEllipse(r.adjusted(s * 0.14, s * 0.14, -s * 0.14, -s * 0.14));
		p.drawLine(QPointF(s * 0.5, s * 0.3), QPointF(s * 0.5, s * 0.5));
		p.drawLine(QPointF(s * 0.5, s * 0.5), QPointF(s * 0.65, s * 0.58));
		break;
	case Glyph::Gear:
	{
		p.setPen(pen);
		p.setBrush(Qt::NoBrush);
		p.drawEllipse(r.adjusted(s * 0.3, s * 0.3, -s * 0.3, -s * 0.3));
		for (int i = 0; i < 8; ++i)
		{
			const qreal a = i * kPi / 4;
			p.drawLine(
				QPointF(s * 0.5 + s * 0.28 * std::cos(a), s * 0.5 + s * 0.28 * std::sin(a)),
				QPointF(s * 0.5 + s * 0.4 * std::cos(a), s * 0.5 + s * 0.4 * std::sin(a))
			);
		}
		break;
	}
	case Glyph::Sun:
	{
		p.setPen(Qt::NoPen);
		p.setBrush(color);
		p.drawEllipse(QPointF(s * 0.5, s * 0.5), s * 0.2, s * 0.2);
		p.setPen(pen);
		for (int i = 0; i < 8; ++i)
		{
			const qreal a = i * kPi / 4;
			p.drawLine(
				QPointF(s * 0.5 + s * 0.31 * std::cos(a), s * 0.5 + s * 0.31 * std::sin(a)),
				QPointF(s * 0.5 + s * 0.43 * std::cos(a), s * 0.5 + s * 0.43 * std::sin(a))
			);
		}
		break;
	}
	case Glyph::Moon:
	{
		QPainterPath full;
		full.addEllipse(QPointF(s * 0.5, s * 0.5), s * 0.34, s * 0.34);
		QPainterPath cut;
		cut.addEllipse(QPointF(s * 0.66, s * 0.4), s * 0.3, s * 0.3);
		fillPath(full.subtracted(cut));
		break;
	}
	case Glyph::Keyboard:
		p.setPen(pen);
		p.setBrush(Qt::NoBrush);
		p.drawRoundedRect(QRectF(s * 0.12, s * 0.28, s * 0.76, s * 0.44), 4, 4);
		p.drawLine(QPointF(s * 0.3, s * 0.58), QPointF(s * 0.7, s * 0.58));
		break;
	}
	return pm;
}


QIcon makeGlyphIcon(Glyph glyph, const QColor& color, int size)
{
	return QIcon(makeGlyphPixmap(glyph, color, size));
}


QIcon makeToggleIcon(Glyph glyph, const QColor& normal, const QColor& checked, int size)
{
	QIcon icon;
	icon.addPixmap(makeGlyphPixmap(glyph, normal, size), QIcon::Normal, QIcon::Off);
	icon.addPixmap(makeGlyphPixmap(glyph, checked, size), QIcon::Normal, QIcon::On);
	return icon;
}

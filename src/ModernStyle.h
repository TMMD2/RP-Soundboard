// src/ModernStyle.h
// Style sheet of the new interface (dark purple like the reference picture, plus a light variant)

#pragma once

#include <QString>
#include <QColor>
#include <QIcon>
#include <QPixmap>

QString buildModernStyleSheet(bool dark);

enum class Glyph
{
	Play,
	Pause,
	Stop,
	Next,
	Plus,
	Queue,
	Grid,
	List,
	Home,
	Star,
	Clock,
	Gear,
	Sun,
	Moon,
	Keyboard,
};

// Crisp icons drawn with QPainter, so no extra image files are needed
QPixmap makeGlyphPixmap(Glyph glyph, const QColor& color, int size = 22);
QIcon makeGlyphIcon(Glyph glyph, const QColor& color, int size = 22);

// Icon that is drawn in `normal` and (for checked buttons) in `checked`
QIcon makeToggleIcon(Glyph glyph, const QColor& normal, const QColor& checked, int size = 22);

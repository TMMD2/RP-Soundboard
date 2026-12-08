// src/CoverCache.h
// Loads the cover image of a sound in the background and keeps the result in a small cache.
// Order: image chosen by the user -> image next to the file (same name, cover.jpg, folder.png ...)
//        -> picture embedded in the file (ID3v2 of mp3, PICTURE block of flac).

#pragma once

#include <QObject>
#include <QCache>
#include <QHash>
#include <QPixmap>
#include <QSet>
#include <QString>
#include <QThreadPool>

class CoverCache : public QObject
{
	Q_OBJECT

  public:
	static CoverCache& instance();

	// Returns the cover if it is loaded already. Otherwise a null pixmap is returned, the loading is started in
	// the background and coverReady() is emitted when it is done (also if there is no cover at all).
	QPixmap cover(const QString& filename);

	// True once it is known that there is no cover for this file at all
	bool hasNoCover(const QString& filename) const;

	// Cover chosen by the user, an empty path removes it again
	void setCustomCover(const QString& filename, const QString& imagePath);
	QString customCover(const QString& filename) const;

	// Edge length of the cached pictures in pixels
	static constexpr int coverSize = 192;

  signals:
	void coverReady(const QString& filename);

  private slots:
	void onLoaded(const QString& filename, const QImage& image);

  private:
	CoverCache();
	void loadCustomCovers();
	void saveCustomCovers();

	QCache<QString, QPixmap> m_cache;
	QSet<QString> m_pending;
	QSet<QString> m_none;
	QHash<QString, QString> m_custom;
	bool m_customLoaded = false;
	QThreadPool m_pool; // Own pool with few threads, so loading many covers never starves the TeamSpeak client
	int m_priority = 0;
};

// src/CoverCache.cpp

#include "common.h"

#include "CoverCache.h"
#include "ConfigModel.h"
#include "UiSettings.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QMetaObject>
#include <QRunnable>
#include <QSettings>
#include <QThreadPool>
#include <algorithm>

namespace
{

const qint64 kMaxTagBytes = 24 * 1024 * 1024;

quint32 readBE32(const QByteArray& b, int pos)
{
	if (pos < 0 || pos + 4 > b.size())
		return 0;
	return ((quint32)(uchar)b[pos] << 24) | ((quint32)(uchar)b[pos + 1] << 16) | ((quint32)(uchar)b[pos + 2] << 8) |
		   (quint32)(uchar)b[pos + 3];
}

quint32 readSynchsafe(const QByteArray& b, int pos)
{
	if (pos < 0 || pos + 4 > b.size())
		return 0;
	return ((quint32)(uchar)b[pos] << 21) | ((quint32)(uchar)b[pos + 1] << 14) | ((quint32)(uchar)b[pos + 2] << 7) |
		   (quint32)(uchar)b[pos + 3];
}

QByteArray removeUnsync(const QByteArray& in)
{
	QByteArray out;
	out.reserve(in.size());
	for (int i = 0; i < in.size(); ++i)
	{
		out.append(in[i]);
		if ((uchar)in[i] == 0xFF && i + 1 < in.size() && in[i + 1] == '\0')
			++i;
	}
	return out;
}

// Position behind the terminating zero of a text field, -1 if there is none
int skipText(const QByteArray& d, int pos, int encoding)
{
	const bool wide = encoding == 1 || encoding == 2;
	if (!wide)
	{
		const int z = d.indexOf('\0', pos);
		return z < 0 ? -1 : z + 1;
	}
	for (int i = pos; i + 1 < d.size(); i += 2)
		if (d[i] == '\0' && d[i + 1] == '\0')
			return i + 2;
	return -1;
}

QImage imageFromId3(const QString& path)
{
	QFile f(path);
	if (!f.open(QIODevice::ReadOnly))
		return QImage();

	const QByteArray head = f.read(10);
	if (head.size() < 10 || !head.startsWith("ID3"))
		return QImage();

	const int version = (uchar)head[3];
	const int flags = (uchar)head[5];
	qint64 tagSize = readSynchsafe(head, 6);
	if (tagSize <= 0 || tagSize > kMaxTagBytes || version < 2 || version > 4)
		return QImage();

	QByteArray tag = f.read(tagSize);
	if (version < 4 && (flags & 0x80))
		tag = removeUnsync(tag);

	int pos = 0;
	if (flags & 0x40) // Extended header
	{
		if (version == 3)
			pos = 4 + (int)readBE32(tag, 0);
		else if (version == 4)
			pos = (int)readSynchsafe(tag, 0);
	}

	QImage fallback;
	const int idLen = version == 2 ? 3 : 4;
	const int headLen = version == 2 ? 6 : 10;

	while (pos + headLen <= tag.size())
	{
		if (tag[pos] == '\0')
			break; // Padding

		const QByteArray id = tag.mid(pos, idLen);
		int size = 0;
		int frameFlags = 0;
		if (version == 2)
			size = ((uchar)tag[pos + 3] << 16) | ((uchar)tag[pos + 4] << 8) | (uchar)tag[pos + 5];
		else
		{
			size = (int)(version == 4 ? readSynchsafe(tag, pos + 4) : readBE32(tag, pos + 4));
			frameFlags = ((uchar)tag[pos + 8] << 8) | (uchar)tag[pos + 9];
		}
		if (size <= 0 || pos + headLen + size > tag.size())
			break;

		if (id == "APIC" || id == "PIC")
		{
			QByteArray d = tag.mid(pos + headLen, size);
			if (version == 4 && (frameFlags & 0x0002))
				d = removeUnsync(d);

			if (!d.isEmpty())
			{
				const int encoding = (uchar)d[0];
				int p = 1;
				if (version == 2)
					p += 3; // Image format, 3 letters
				else
				{
					const int z = d.indexOf('\0', p); // Mime type is always latin1
					p = z < 0 ? -1 : z + 1;
				}
				if (p > 0 && p < d.size())
				{
					const int pictureType = (uchar)d[p];
					++p;
					p = skipText(d, p, encoding);
					if (p > 0 && p < d.size())
					{
						QImage img = QImage::fromData(d.mid(p));
						if (!img.isNull())
						{
							if (pictureType == 3) // Front cover
								return img;
							if (fallback.isNull())
								fallback = img;
						}
					}
				}
			}
		}
		pos += headLen + size;
	}
	return fallback;
}

QImage imageFromFlac(const QString& path)
{
	QFile f(path);
	if (!f.open(QIODevice::ReadOnly))
		return QImage();
	if (f.read(4) != "fLaC")
		return QImage();

	QImage fallback;
	for (int guard = 0; guard < 64; ++guard)
	{
		const QByteArray bh = f.read(4);
		if (bh.size() < 4)
			break;
		const bool last = ((uchar)bh[0] & 0x80) != 0;
		const int type = (uchar)bh[0] & 0x7F;
		const qint64 len = ((uchar)bh[1] << 16) | ((uchar)bh[2] << 8) | (uchar)bh[3];

		if (type == 6 && len > 32 && len < kMaxTagBytes)
		{
			const QByteArray d = f.read(len);
			int p = 0;
			const quint32 pictureType = readBE32(d, p);
			p += 4;
			const quint32 mimeLen = readBE32(d, p);
			p += 4 + (int)mimeLen;
			const quint32 descLen = readBE32(d, p);
			p += 4 + (int)descLen;
			p += 16; // width, height, depth, colors
			const quint32 dataLen = readBE32(d, p);
			p += 4;
			if (p > 0 && (qint64)p + dataLen <= d.size())
			{
				QImage img = QImage::fromData(d.mid(p, (int)dataLen));
				if (!img.isNull())
				{
					if (pictureType == 3)
						return img;
					if (fallback.isNull())
						fallback = img;
				}
			}
		}
		else if (!f.seek(f.pos() + len))
			break;

		if (last)
			break;
	}
	return fallback;
}

QImage imageNextToFile(const QString& path)
{
	const QFileInfo info(path);
	const QDir dir = info.absoluteDir();
	const QStringList exts = {"png", "jpg", "jpeg", "webp", "bmp"};

	QStringList names;
	names << info.completeBaseName() << "cover" << "folder" << "front" << "album";
	for (const QString& name : names)
		for (const QString& ext : exts)
		{
			const QString candidate = dir.filePath(name + "." + ext);
			if (QFileInfo::exists(candidate))
			{
				QImage img(candidate);
				if (!img.isNull())
					return img;
			}
		}
	return QImage();
}

QImage squareCover(const QImage& src)
{
	if (src.isNull())
		return QImage();
	const int s = CoverCache::coverSize;
	QImage scaled = src.scaled(s, s, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
	const int x = std::max(0, (scaled.width() - s) / 2);
	const int y = std::max(0, (scaled.height() - s) / 2);
	return scaled.copy(x, y, s, s).convertToFormat(QImage::Format_ARGB32_Premultiplied);
}


class CoverLoadTask : public QRunnable
{
  public:
	CoverLoadTask(QObject* receiver, const QString& filename, const QString& custom) :
		m_receiver(receiver),
		m_filename(filename),
		m_custom(custom)
	{
		setAutoDelete(true);
	}

	void run() override
	{
		QImage img;
		if (!m_custom.isEmpty())
			img = QImage(m_custom);
		if (img.isNull())
			img = imageNextToFile(m_filename);
		if (img.isNull())
		{
			const QString ext = QFileInfo(m_filename).suffix().toLower();
			if (ext == "flac")
				img = imageFromFlac(m_filename);
			else if (ext == "mp3" || ext == "mp2" || ext == "aac" || ext == "wav" || ext == "ogg" || ext == "opus")
				img = imageFromId3(m_filename);
		}
		const QImage result = squareCover(img);
		QMetaObject::invokeMethod(
			m_receiver, "onLoaded", Qt::QueuedConnection, Q_ARG(QString, m_filename), Q_ARG(QImage, result)
		);
	}

  private:
	QObject* m_receiver;
	QString m_filename;
	QString m_custom;
};

} // namespace


CoverCache::CoverCache() :
	m_cache(48 * 1024) // Cost is measured in KB
{
	qRegisterMetaType<QImage>("QImage");
	m_pool.setMaxThreadCount(2);
}


CoverCache& CoverCache::instance()
{
	static CoverCache* inst = new CoverCache(); // Lives as long as the plugin
	return *inst;
}


void CoverCache::loadCustomCovers()
{
	if (m_customLoaded)
		return;
	m_customLoaded = true;
	QSettings s(rpsbUiIniPath(), QSettings::IniFormat);
	const int n = s.beginReadArray("covers");
	for (int i = 0; i < n; ++i)
	{
		s.setArrayIndex(i);
		const QString file = s.value("file").toString();
		const QString image = s.value("image").toString();
		if (!file.isEmpty() && !image.isEmpty())
			m_custom.insert(file, image);
	}
	s.endArray();
}


void CoverCache::saveCustomCovers()
{
	QSettings s(rpsbUiIniPath(), QSettings::IniFormat);
	s.beginWriteArray("covers");
	int i = 0;
	for (auto it = m_custom.constBegin(); it != m_custom.constEnd(); ++it, ++i)
	{
		s.setArrayIndex(i);
		s.setValue("file", it.key());
		s.setValue("image", it.value());
	}
	s.endArray();
}


QString CoverCache::customCover(const QString& filename) const
{
	const_cast<CoverCache*>(this)->loadCustomCovers();
	return m_custom.value(filename);
}


void CoverCache::setCustomCover(const QString& filename, const QString& imagePath)
{
	loadCustomCovers();
	if (imagePath.isEmpty())
		m_custom.remove(filename);
	else
		m_custom.insert(filename, imagePath);
	saveCustomCovers();

	m_cache.remove(filename);
	m_none.remove(filename);
	emit coverReady(filename);
}


bool CoverCache::hasNoCover(const QString& filename) const
{
	return m_none.contains(filename);
}


QPixmap CoverCache::cover(const QString& filename)
{
	if (filename.isEmpty())
		return QPixmap();

	if (QPixmap* pm = m_cache.object(filename))
		return *pm;

	if (m_none.contains(filename) || m_pending.contains(filename))
		return QPixmap();

	loadCustomCovers();
	m_pending.insert(filename);
	// The newest request runs first: it is the one that is visible right now while scrolling
	m_pool.start(new CoverLoadTask(this, filename, m_custom.value(filename)), ++m_priority);
	return QPixmap();
}


void CoverCache::onLoaded(const QString& filename, const QImage& image)
{
	m_pending.remove(filename);
	if (image.isNull())
		m_none.insert(filename);
	else
	{
		QPixmap* pm = new QPixmap(QPixmap::fromImage(image));
		const int cost = std::max(1, image.width() * image.height() * 4 / 1024);
		m_cache.insert(filename, pm, cost);
	}
	emit coverReady(filename);
}

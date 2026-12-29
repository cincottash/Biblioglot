#include "ZipArchive.h"

#include <QFile>

#include <zlib.h>

namespace core {

namespace {

quint16 u16(const QByteArray& d, qsizetype at)
{
    const auto* p = reinterpret_cast<const uchar*>(d.constData() + at);
    return quint16(p[0] | (p[1] << 8));
}

quint32 u32(const QByteArray& d, qsizetype at)
{
    const auto* p = reinterpret_cast<const uchar*>(d.constData() + at);
    return quint32(p[0]) | (quint32(p[1]) << 8) | (quint32(p[2]) << 16) | (quint32(p[3]) << 24);
}

QString normalized(const QString& name)
{
    QString n = name;
    while (n.startsWith(QLatin1Char('/'))) n.remove(0, 1);
    return n;
}

}  // namespace

bool ZipArchive::open(const QString& path, QString* error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("The file can't be read (%1).").arg(f.errorString());
        return false;
    }
    return openData(f.readAll(), error);
}

bool ZipArchive::openInPlace(const QString& path, QString* error)
{
    auto f = std::make_shared<QFile>(path);
    if (!f->open(QIODevice::ReadOnly | QIODevice::Unbuffered)) {
        if (error) *error = QStringLiteral("The file can't be read (%1).").arg(f->errorString());
        return false;
    }
    m_data.clear();
    m_file = std::move(f);
    m_entries.clear();
    m_order.clear();
    m_encrypted = false;
    return parseCentralDirectory(error);
}

QByteArray ZipArchive::bytes(qint64 at, qint64 count) const
{
    if (at < 0 || count <= 0) return {};
    if (!m_file) return at < m_data.size() ? m_data.sliced(at, qMin<qint64>(count, m_data.size() - at)) : QByteArray();
    return m_file->seek(at) ? m_file->read(count) : QByteArray();
}

bool ZipArchive::openData(const QByteArray& data, QString* error)
{
    m_file.reset();
    m_data = data;
    m_entries.clear();
    m_order.clear();
    m_encrypted = false;
    return parseCentralDirectory(error);
}

bool ZipArchive::parseCentralDirectory(QString* error)
{
    // The end-of-central-directory record is in the last 64 KB + 22 bytes (after an optional comment).
    const qint64 size = m_file ? m_file->size() : m_data.size();
    const qint64 tailAt = qMax<qint64>(0, size - 22 - 65535);
    const QByteArray tail = bytes(tailAt, size - tailAt);
    qsizetype eocd = -1;
    for (qsizetype i = tail.size() - 22; i >= 0; --i) {
        if (u32(tail, i) == 0x06054b50) {
            eocd = i;
            break;
        }
    }
    if (eocd < 0) {
        if (error) *error = QStringLiteral("The file isn't a zip archive (an EPUB file is one).");
        return false;
    }
    const quint16 count = u16(tail, eocd + 10);
    const quint32 cdOffset = u32(tail, eocd + 16);
    if (cdOffset == 0xFFFFFFFFu || count == 0xFFFF) {
        if (error) *error = QStringLiteral("Zip64 archives aren't supported.");
        return false;
    }
    // The list of files is nearly always in that last piece already.
    const QByteArray list = cdOffset >= tailAt ? tail.sliced(qMin<qsizetype>(tail.size(), cdOffset - tailAt)) : bytes(cdOffset, size - cdOffset);
    const qsizetype n = list.size();
    qsizetype p = 0;
    for (int i = 0; i < count; ++i) {
        if (p + 46 > n || u32(list, p) != 0x02014b50) {
            if (error) *error = QStringLiteral("The zip archive is damaged (its file list is incomplete).");
            return false;
        }
        Entry e;
        const quint16 flags = u16(list, p + 8);
        e.method = u16(list, p + 10);
        e.compressedSize = u32(list, p + 20);
        e.size = u32(list, p + 24);
        const quint16 nameLen = u16(list, p + 28), extraLen = u16(list, p + 30), commentLen = u16(list, p + 32);
        e.localHeaderOffset = u32(list, p + 42);
        e.encrypted = flags & 1;
        if (p + 46 + nameLen > n) break;
        const QByteArray rawName = list.mid(p + 46, nameLen);
        // Bit 11 marks UTF-8 names; most EPUB tools write ASCII names anyway.
        const QString name = (flags & 0x800) ? QString::fromUtf8(rawName) : QString::fromLatin1(rawName);
        if (e.encrypted) m_encrypted = true;
        if (!name.endsWith(QLatin1Char('/'))) {
            m_entries.insert(name, e);
            m_order << name;
        }
        p += 46 + nameLen + extraLen + commentLen;
    }
    return true;
}

bool ZipArchive::contains(const QString& name) const { return m_entries.contains(normalized(name)); }

QByteArray ZipArchive::read(const QString& name, qint64 most, bool* ok) const
{
    if (ok) *ok = false;
    const auto it = m_entries.constFind(normalized(name));
    if (it == m_entries.cend() || it->encrypted) return {};
    Entry e = *it;
    const bool part = most >= 0 && most < qint64(e.size);
    if (part) {   // packed they are never more by more than a few bytes
        e.size = quint32(most);
        e.compressedSize = quint32(qMin<qint64>(e.compressedSize, most + most / 1000 + 64));
    }
    const qint64 h = e.localHeaderOffset;
    // In place its header and its bytes come in one read: the header's name and extras are short.
    constexpr qint64 kHeader = 30, kNames = 1024;
    QByteArray read = m_file ? bytes(h, kHeader + kNames + e.compressedSize) : QByteArray();
    const QByteArray& from = m_file ? read : m_data;
    const qsizetype at = m_file ? 0 : qsizetype(h);
    if (at + kHeader > from.size() || u32(from, at) != 0x04034b50) return {};
    qsizetype start = at + kHeader + u16(from, at + 26) + u16(from, at + 28);
    if (m_file && start + qsizetype(e.compressedSize) > read.size()) {   // longer names than that
        read = bytes(h + start, e.compressedSize);
        start = 0;
    }
    if (start + qsizetype(e.compressedSize) > from.size()) return {};
    if (e.method == 0) {
        if (ok) *ok = true;
        return from.mid(start, part ? e.size : e.compressedSize);
    }
    if (e.method != 8) return {};   // only "stored" and "deflate" appear in EPUB files

    QByteArray out;
    out.resize(qsizetype(e.size));
    z_stream zs{};
    zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(from.constData() + start));
    zs.avail_in = e.compressedSize;
    zs.next_out = reinterpret_cast<Bytef*>(out.data());
    zs.avail_out = e.size;
    if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) return {};   // raw deflate, no zlib header
    const int rc = inflate(&zs, part ? Z_SYNC_FLUSH : Z_FINISH);
    const uLong produced = zs.total_out;
    inflateEnd(&zs);
    if (rc != Z_STREAM_END && !(rc == Z_BUF_ERROR && produced == e.size) && !(part && rc == Z_OK)) return {};
    out.resize(qsizetype(produced));
    if (ok) *ok = true;
    return out;
}

}  // namespace core

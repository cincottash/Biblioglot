#include "Audiobook.h"

#include "core/services/LocalCatalog.h"

#include <QCollator>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QtEndian>

#include <algorithm>

namespace core::audio {

namespace {

constexpr qint64 kLargestTag = 24 * 1024 * 1024;   // a tag with its cover; more than this isn't read

quint32 be32(const QByteArray& d, qsizetype at) { return at >= 0 && at + 4 <= d.size() ? qFromBigEndian<quint32>(d.constData() + at) : 0; }
quint16 be16(const QByteArray& d, qsizetype at) { return at >= 0 && at + 2 <= d.size() ? qFromBigEndian<quint16>(d.constData() + at) : 0; }
quint64 be64(const QByteArray& d, qsizetype at) { return at >= 0 && at + 8 <= d.size() ? qFromBigEndian<quint64>(d.constData() + at) : 0; }
quint32 le32(const QByteArray& d, qsizetype at) { return at >= 0 && at + 4 <= d.size() ? qFromLittleEndian<quint32>(d.constData() + at) : 0; }
quint16 le16(const QByteArray& d, qsizetype at) { return at >= 0 && at + 2 <= d.size() ? qFromLittleEndian<quint16>(d.constData() + at) : 0; }
quint8 u8(const QByteArray& d, qsizetype at) { return at >= 0 && at < d.size() ? quint8(d.at(at)) : 0; }

QByteArray readAt(QFile& f, qint64 at, qint64 size)
{
    if (at < 0 || size <= 0 || !f.seek(at)) return {};
    return f.read(size);
}

// ---------------------------------------------------------------- MP3

// A text frame of an ID3 tag: its encoding, then the text.
QString id3Text(const QByteArray& d)
{
    if (d.isEmpty()) return {};
    const QByteArray t = d.mid(1);
    QString s;
    switch (d.at(0)) {
    case 1:   // UTF-16 with a byte order mark
        s = u8(t, 0) == 0xFE && u8(t, 1) == 0xFF ? QString() : QString::fromUtf16(reinterpret_cast<const char16_t*>(t.constData()), t.size() / 2);
        if (s.isEmpty() && t.size() > 2)
            for (qsizetype i = 2; i + 1 < t.size(); i += 2) s += QChar(be16(t, i));
        break;
    case 2:
        for (qsizetype i = 0; i + 1 < t.size(); i += 2) s += QChar(be16(t, i));
        break;
    case 3: s = QString::fromUtf8(t); break;
    default: s = QString::fromLatin1(t); break;
    }
    if (s.startsWith(QChar(0xFEFF))) s.remove(0, 1);
    if (const qsizetype end = s.indexOf(QChar(0)); end >= 0) s.truncate(end);
    return s.simplified();
}

// The tag at the file's beginning; where the sound starts after it.
qint64 readId3(QFile& f, Details& out)
{
    const QByteArray head = readAt(f, 0, 10);
    if (!head.startsWith("ID3")) return 0;
    auto synchsafe = [](const QByteArray& d, qsizetype at) {
        return quint32(u8(d, at) & 0x7F) << 21 | quint32(u8(d, at + 1) & 0x7F) << 14 | quint32(u8(d, at + 2) & 0x7F) << 7 | quint32(u8(d, at + 3) & 0x7F);
    };
    const int version = u8(head, 3);
    const qint64 size = synchsafe(head, 6), end = 10 + size + (u8(head, 5) & 0x10 ? 10 : 0);
    if (size > kLargestTag || version < 2 || version > 4 || (u8(head, 5) & 0x80)) return end;   // (unsynchronised tags are rare: skipped)
    const QByteArray d = readAt(f, 10, size);
    qsizetype i = u8(head, 5) & 0x40 && version > 2 ? (version == 4 ? qsizetype(synchsafe(d, 0)) : qsizetype(be32(d, 0)) + 4) : 0;
    const int idSize = version == 2 ? 3 : 4, headSize = version == 2 ? 6 : 10;
    while (i >= 0 && i + headSize < d.size() && d.at(i) != 0) {
        const QByteArray id = d.mid(i, idSize);
        const qint64 n = version == 2 ? qint64(u8(d, i + 3)) << 16 | qint64(u8(d, i + 4)) << 8 | u8(d, i + 5) : version == 4 ? qint64(synchsafe(d, i + 4)) : qint64(be32(d, i + 4));
        i += headSize;
        if (n <= 0 || i + n > d.size()) break;
        const QByteArray frame = d.mid(i, n);
        i += n;
        if (id == "TIT2" || id == "TT2") out.title = id3Text(frame);
        else if (id == "TALB" || id == "TAL") out.album = id3Text(frame);
        else if (id == "TPE1" || id == "TP1") out.author = id3Text(frame);
        else if ((id == "APIC" || id == "PIC") && out.cover.isEmpty()) {
            // Its type and description come before the picture: found by the picture's own first bytes.
            for (const QByteArray& start : {QByteArray("\xFF\xD8\xFF"), QByteArray("\x89PNG\r\n")})
                if (const qsizetype at = frame.left(600).indexOf(start); at >= 0) out.cover = frame.mid(at);
        }
    }
    return end;
}

void readMp3(QFile& f, Details& out)
{
    const qint64 start = readId3(f, out);
    qint64 end = f.size();
    if (readAt(f, end - 128, 3) == "TAG") end -= 128;   // the old tag at the end
    static const int bitrates[2][16] = {{0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0},   // MPEG 1, layer III
                                        {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0}};      // MPEG 2 and 2.5
    static const int rates[4] = {44100, 48000, 32000, 0};
    const QByteArray d = readAt(f, start, 64 * 1024);
    struct Frame {
        int size = 0, rate = 0, samples = 0, kbit = 0;
        bool mpeg1 = false, mono = false;
    };
    auto frameAt = [&](qsizetype i) {
        Frame r;
        if (u8(d, i) != 0xFF || (u8(d, i + 1) & 0xE0) != 0xE0) return r;
        const int version = (u8(d, i + 1) >> 3) & 3, layer = (u8(d, i + 1) >> 1) & 3;   // 3: MPEG 1, 2: 2, 0: 2.5; 1: layer III
        const int bit = u8(d, i + 2) >> 4, sample = (u8(d, i + 2) >> 2) & 3;
        if (version == 1 || layer != 1 || sample == 3 || bit == 0 || bit == 15) return r;
        r.mpeg1 = version == 3;
        r.kbit = bitrates[r.mpeg1 ? 0 : 1][bit];
        r.rate = rates[sample] / (version == 3 ? 1 : version == 2 ? 2 : 4);
        r.samples = r.mpeg1 ? 1152 : 576;
        r.mono = (u8(d, i + 3) >> 6) == 3;
        r.size = r.samples / 8 * r.kbit * 1000 / r.rate + ((u8(d, i + 2) >> 1) & 1);
        return r;
    };
    for (qsizetype i = 0; i + 4 < d.size(); ++i) {
        const Frame a = frameAt(i);
        if (!a.size) continue;
        // A second one right after it: not just bytes that look like one.
        if (i + a.size + 4 < d.size() && !frameAt(i + a.size).size) continue;
        const qsizetype side = i + 4 + (a.mpeg1 ? (a.mono ? 17 : 32) : (a.mono ? 9 : 17));
        qint64 frames = 0;
        if (const QByteArray tag = d.mid(side, 4); (tag == "Xing" || tag == "Info") && (be32(d, side + 4) & 1)) frames = be32(d, side + 8);
        else if (d.mid(i + 36, 4) == "VBRI") frames = be32(d, i + 36 + 14);
        out.ms = frames > 0 ? frames * a.samples * 1000 / a.rate : (end - start - i) * 8 / a.kbit;   // all of one bit rate
        return;
    }
}

// ---------------------------------------------------------------- MP4 (.m4b, .m4a)

struct Box {
    QByteArray type;
    qint64 at = 0, size = 0;   // its content
};

QList<Box> boxesIn(QFile& f, qint64 from, qint64 to)
{
    QList<Box> out;
    while (from + 8 <= to && out.size() < 500) {
        const QByteArray h = readAt(f, from, 16);
        if (h.size() < 8) break;
        qint64 size = be32(h, 0), head = 8;
        if (size == 1) {
            size = qint64(be64(h, 8));
            head = 16;
        } else if (size == 0) {
            size = to - from;
        }
        if (size < head || from + size > to) break;
        out << Box{h.mid(4, 4), from + head, size - head};
        from += size;
    }
    return out;
}

Box boxNamed(const QList<Box>& all, const char* type)
{
    for (const Box& b : all)
        if (b.type == type) return b;
    return {};
}

QByteArray contentOf(QFile& f, const Box& b, qint64 most = 1024 * 1024) { return b.size > 0 && b.size <= most ? readAt(f, b.at, b.size) : QByteArray(); }

// A track's chapters: the names are the samples of a text track, each as long as its chapter.
QList<Mark> chapterTrack(QFile& f, const QList<Box>& moov)
{
    quint32 wanted = 0;
    QHash<quint32, QList<Box>> tracks;
    for (const Box& t : moov) {
        if (t.type != "trak") continue;
        const QList<Box> trak = boxesIn(f, t.at, t.at + t.size);
        const QByteArray tkhd = contentOf(f, boxNamed(trak, "tkhd"));
        tracks.insert(be32(tkhd, u8(tkhd, 0) == 1 ? 20 : 12), trak);
        const Box tref = boxNamed(trak, "tref");
        if (tref.size > 0)
            if (const QByteArray chap = contentOf(f, boxNamed(boxesIn(f, tref.at, tref.at + tref.size), "chap")); !chap.isEmpty()) wanted = be32(chap, 0);
    }
    if (!wanted || !tracks.contains(wanted)) return {};
    auto inside = [&](const QList<Box>& all, const char* type) {
        const Box b = boxNamed(all, type);
        return b.size > 0 ? boxesIn(f, b.at, b.at + b.size) : QList<Box>();
    };
    const QList<Box> mdia = inside(tracks.value(wanted), "mdia");
    const QByteArray mdhd = contentOf(f, boxNamed(mdia, "mdhd"));
    const quint32 scale = be32(mdhd, u8(mdhd, 0) == 1 ? 20 : 12);
    const QList<Box> stbl = inside(inside(mdia, "minf"), "stbl");
    const QByteArray stts = contentOf(f, boxNamed(stbl, "stts")), stsz = contentOf(f, boxNamed(stbl, "stsz")), stsc = contentOf(f, boxNamed(stbl, "stsc")),
                     stco = contentOf(f, boxNamed(stbl, "stco")), co64 = contentOf(f, boxNamed(stbl, "co64"));
    if (!scale) return {};
    const quint32 same = be32(stsz, 4), count = qMin(be32(stsz, 8), 5000u), chunks = qMin(be32(stco.isEmpty() ? co64 : stco, 4), 5000u), runs = be32(stsc, 4);
    // Where each sample is.
    QList<qint64> at;
    quint32 sample = 0;
    for (quint32 c = 0; c < chunks && sample < count; ++c) {
        quint32 perChunk = 0;
        for (quint32 r = 0; r < runs && r < 5000 && be32(stsc, 8 + 12 * qsizetype(r)) <= c + 1; ++r) perChunk = be32(stsc, 12 + 12 * qsizetype(r));
        qint64 pos = stco.isEmpty() ? qint64(be64(co64, 8 + 8 * qsizetype(c))) : qint64(be32(stco, 8 + 4 * qsizetype(c)));
        for (quint32 k = 0; k < perChunk && sample < count; ++k, ++sample) {
            at << pos;
            pos += same ? same : be32(stsz, 12 + 4 * qsizetype(sample));
        }
    }
    QList<Mark> out;
    qint64 time = 0;
    qsizetype s = 0;
    for (quint32 r = 0; r < be32(stts, 4) && s < at.size(); ++r) {
        const quint32 n = be32(stts, 8 + 8 * qsizetype(r)), each = be32(stts, 12 + 8 * qsizetype(r));
        for (quint32 k = 0; k < n && s < at.size(); ++k, ++s) {
            const QByteArray text = readAt(f, at[s], 2 + 1024);
            const QByteArray name = text.mid(2, be16(text, 0));
            Mark m;
            m.title = name.startsWith("\xFE\xFF") ? id3Text(QByteArray(1, 1) + name) : QString::fromUtf8(name).simplified();
            m.ms = time * 1000 / scale;
            out << m;
            time += each;
        }
    }
    return out;
}

void readMp4(QFile& f, Details& out)
{
    const Box moovBox = boxNamed(boxesIn(f, 0, f.size()), "moov");
    if (moovBox.size <= 0) return;
    const QList<Box> moov = boxesIn(f, moovBox.at, moovBox.at + moovBox.size);
    const QByteArray mvhd = contentOf(f, boxNamed(moov, "mvhd"));
    const bool wide = u8(mvhd, 0) == 1;
    if (const quint32 scale = be32(mvhd, wide ? 20 : 12)) out.ms = qint64(wide ? be64(mvhd, 24) : be32(mvhd, 16)) * 1000 / scale;
    const Box udta = boxNamed(moov, "udta");
    const QList<Box> user = udta.size > 0 ? boxesIn(f, udta.at, udta.at + udta.size) : QList<Box>();
    if (const Box meta = boxNamed(user, "meta"); meta.size > 4) {
        const Box ilst = boxNamed(boxesIn(f, meta.at + 4, meta.at + meta.size), "ilst");
        if (ilst.size > 0)
            for (const Box& item : boxesIn(f, ilst.at, ilst.at + ilst.size)) {
                const Box data = boxNamed(boxesIn(f, item.at, item.at + item.size), "data");
                if (data.size <= 8) continue;
                const QByteArray v = contentOf(f, data, kLargestTag).mid(8);
                if (item.type == "\xA9nam") out.title = QString::fromUtf8(v).simplified();
                else if (item.type == "\xA9" "alb") out.album = QString::fromUtf8(v).simplified();
                else if (item.type == "\xA9" "ART") out.author = QString::fromUtf8(v).simplified();
                else if (item.type == "covr" && out.cover.isEmpty()) out.cover = v;
            }
    }
    // The chapters: a list of their own, else a track of their names.
    if (const QByteArray chpl = contentOf(f, boxNamed(user, "chpl")); chpl.size() > 9) {
        qsizetype i = u8(chpl, 0) == 1 ? 9 : 5;
        for (int n = u8(chpl, i - 1); n > 0 && i + 9 <= chpl.size(); --n) {
            Mark m;
            m.ms = qint64(be64(chpl, i) / 10000);   // 100 nanoseconds each
            const int length = u8(chpl, i + 8);
            m.title = QString::fromUtf8(chpl.mid(i + 9, length)).simplified();
            i += 9 + length;
            out.chapters << m;
        }
    }
    if (out.chapters.size() < 2) out.chapters = chapterTrack(f, moov);
}

// ---------------------------------------------------------------- Ogg, FLAC, WAV

void readOgg(QFile& f, Details& out)
{
    const QByteArray head = readAt(f, 0, 4096);
    qint64 rate = 0;
    if (const qsizetype v = head.indexOf("\x01vorbis"); v >= 0) rate = le32(head, v + 12);
    else if (head.indexOf("OpusHead") >= 0) rate = 48000;
    else if (const qsizetype s = head.indexOf("Speex   "); s >= 0) rate = le32(head, s + 36);
    if (rate <= 0) return;
    // The last page says how many samples came before its end.
    const qint64 size = f.size(), from = qMax<qint64>(0, size - 128 * 1024);
    const QByteArray tail = readAt(f, from, size - from);
    if (const qsizetype page = tail.lastIndexOf("OggS"); page >= 0 && page + 14 <= tail.size()) {
        const qint64 samples = qint64(qFromLittleEndian<quint64>(tail.constData() + page + 6));
        if (samples > 0) out.ms = samples * 1000 / rate;
    }
}

void readFlac(QFile& f, Details& out)
{
    const QByteArray d = readAt(f, 0, 42);
    if (!d.startsWith("fLaC")) return;
    const quint64 v = be64(d, 18);   // 20 bits: the rate, 3 + 5: channels and depth, 36: the samples
    if (const quint64 rate = v >> 44) out.ms = qint64((v & 0xFFFFFFFFFULL) * 1000 / rate);
}

void readWav(QFile& f, Details& out)
{
    const QByteArray d = readAt(f, 0, 64 * 1024);
    if (!d.startsWith("RIFF") || d.mid(8, 4) != "WAVE") return;
    quint32 perSecond = 0;
    for (qsizetype i = 12; i + 8 <= d.size();) {
        const QByteArray id = d.mid(i, 4);
        const quint32 size = le32(d, i + 4);
        if (id == "fmt ") perSecond = le32(d, i + 8 + 8);
        if (id == "data") {
            if (perSecond) out.ms = qint64(qMin<qint64>(size, f.size() - i - 8)) * 1000 / perSecond;
            return;
        }
        i += 8 + qsizetype(size) + (size & 1);
    }
}

// A name that only numbers its part: "9551-01", "Track 03", "01 of 12".
bool onlyNumbers(const QString& name)
{
    static const QRegularExpression re(QStringLiteral("^(?:track|part|disc|cd|chapter|side)?[\\s._-]*[\\d\\s._()-]*(?:of[\\s._-]*\\d+)?$"),
                                       QRegularExpression::CaseInsensitiveOption);
    return re.match(name).hasMatch();
}

}  // namespace

Details readDetails(const QString& file)
{
    Details out;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) return out;
    const QByteArray head = f.read(12);
    // By the bytes, not by the name.
    if (head.mid(4, 4) == "ftyp") readMp4(f, out);
    else if (head.startsWith("OggS")) readOgg(f, out);
    else if (head.startsWith("fLaC")) readFlac(f, out);
    else if (head.startsWith("RIFF")) readWav(f, out);
    else readMp3(f, out);
    out.ms = qMax<qint64>(0, out.ms);
    return out;
}

QStringList audioFiles(const QString& folderOrFile)
{
    const QFileInfo fi(folderOrFile);
    if (fi.isFile()) return {fi.filePath()};
    QStringList patterns;
    for (const QString& s : LocalCatalog::audioSuffixes()) patterns << QStringLiteral("*.") + s;
    QList<SoundFile> all;
    const QDir root(folderOrFile);
    QDirIterator it(folderOrFile, patterns, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        all << SoundFile{root.relativeFilePath(path), path};
    }
    QStringList out;
    for (const SoundFile& f : audioFiles(all)) out << root.filePath(f.name);
    return out;
}

QList<SoundFile> audioFiles(const QList<SoundFile>& inFolder)
{
    static const QRegularExpression format(QStringLiteral("^(?:mp3|m4b|m4a|aac|ogg|oga|opus|spx|speex|flac|wav|audio|\\d+ ?kb(?:ps)?(?: ?mp3)?)$"),
                                           QRegularExpression::CaseInsensitiveOption);
    const QStringList suffixes = LocalCatalog::audioSuffixes();
    // The files of each format, told apart by their type and by the folders named after one.
    QHash<QString, QList<SoundFile>> byFormat;
    for (const SoundFile& f : inFolder) {
        QStringList key{QFileInfo(f.name).suffix().toLower()};
        for (const QString& folder : f.name.section(QLatin1Char('/'), 0, -2).split(QLatin1Char('/'), Qt::SkipEmptyParts))
            if (format.match(folder).hasMatch()) key << folder.toLower();
        byFormat[key.join(QLatin1Char('|'))] << f;
    }
    // The one with the most of the book (a single .m4b beside its MP3 files is the whole book too); between equals the
    // format that plays everywhere.
    QString best;
    auto rank = [&](const QString& key) { return suffixes.indexOf(key.section(QLatin1Char('|'), 0, 0)); };
    for (auto i = byFormat.cbegin(); i != byFormat.cend(); ++i) {
        if (best.isEmpty()) {
            best = i.key();
            continue;
        }
        const qsizetype n = i->size(), m = byFormat.value(best).size();
        if (n > m || (n == m && (rank(i.key()) < rank(best) || (rank(i.key()) == rank(best) && i.key() > best)))) best = i.key();
    }
    QList<SoundFile> out = byFormat.value(best);
    QCollator order;
    order.setNumericMode(true);
    order.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(out.begin(), out.end(), [&](const SoundFile& a, const SoundFile& b) {
        const int c = order.compare(a.name, b.name);
        return c != 0 ? c < 0 : a.name < b.name;
    });
    return out;
}

namespace {
Audiobook openFiles(const QString& path, const QList<SoundFile>& files, const std::atomic<bool>* stop);
}

Audiobook openAudiobook(const QString& folderOrFile, const std::atomic<bool>* stop)
{
    if (!QFileInfo::exists(folderOrFile)) {
        Audiobook gone;
        gone.path = folderOrFile;
        gone.missing = true;
        return gone;
    }
    QList<SoundFile> files;
    const QDir root(folderOrFile);
    for (const QString& f : audioFiles(folderOrFile)) files << SoundFile{f == QFileInfo(folderOrFile).filePath() ? QFileInfo(f).fileName() : root.relativeFilePath(f), f};
    return openFiles(folderOrFile, files, stop);
}

Audiobook openAudiobook(const QString& path, const QList<SoundFile>& inFolder, const std::atomic<bool>* stop)
{
    return openFiles(path, audioFiles(inFolder), stop);
}

namespace {
Audiobook openFiles(const QString& path, const QList<SoundFile>& files, const std::atomic<bool>* stop)
{
    Audiobook b;
    b.path = path;
    QHash<QString, int> albums, authors;
    for (const SoundFile& f : files) {
        if (stop && *stop) return {};
        const Details d = readDetails(f.file);
        Part p{f.file, f.name, d.title, d.ms};
        const QString name = QFileInfo(f.name).completeBaseName();
        if (p.title.isEmpty() && !onlyNumbers(name)) p.title = QString(name).replace(QLatin1Char('_'), QLatin1Char(' ')).simplified();
        const int at = int(b.parts.size());
        b.parts << p;
        if (d.chapters.size() > 1)
            for (const Mark& m : d.chapters) b.chapters << Chapter{m.title, {at, m.ms}};
        else b.chapters << Chapter{p.title, {at, 0}};
        if (b.cover.isEmpty()) b.cover = d.cover;
        if (!d.album.isEmpty()) ++albums[d.album];
        if (!d.author.isEmpty()) ++authors[d.author];
    }
    auto most = [](const QHash<QString, int>& h) {
        QString best;
        for (auto i = h.cbegin(); i != h.cend(); ++i)
            if (best.isEmpty() || i.value() > h.value(best) || (i.value() == h.value(best) && i.key() < best)) best = i.key();
        return best;
    };
    b.title = most(albums);
    b.author = most(authors);
    // Every file named after the whole book: only the numbers tell them apart.
    if (b.parts.size() > 1 && std::all_of(b.parts.cbegin(), b.parts.cend(), [&](const Part& p) { return p.title == b.parts.first().title; })) {
        for (Part& p : b.parts) p.title.clear();
        if (b.chapters.size() == b.parts.size())
            for (Chapter& c : b.chapters) c.title.clear();
    }
    // "01 - Down the Rabbit-Hole", "02 - The Pool of Tears"…: the names without the count.
    static const QRegularExpression count(QStringLiteral("^(\\d{1,4})(?:\\s*[-_.:)\\x{2013}]+\\s*|\\s+)(?=\\S)"));
    bool counted = b.parts.size() > 1 && b.chapters.size() == b.parts.size();
    for (int i = 0, before = 0; counted && i < b.parts.size(); ++i) {
        const QRegularExpressionMatch m = count.match(b.parts.at(i).title);
        const int number = m.captured(1).toInt();
        counted = m.hasMatch() && (i == 0 || number == before + 1 || number == 1);   // 1: the next CD
        before = number;
    }
    if (counted)
        for (int i = 0; i < b.parts.size(); ++i) b.chapters[i].title = b.parts[i].title.remove(count);
    return b;
}
}  // namespace

// ---------------------------------------------------------------- places

qint64 Audiobook::totalMs() const
{
    qint64 all = 0;
    for (const Part& p : parts) all += p.ms;
    return all;
}

qint64 Audiobook::timeAt(const Place& p) const
{
    qint64 t = 0;
    for (int i = 0; i < parts.size() && i < p.part; ++i) t += parts[i].ms;
    return t + (p.part < parts.size() ? qMax<qint64>(0, p.ms) : 0);
}

Place Audiobook::placeAt(qint64 ms) const
{
    if (parts.isEmpty()) return {};
    ms = qMax<qint64>(0, ms);
    for (int i = 0; i < parts.size(); ++i) {
        if (ms < parts[i].ms) return {i, ms};
        ms -= parts[i].ms;
    }
    return {int(parts.size()) - 1, parts.last().ms};
}

int Audiobook::chapterAt(const Place& p) const
{
    int at = chapters.isEmpty() ? -1 : 0;
    for (int i = 0; i < chapters.size(); ++i) {
        const Place& from = chapters[i].from;
        if (from.part > p.part || (from.part == p.part && from.ms > p.ms)) break;
        at = i;
    }
    return at;
}

qint64 Audiobook::chapterMs(int chapter) const
{
    if (chapter < 0 || chapter >= chapters.size()) return 0;
    const qint64 from = timeAt(chapters[chapter].from), to = chapter + 1 < chapters.size() ? timeAt(chapters[chapter + 1].from) : totalMs();
    return qMax<qint64>(0, to - from);
}

double Audiobook::progressAt(const Place& p) const
{
    const qint64 all = totalMs();
    return all > 0 ? qBound(0.0, double(timeAt(p)) / double(all), 1.0) : 0.0;
}

QString clock(qint64 ms)
{
    const qint64 s = qMax<qint64>(0, ms) / 1000;
    const QString seconds = QStringLiteral("%1").arg(s % 60, 2, 10, QLatin1Char('0'));
    if (s < 3600) return QStringLiteral("%1:%2").arg(s / 60).arg(seconds);
    return QStringLiteral("%1:%2:%3").arg(s / 3600).arg((s / 60) % 60, 2, 10, QLatin1Char('0')).arg(seconds);
}

}  // namespace core::audio

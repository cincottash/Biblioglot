// Covers read out of the books' own files while they are looked at (the owner's request, 2026-12-29: "i wish my gutenberg
// books had covers ... make sure it doesn't eat my C drive though"): thousands of books in folders kept on this computer
// only. Nothing is written anywhere: the covers seen last stay in memory, the others are read again when they are needed.
// Of a zip only its list of files and the one picture are read, a few hundredths of a second even on a hard disk.
#pragma once

#include <QCache>
#include <QHash>
#include <QImage>
#include <QMutex>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QThreadPool>

#include <atomic>

namespace core {

class FileCovers : public QObject {
    Q_OBJECT
public:
    explicit FileCovers(QObject* parent = nullptr, int readers = 3);   // so many at the same time
    ~FileCovers() override;

    // The cover of the book at `path`, about `height` pixels high. Null while it is being read (ready() follows) and for a
    // book without one (hasNone()). One read smaller before is given until the larger one is there.
    QImage cover(const QString& path, int height);
    bool hasNone(const QString& path) const { return m_none.contains(path); }

    // What the screen shows now, then what comes next to it, in that order: the rest that was asked for and isn't read yet
    // is left out. (Scrolled past quickly, thousands of books would otherwise be read before the ones looked at.)
    void expect(const QStringList& paths, int height);
    int waiting() const;                                  // asked for and not read yet
    void setMemory(int megabytes) { m_covers.setMaxCost(megabytes * 1024); }
    int kilobytes() const { return int(m_covers.totalCost()); }

    // Read here and now. Null: the book has none, or it can't be read.
    static QImage read(const QString& path, int height);

signals:
    void ready(const QString& path);                      // read, or found to have none
    void asked();                                         // cover() asked for one that has to be read

private:
    struct Read {
        QImage image;
        int height = 0;                                   // what was asked for
    };
    struct Wanted {
        QString path;
        int height = 0;
    };
    void start();
    void work();

    QCache<QString, Read> m_covers;                       // costs in KB
    QSet<QString> m_none;
    QHash<QString, int> m_asked;                          // path -> the height being read
    mutable QMutex m_mutex;                               // for m_wanted and m_working
    QList<Wanted> m_wanted;
    int m_working = 0;
    int m_readers;
    std::atomic<bool> m_stop = false;
    QThreadPool m_pool;
};

}  // namespace core

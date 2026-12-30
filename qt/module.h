/* The resources of a PE file: icons, and visual styles' text and images. */
#pragma once
#include <QByteArray>
#include <QString>

struct Reader {
    QByteArray data;
    bool has(qint64 at, qint64 size) const { return at >= 0 && size >= 0 && at + size <= data.size(); }
    quint32 u8(qint64 at) const { return has(at, 1) ? uchar(data[int(at)]) : 0; }
    quint32 u16(qint64 at) const { return u8(at) | u8(at + 1) << 8; }
    quint32 u32(qint64 at) const { return u16(at) | u16(at + 2) << 16; }
    qint32 s32(qint64 at) const { return qint32(u32(at)); }
    /* UTF-16 */
    QString text(qint64 at, qint64 characters) const;
};

struct Module : Reader {
    explicit Module(const QString &path);
    /* A type or a name is a number, or a string (in any case) when NAME is not empty. */
    struct Id {
        int number;
        QString name;
        Id(int n) : number(n) {}
        Id(const QString &s) : number(-1), name(s) {}
        Id(const char *s) : number(-1), name(QLatin1String(s)) {}
    };
    Reader resource(const Id &type, const Id &name) const;

private:
    qint64 base = 0, address = 0; /* the section's place in the file and in memory */
    quint32 entry(quint32 directory, const Id &id) const;
};

#include "module.h"
#include <QFile>

QString Reader::text(qint64 at, qint64 characters) const
{
    QString s;
    for (qint64 i = 0; i < characters && has(at + 2 * i, 2); i++)
        s += QChar(ushort(u16(at + 2 * i)));
    return s;
}

Module::Module(const QString &path)
{
    QFile file(path);
    if (file.open(QIODevice::ReadOnly))
        data = file.readAll();
    const qint64 pe = u32(0x3c);
    if (u16(0) != 0x5a4d || u32(pe) != 0x4550)
        return;
    const qint64 optional = pe + 24, sections = optional + u16(pe + 20);
    const quint32 resources = u32(optional + (u16(optional) == 0x20b ? 112 : 96) + 16);
    for (quint32 i = 0; i < u16(pe + 6); i++) {
        const qint64 s = sections + i * 40;
        if (resources && resources >= u32(s + 12) && resources < u32(s + 12) + qMax(u32(s + 8), u32(s + 16))) {
            base = u32(s + 20) + (resources - u32(s + 12));
            address = resources;
        }
    }
}

/* The entry ID of the directory at DIRECTORY (any entry for -1 without a name), or 0. */
quint32 Module::entry(quint32 directory, const Id &id) const
{
    const qint64 at = base + directory;
    const quint32 named = u16(at + 12), count = named + u16(at + 14);
    for (quint32 i = 0; i < count && i < 8192; i++) {
        const quint32 name = u32(at + 16 + i * 8), value = u32(at + 16 + i * 8 + 4);
        if (!id.name.isEmpty()) {
            const qint64 string = base + (name & 0x7fffffffu);
            if (name & 0x80000000u && text(string + 2, u16(string)).compare(id.name, Qt::CaseInsensitive) == 0)
                return value;
        } else if (id.number < 0 || (i >= named && name == quint32(id.number))) {
            return value;
        }
    }
    return 0;
}

Reader Module::resource(const Id &type, const Id &name) const
{
    const quint32 sub = 0x80000000u;
    Reader found;
    if (!base)
        return found;
    const quint32 types = entry(0, type), names = types & sub ? entry(types & ~sub, name) : 0;
    const quint32 leaf = names & sub ? entry(names & ~sub, -1) : 0;
    if (!leaf || leaf & sub)
        return found;
    const qint64 at = qint64(u32(base + leaf)) - address + base, size = u32(base + leaf + 4);
    if (has(at, size))
        found.data = data.mid(int(at), int(size));
    return found;
}

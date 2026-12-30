/* Icons read as resources from the disc's own modules, which stay on this
 * machine (.local/assets*). Nothing of them is in this repository. */
#include "module.h"
#include "scheme.h"
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPixmap>

namespace {

QImage iconImage(const Reader &r)
{
    const qint64 header = r.u32(0);
    const int width = int(r.u32(4)), height = int(r.u32(8)) / 2, bits = int(r.u16(14));
    if (header != 40 || width <= 0 || width > 256 || height <= 0 || height > 256 ||
        (bits != 1 && bits != 4 && bits != 8 && bits != 24 && bits != 32))
        return QImage();
    const int used = int(r.u32(32)), colors = bits <= 8 ? (used > 0 && used <= 256 ? used : 1 << bits) : 0;
    const qint64 stride = (width * bits + 31) / 32 * 4, maskStride = (width + 31) / 32 * 4;
    const qint64 pixels = header + colors * 4, mask = pixels + stride * height;
    if (!r.has(pixels, stride * height))
        return QImage();
    QImage image(width, height, QImage::Format_ARGB32);
    bool alpha = false;
    for (int y = 0; y < height; y++) {
        const qint64 row = pixels + (height - 1 - y) * stride, maskRow = mask + (height - 1 - y) * maskStride;
        for (int x = 0; x < width; x++) {
            quint32 color;
            if (bits <= 8) {
                const quint32 index = r.u8(row + x * bits / 8) >> (8 - bits - x * bits % 8) & ((1 << bits) - 1);
                color = r.u32(header + index * 4) & 0xffffff;
            } else {
                color = bits == 32 ? r.u32(row + x * 4) : r.u16(row + x * 3) | r.u8(row + x * 3 + 2) << 16;
            }
            if (bits == 32 && color >> 24)
                alpha = true;
            else if (!(r.u8(maskRow + x / 8) >> (7 - x % 8) & 1))
                color |= 0xff000000;
            image.setPixel(x, y, color);
        }
    }
    (void)alpha;
    return image;
}

} // namespace

QIcon moduleIcon(const QString &file, int id)
{
    QIcon icon;
    if (file.isEmpty())
        return icon;
    const Module module(file);
    const Reader group = module.resource(14 /* RT_GROUP_ICON */, id);
    struct Best { int bits; QImage image; };
    QHash<int, Best> best; /* by size: the deepest */
    for (quint32 i = 0; i < group.u16(4); i++) {
        const qint64 at = 6 + i * 14;
        const int bits = int(group.u16(at + 6));
        const QImage image = iconImage(module.resource(3 /* RT_ICON */, int(group.u16(at + 12))));
        if (!image.isNull() && (!best.contains(image.width()) || best[image.width()].bits < bits))
            best.insert(image.width(), { bits, image });
    }
    for (const Best &b : best)
        icon.addPixmap(QPixmap::fromImage(b.image));
    return icon;
}

QString moduleFile(const QString &name)
{
    /* Each shell's prefix names its files from the disc (SHELL-shell.json). */
    QString assets;
    const QDir prefix(Scheme::prefix());
    for (const QString &shell : prefix.entryList({ QStringLiteral("*-shell.json") }, QDir::Files)) {
        QFile file(prefix.filePath(shell));
        if (assets.isEmpty() && file.open(QIODevice::ReadOnly))
            assets = QJsonDocument::fromJson(file.readAll()).object().value(QLatin1String("assets")).toString();
    }
    for (const char *folder : { "/resources/", "/system32/" }) {
        const QString path = assets + QLatin1String(folder) + name;
        if (!assets.isEmpty() && QFile::exists(path))
            return path;
    }
    return QString();
}

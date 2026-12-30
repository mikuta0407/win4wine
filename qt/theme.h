/* A visual style (.msstyles): XP's and ReactOS's (format 3, ini text and
 * bitmaps) and Windows Vista's and 7's (format 4, binary properties and PNG
 * images). The parts are drawn by the rules of Wine's uxtheme with
 * win4wine's patches (0114 for format 4). */
#pragma once
#include "module.h"
#include <QColor>
#include <QHash>
#include <QImage>
#include <QMargins>
#include <QRect>
#include <QSharedPointer>

class QPainter;

class Theme
{
public:
    /* The style in FILE with a color and size scheme ("" for the first), or null. */
    static QSharedPointer<const Theme> open(const QString &file, const QString &color, const QString &size, int dpi);

    bool modern = false; /* format 4 */
    QString file, colorName, sizeName;

    /* Classes and properties are in lower case; parts and states are vssym32.h's numbers. */
    bool has(const char *cls, int part) const;
    QByteArray value(const char *cls, int part, int state, const char *property) const;
    int number(const char *cls, int part, int state, const char *property, int otherwise) const;
    QColor color(const char *cls, int part, int state, const char *property, const QColor &otherwise) const;
    QMargins margins(const char *cls, int part, int state, const char *property) const;
    /* One state's image, unstretched */
    QSize size(const char *cls, int part, int state = 1) const;

    void draw(QPainter *, const QRect &, const char *cls, int part, int state = 1) const;

private:
    using Properties = QHash<QByteArray, QByteArray>;
    explicit Theme(const QString &path) : module(path) {}
    bool readIni(const QString &color, const QString &size);
    bool readBinary(const QString &color, const QString &size);
    const QImage &image(const QByteArray &name) const;
    QImage stateImage(const QByteArray &name, const char *cls, int part, int state) const;
    QByteArray imageName(const char *cls, int part, int state, const QSize &room, bool glyph) const;
    QImage render(const QSize &, const char *cls, int part, int state) const;
    static QByteArray key(const QByteArray &cls, int part, int state);

    Module module;
    int dpi = 96;
    QHash<QByteArray, Properties> parts;      /* key() -> its own properties */
    QHash<QByteArray, QByteArray> bases;      /* class -> the class it takes the rest from */
    mutable QHash<QByteArray, QImage> images;
    mutable QHash<QByteArray, QImage> rendered;
};

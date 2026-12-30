#include "theme.h"
#include <QDateTime>
#include <QFileInfo>
#include <QList>
#include <QPainter>
#include <algorithm>

/* ---- Names ---- */

namespace {

/* The parts and states of format 3, which names them: in vssym32.h's order
 * from 1; "-" where a number is not used. "class: part=state,state part=..." */
const char *const names[] = {
    "button: pushbutton=normal,hot,pressed,disabled,defaulted"
    " radiobutton=uncheckednormal,uncheckedhot,uncheckedpressed,uncheckeddisabled,checkednormal,checkedhot,checkedpressed,checkeddisabled"
    " checkbox=uncheckednormal,uncheckedhot,uncheckedpressed,uncheckeddisabled,checkednormal,checkedhot,checkedpressed,checkeddisabled,"
    "mixednormal,mixedhot,mixedpressed,mixeddisabled"
    " groupbox=normal,disabled userbutton",
    "combobox:normal,hot,pressed,disabled dropdownbutton=normal,hot,pressed,disabled",
    "edit: edittext=normal,hot,selected,disabled,focused,readonly,assist caret",
    "listbox:",
    "listview: listitem=normal,hot,selected,disabled,selectednotfocus listgroup listdetail listsorteddetail emptytext",
    "scrollbar: arrowbtn=upnormal,uphot,uppressed,updisabled,downnormal,downhot,downpressed,downdisabled,"
    "leftnormal,lefthot,leftpressed,leftdisabled,rightnormal,righthot,rightpressed,rightdisabled"
    " thumbbtnhorz=normal,hot,pressed,disabled thumbbtnvert=normal,hot,pressed,disabled"
    " lowertrackhorz=normal,hot,pressed,disabled uppertrackhorz=normal,hot,pressed,disabled"
    " lowertrackvert=normal,hot,pressed,disabled uppertrackvert=normal,hot,pressed,disabled"
    " gripperhorz=normal,hot,pressed,disabled grippervert=normal,hot,pressed,disabled sizebox=rightalign,leftalign",
    "spin: up=normal,hot,pressed,disabled down=normal,hot,pressed,disabled"
    " uphorz=normal,hot,pressed,disabled downhorz=normal,hot,pressed,disabled",
    "toolbar:normal,hot,pressed,disabled,checked,hotchecked button=normal,hot,pressed,disabled,checked,hotchecked"
    " dropdownbutton=normal,hot,pressed,disabled,checked,hotchecked splitbutton=normal,hot,pressed,disabled,checked,hotchecked"
    " splitbuttondropdown=normal,hot,pressed,disabled,checked,hotchecked separator separatorvert",
    "rebar: gripper grippervert band chevron=normal,hot,pressed,disabled chevronvert=normal,hot,pressed,disabled",
    "status: pane gripperpane gripper",
    "treeview: treeitem=normal,hot,selected,disabled,selectednotfocus glyph=closed,opened branch",
    "header: headeritem=normal,hot,pressed headeritemleft=normal,hot,pressed headeritemright=normal,hot,pressed"
    " headersortarrow=sortedup,sorteddown",
    "progress: bar barvert chunk chunkvert",
    "tab: tabitem=normal,hot,selected,disabled,focused tabitemleftedge=normal,hot,selected,disabled,focused"
    " tabitemrightedge=normal,hot,selected,disabled,focused tabitembothedge=normal,hot,selected,disabled,focused"
    " toptabitem=normal,hot,selected,disabled,focused toptabitemleftedge=normal,hot,selected,disabled,focused"
    " toptabitemrightedge=normal,hot,selected,disabled,focused toptabitembothedge=normal,hot,selected,disabled,focused pane body",
    "trackbar: track trackvert thumb=normal,hot,pressed,focused,disabled thumbbottom=normal,hot,pressed,focused,disabled"
    " thumbtop=normal,hot,pressed,focused,disabled thumbvert=normal,hot,pressed,focused,disabled"
    " thumbleft=normal,hot,pressed,focused,disabled thumbright=normal,hot,pressed,focused,disabled tics ticsvert",
    "tooltip: standard=normal,link standardtitle=normal,link balloon=normal,link balloontitle=normal,link close=normal,hot,pressed",
    "window: caption=active,inactive,disabled smallcaption=active,inactive,disabled",
    "globals:", "sysmetrics:",
};

struct ClassNames {
    QList<QByteArray> states; /* the class's own */
    QHash<QByteArray, int> parts;
    QHash<int, QList<QByteArray>> partStates;
};

const QHash<QByteArray, ClassNames> &classNames()
{
    static const QHash<QByteArray, ClassNames> table = [] {
        QHash<QByteArray, ClassNames> t;
        for (const char *line : names) {
            const QByteArray all(line);
            const int colon = all.indexOf(':');
            ClassNames c;
            const QList<QByteArray> words = all.mid(colon + 1).split(' ');
            c.states = words.value(0).split(',');
            for (int i = 1; i < words.size(); i++) {
                const int equals = words[i].indexOf('=');
                c.parts.insert(equals < 0 ? words[i] : words[i].left(equals), i);
                if (equals >= 0)
                    c.partStates.insert(i, words[i].mid(equals + 1).split(','));
            }
            t.insert(all.left(colon), c);
        }
        return t;
    }();
    return table;
}

/* Format 4's property numbers, those used here */
const struct { int id; const char *name; } numbered[] = {
    { 1001, "flatmenus" }, { 1202, "scrollbarwidth" }, { 1208, "menubarwidth" }, { 1209, "menubarheight" },
    { 1601, "scrollbar" }, { 1603, "activecaption" }, { 1604, "inactivecaption" }, { 1605, "menu" }, { 1606, "window" },
    { 1607, "windowframe" }, { 1608, "menutext" }, { 1609, "windowtext" }, { 1610, "captiontext" }, { 1613, "appworkspace" },
    { 1614, "highlight" }, { 1615, "highlighttext" }, { 1616, "btnface" }, { 1617, "btnshadow" }, { 1618, "graytext" },
    { 1619, "btntext" }, { 1620, "inactivecaptiontext" }, { 1621, "btnhighlight" }, { 1622, "dkshadow3d" }, { 1623, "light3d" },
    { 1624, "infotext" }, { 1625, "infobk" }, { 1627, "hottracking" }, { 1628, "gradientactivecaption" },
    { 1629, "gradientinactivecaption" }, { 1630, "menuhilight" }, { 1631, "menubar" },
    { 204, "color" }, { 2201, "transparent" }, { 2203, "borderonly" }, { 2206, "glyphtransparent" }, { 2207, "glyphonly" },
    { 2401, "imagecount" }, { 2403, "bordersize" }, { 2411, "progresschunksize" }, { 2412, "progressspacesize" },
    { 2419, "truesizestretchmark" }, { 2420, "mindpi1" }, { 2421, "mindpi2" }, { 2422, "mindpi3" }, { 2423, "mindpi4" },
    { 2424, "mindpi5" }, { 3001, "imagefile" }, { 3002, "imagefile1" }, { 3003, "imagefile2" }, { 3004, "imagefile3" },
    { 3005, "imagefile4" }, { 3006, "imagefile5" }, { 3008, "glyphimagefile" }, { 3404, "minsize1" }, { 3405, "minsize2" },
    { 3406, "minsize3" }, { 3407, "minsize4" }, { 3408, "minsize5" }, { 3601, "sizingmargins" }, { 3602, "contentmargins" },
    { 3801, "bordercolor" }, { 3802, "fillcolor" }, { 3803, "textcolor" }, { 3809, "transparentcolor" },
    { 3820, "glyphtransparentcolor" }, { 4001, "bgtype" }, { 4004, "sizingtype" }, { 4005, "halign" }, { 4007, "valign" },
    { 4011, "imagelayout" }, { 4012, "glyphtype" }, { 4013, "imageselecttype" },
};

/* Enumerations, as numbers in both formats */
const struct { const char *property, *values; } enumerations[] = {
    { "bgtype", "imagefile,borderfill,none" },   { "sizingtype", "truesize,stretch,tile" },
    { "halign", "left,center,right" },           { "valign", "top,center,bottom" },
    { "imagelayout", "vertical,horizontal" },    { "glyphtype", "none,imageglyph,fontglyph" },
    { "imageselecttype", "none,size,dpi" },
};
enum { ImageFile, BorderFill, NoBackground };
enum { TrueSize, Stretch, Tile };
enum { SelectNone, SelectSize, SelectDpi };

QList<int> numbersIn(const QByteArray &text)
{
    QList<int> found;
    int at = 0;
    while (at < text.size()) {
        int end = at;
        if (text[end] == '-')
            end++;
        while (end < text.size() && text[end] >= '0' && text[end] <= '9')
            end++;
        bool ok = false;
        const int n = text.mid(at, end - at).toInt(&ok);
        if (ok)
            found << n;
        at = ok ? end : at + 1;
    }
    return found;
}

QStringList strings(const Reader &r)
{
    QStringList list;
    const QString all = r.text(0, r.data.size() / 2);
    int at = 0;
    while (at < all.size() && all[at] != QChar(0)) {
        int end = all.indexOf(QChar(0), at);
        if (end < 0)
            end = int(all.size());
        list << all.mid(at, end - at);
        at = end + 1;
    }
    return list;
}

/* An RT_BITMAP. With an alpha channel in use, or magenta for "nothing". */
QImage bitmap(const Reader &r)
{
    const int header = int(r.u32(0)), width = r.s32(4), tall = r.s32(8), height = qAbs(tall), bits = int(r.u16(14));
    if (header < 40 || width <= 0 || width > 8192 || height <= 0 || height > 8192 || r.u32(16) == 1 || r.u32(16) == 2 ||
        (bits != 1 && bits != 4 && bits != 8 && bits != 24 && bits != 32))
        return QImage();
    const int used = int(r.u32(32)), colors = bits <= 8 ? (used > 0 && used <= 256 ? used : 1 << bits) : 0;
    const qint64 stride = (qint64(width) * bits + 31) / 32 * 4;
    const qint64 pixels = header + colors * 4 + (r.u32(16) == 3 && header == 40 ? 12 : 0);
    if (!r.has(pixels, stride * height))
        return QImage();
    QImage image(width, height, QImage::Format_ARGB32);
    bool alpha = false;
    for (int y = 0; y < height; y++) {
        const qint64 row = pixels + (tall > 0 ? height - 1 - y : y) * stride;
        QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < width; x++) {
            if (bits <= 8) {
                const quint32 index = r.u8(row + x * bits / 8) >> (8 - bits - x * bits % 8) & ((1 << bits) - 1);
                line[x] = r.u32(header + index * 4) & 0xffffff;
            } else {
                line[x] = bits == 32 ? r.u32(row + x * 4) : r.u16(row + x * 3) | r.u8(row + x * 3 + 2) << 16;
            }
            alpha = alpha || line[x] >> 24;
        }
    }
    if (!alpha)
        for (int y = 0; y < height; y++) {
            QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = 0; x < width; x++)
                line[x] |= 0xff000000;
        }
    image.setText(QStringLiteral("alpha"), alpha ? QStringLiteral("1") : QString());
    return image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

} // namespace

/* ---- Reading ---- */

QByteArray Theme::key(const QByteArray &cls, int part, int state)
{
    return cls + '|' + QByteArray::number(part) + '|' + QByteArray::number(state);
}

QSharedPointer<const Theme> Theme::open(const QString &file, const QString &color, const QString &size, int dpi)
{
    /* Settings are read again at every change of the registry: keep the last theme. */
    static QSharedPointer<const Theme> last;
    static QString lastName;
    const QString name = file + QLatin1Char('|') + color + QLatin1Char('|') + size + QLatin1Char('|') + QString::number(dpi) +
                         QLatin1Char('|') + QString::number(QFileInfo(file).lastModified().toMSecsSinceEpoch());
    if (file.isEmpty() || (last && name == lastName))
        return file.isEmpty() ? QSharedPointer<const Theme>() : last;
    QSharedPointer<Theme> theme(new Theme(file));
    theme->file = file;
    theme->dpi = dpi;
    const int version = int(theme->module.resource("PACKTHEM_VERSION", 1).u16(0));
    if (version == 4 ? !theme->readBinary(color, size) : version != 3 || !theme->readIni(color, size))
        return QSharedPointer<const Theme>();
    theme->modern = version == 4;
    last = theme;
    lastName = name;
    return theme;
}

bool Theme::readIni(const QString &color, const QString &size)
{
    const QStringList colors = strings(module.resource("COLORNAMES", 1)), sizes = strings(module.resource("SIZENAMES", 1));
    const QStringList files = strings(module.resource("FILERESNAMES", 1));
    auto find = [](const QStringList &list, const QString &name) {
        for (int i = 0; i < list.size(); i++)
            if (!list[i].compare(name, Qt::CaseInsensitive))
                return i;
        return 0;
    };
    const int colorAt = find(colors, color), sizeAt = find(sizes, size);
    colorName = colors.value(colorAt);
    sizeName = sizes.value(sizeAt);
    const Reader r = module.resource("TEXTFILE", files.value(int(sizes.size()) * colorAt + sizeAt));
    const QStringList lines = r.text(0, r.data.size() / 2).split(QLatin1Char('\n'));
    Properties *section = nullptr;
    for (const QString &whole : lines) {
        const int comment = int(whole.indexOf(QLatin1Char(';')));
        const QByteArray line = (comment < 0 ? whole : whole.left(comment)).trimmed().toLower().toUtf8();
        if (line.startsWith('[')) {
            /* [application::class.part(state)] */
            QByteArray name = line.mid(1, line.lastIndexOf(']') - 1), state;
            const int open = int(name.indexOf('('));
            if (open >= 0) {
                state = name.mid(open + 1, name.indexOf(')') - open - 1).trimmed();
                name = name.left(open);
            }
            const int dot = int(name.indexOf('.'));
            const QByteArray cls = (dot < 0 ? name : name.left(dot)).trimmed(), part = dot < 0 ? QByteArray() : name.mid(dot + 1).trimmed();
            section = nullptr;
            const int application = int(cls.indexOf("::"));
            const ClassNames known = classNames().value(application < 0 ? cls : cls.mid(application + 2));
            const int partId = part.isEmpty() ? 0 : known.parts.value(part, -1);
            int stateId = 0;
            if (!state.isEmpty())
                stateId = int((partId > 0 ? known.partStates.value(partId) : known.states).indexOf(state)) + 1;
            if (partId < 0 || (!state.isEmpty() && !stateId))
                continue;
            section = &parts[key(cls, partId, stateId)];
            continue;
        }
        const int equals = int(line.indexOf('='));
        if (!section || equals < 0)
            continue;
        const QByteArray property = line.left(equals).trimmed();
        QByteArray value = line.mid(equals + 1).trimmed();
        for (const auto &e : enumerations)
            if (property == e.property)
                value = QByteArray::number(int(QByteArray(e.values).split(',').indexOf(value)));
        section->insert(property, value);
    }
    return !parts.isEmpty();
}

/* VMAP names the variants, CMAP the classes; a VARIANT is a list of records:
 * property, type, class, part, state, resource, 0, size, and the value
 * padded to 8 bytes (none when it is a resource). */
bool Theme::readBinary(const QString &color, const QString &size)
{
    enum { TypeString = 201, TypeColor = 204, TypeFile = 206 };
    const Reader variants = module.resource("VMAP", "VMAP"), classes = module.resource("CMAP", "CMAP");
    QString variant;
    for (qint64 at = 0; variants.has(at, 4);) {
        QString name[3];
        for (QString &s : name) {
            const quint32 count = variants.u32(at);
            if (!count || !variants.has(at + 4, qint64(count) * 2))
                break;
            s = variants.text(at + 4, count);
            s = s.left(s.indexOf(QChar(0)) < 0 ? s.size() : s.indexOf(QChar(0)));
            at = (at + 4 + qint64(count) * 2 + 3) & ~qint64(3);
        }
        if (name[2].isEmpty())
            break;
        const bool wanted = !name[2].compare(color, Qt::CaseInsensitive) && !name[1].compare(size, Qt::CaseInsensitive);
        if (variant.isEmpty() || wanted) {
            variant = name[0];
            sizeName = name[1];
            colorName = name[2];
        }
        if (wanted)
            break;
    }
    QList<QByteArray> known;
    for (const QString &s : classes.text(0, classes.data.size() / 2).split(QChar(0)))
        if (!s.isEmpty())
            known << s.toLower().toUtf8();
    const Reader r = module.resource("VARIANT", variant);
    for (qint64 at = 0; r.has(at, 32);) {
        const int id = r.s32(at), type = r.s32(at + 4), cls = r.s32(at + 8), part = r.s32(at + 12), state = r.s32(at + 16),
                  resource = r.s32(at + 20), length = r.s32(at + 28);
        const qint64 data = at + 32;
        at = data + (resource || length < 0 ? 0 : (qint64(length) + 7) & ~qint64(7));
        const char *property = nullptr;
        for (const auto &n : numbered)
            if (n.id == id)
                property = n.name;
        if (!property || cls < 0 || cls >= known.size())
            continue;
        QByteArray value;
        if (resource) {
            if (type != TypeFile)
                continue;
            value = QByteArray::number(resource);
        } else if (type == TypeColor) {
            value = QByteArray::number(r.u8(data)) + ' ' + QByteArray::number(r.u8(data + 1)) + ' ' + QByteArray::number(r.u8(data + 2));
        } else if (type != TypeString) {
            for (int i = 0; i + 4 <= qMin(length, 64); i += 4)
                value += (i ? " " : "") + QByteArray::number(r.s32(data + i));
        }
        parts[key(known[cls], part, state)].insert(property, value);
    }
    /* The base class of each class, counted from globals */
    const Reader b = module.resource("BCMAP", "BCMAP");
    const int first = int(known.indexOf("globals"));
    for (int i = 0; first >= 0 && i < int(b.u32(0)) && first + i < known.size(); i++) {
        const int base = b.s32(4 + 4 * i);
        if (base >= 0 && base != i && first + base < known.size())
            bases.insert(known[first + i], known[first + base]);
    }
    return !parts.isEmpty();
}

/* ---- Properties ---- */

QByteArray Theme::value(const char *cls, int part, int state, const char *property) const
{
    QByteArray name(cls);
    for (int depth = 0; depth < 6 && !name.isEmpty(); depth++) {
        for (const auto &at : { qMakePair(part, state), qMakePair(part, 0), qMakePair(0, 0) }) {
            const auto found = parts.constFind(key(name, at.first, at.second));
            if (found == parts.constEnd())
                continue;
            const auto v = found->constFind(property);
            if (v != found->constEnd())
                return *v;
        }
        /* An application's class takes the rest from the class of the same name, every class from globals */
        const int application = int(name.indexOf("::"));
        name = bases.contains(name) ? bases.value(name) : application >= 0 ? name.mid(application + 2)
               : name == "globals" ? QByteArray() : QByteArray("globals");
    }
    return QByteArray();
}

bool Theme::has(const char *cls, int part) const
{
    return parts.contains(key(cls, part, 0));
}

int Theme::number(const char *cls, int part, int state, const char *property, int otherwise) const
{
    const QByteArray v = value(cls, part, state, property);
    if (v.startsWith("true"))
        return 1;
    if (v.startsWith("false"))
        return 0;
    const QList<int> n = numbersIn(v);
    return n.isEmpty() ? otherwise : n[0];
}

QColor Theme::color(const char *cls, int part, int state, const char *property, const QColor &otherwise) const
{
    const QList<int> n = numbersIn(value(cls, part, state, property));
    return n.size() < 3 ? otherwise : QColor(n[0] & 255, n[1] & 255, n[2] & 255);
}

QMargins Theme::margins(const char *cls, int part, int state, const char *property) const
{
    /* left, right, top, bottom */
    const QList<int> n = numbersIn(value(cls, part, state, property));
    if (n.size() < 4)
        return QMargins();
    auto sane = [](int length) { return qBound(0, length, 4096); };
    return QMargins(sane(n[0]), sane(n[2]), sane(n[1]), sane(n[3]));
}

/* ---- Images ---- */

const QImage &Theme::image(const QByteArray &name) const
{
    auto found = images.find(name);
    if (found == images.end()) {
        QImage image;
        if (modern) {
            /* The colors have the alpha multiplied in already. */
            image = QImage::fromData(module.resource("IMAGE", name.toInt()).data, "PNG").convertToFormat(QImage::Format_ARGB32);
            if (!image.isNull())
                image = QImage(image.constBits(), image.width(), image.height(), image.bytesPerLine(),
                               QImage::Format_ARGB32_Premultiplied).copy();
            image.setText(QStringLiteral("alpha"), QStringLiteral("1"));
        } else {
            QByteArray resource = name;
            for (char &c : resource)
                if (c == '\\' || c == '/' || c == '.' || c == ' ')
                    c = '_';
            image = bitmap(module.resource(2 /* RT_BITMAP */, QString::fromUtf8(resource)));
        }
        found = images.insert(name, image);
    }
    return *found;
}

QByteArray Theme::imageName(const char *cls, int part, int state, const QSize &room, bool glyph) const
{
    /* With a glyph, the numbered files are the glyph's. */
    const bool glyphs = number(cls, part, state, "glyphtype", 0) == 1;
    if (glyph) {
        const QByteArray own = value(cls, part, state, "glyphimagefile");
        if (!own.isEmpty())
            return own;
    }
    const int select = number(cls, part, state, "imageselecttype", SelectNone);
    if (select > SelectNone && glyph == glyphs) {
        for (int i = 5; i >= 1; i--) {
            const QByteArray n = QByteArray::number(i), file = value(cls, part, state, "imagefile" + n);
            if (file.isEmpty())
                continue;
            if (i == 1)
                return file;
            if (select == SelectDpi) {
                if (number(cls, part, state, "mindpi" + n, 100000) <= dpi)
                    return file;
            } else {
                const QList<int> least = numbersIn(value(cls, part, state, "minsize" + n));
                if (least.size() > 1 && least[0] <= room.width() && least[1] <= room.height())
                    return file;
            }
        }
    }
    if (glyph)
        return QByteArray();
    const QByteArray file = value(cls, part, state, "imagefile");
    return !file.isEmpty() ? file : value(cls, part, state, "stockimagefile");
}

QImage Theme::stateImage(const QByteArray &name, const char *cls, int part, int state) const
{
    const QImage &all = image(name);
    if (all.isNull())
        return all;
    const int count = qMax(1, number(cls, part, state, "imagecount", 1)), at = state >= 1 && state <= count ? state - 1 : 0;
    if (number(cls, part, state, "imagelayout", 1) == 0)
        return all.copy(0, all.height() / count * at, all.width(), all.height() / count);
    return all.copy(all.width() / count * at, 0, all.width() / count, all.height());
}

QSize Theme::size(const char *cls, int part, int state) const
{
    QByteArray name = imageName(cls, part, state, QSize(1, 1), false);
    if (name.isEmpty())
        name = imageName(cls, part, state, QSize(1, 1), true);
    return name.isEmpty() ? QSize() : stateImage(name, cls, part, state).size();
}

namespace {

/* The rectangle FROM of SOURCE over TO: the nearest pixels, or tiles when there is room for one */
void copyPixels(QImage &target, const QRect &to, const QImage &source, const QRect &from, bool tile)
{
    if (from.isEmpty() || to.isEmpty())
        return;
    for (int y = 0; y < to.height(); y++) {
        const int sy = from.top() + (tile && to.height() >= from.height() ? y % from.height()
                                     : (2 * y + 1) * from.height() / (2 * to.height()));
        const QRgb *in = reinterpret_cast<const QRgb *>(source.constScanLine(sy));
        QRgb *out = reinterpret_cast<QRgb *>(target.scanLine(to.top() + y));
        for (int x = 0; x < to.width(); x++)
            out[to.left() + x] = in[from.left() + (tile && to.width() >= from.width() ? x % from.width()
                                                   : (2 * x + 1) * from.width() / (2 * to.width()))];
    }
}

void clearColor(QImage &image, QRgb color)
{
    for (int y = 0; y < image.height(); y++) {
        QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < image.width(); x++)
            if ((line[x] & 0xffffff) == (color & 0xffffff))
                line[x] = 0;
    }
}

} // namespace

QImage Theme::render(const QSize &size, const char *cls, int part, int state) const
{
    QImage out(size, QImage::Format_ARGB32_Premultiplied);
    out.fill(0);
    const int type = number(cls, part, state, "bgtype", value(cls, part, state, "imagefile").isEmpty() ? int(NoBackground) : int(ImageFile));
    auto cleared = [&](QImage image, const QByteArray &name, const char *flag, const char *color) {
        if (!this->image(name).text(QStringLiteral("alpha")).isEmpty())
            return image;
        const QColor magenta(255, 0, 255);
        clearColor(image, (number(cls, part, state, flag, 0) ? this->color(cls, part, state, color, magenta) : magenta).rgb());
        return image;
    };
    /* An image in its own size (smaller when there is no room), at the part's alignment */
    auto place = [&](const QImage &image, int stretchMark) {
        QSize s = image.size();
        if (stretchMark > 0 && qMin(size.width() * 100 / s.width(), size.height() * 100 / s.height()) >= 100 + stretchMark)
            s = s.scaled(size, Qt::KeepAspectRatio);
        if (s.width() > size.width() || s.height() > size.height())
            s = s.scaled(size, Qt::KeepAspectRatio);
        if (s.isEmpty())
            return;
        const int h = number(cls, part, state, "halign", 1), v = number(cls, part, state, "valign", 1);
        const QPoint at(h == 0 ? 0 : h == 2 ? size.width() - s.width() : (size.width() - s.width()) / 2,
                        v == 0 ? 0 : v == 2 ? size.height() - s.height() : (size.height() - s.height()) / 2);
        QImage scaled(s, QImage::Format_ARGB32_Premultiplied);
        copyPixels(scaled, scaled.rect(), image, image.rect(), false);
        QPainter p(&out);
        p.drawImage(at, scaled);
    };

    if (type == BorderFill) {
        const int border = number(cls, part, state, "bordersize", 1);
        out.fill(color(cls, part, state, "fillcolor", Qt::white));
        const QRgb line = color(cls, part, state, "bordercolor", Qt::black).rgb();
        for (int y = 0; y < size.height(); y++)
            for (int x = 0; x < size.width(); x++)
                if (qMin(qMin(x, size.width() - 1 - x), qMin(y, size.height() - 1 - y)) < border)
                    out.setPixel(x, y, line);
    } else if (type == ImageFile && !number(cls, part, state, "glyphonly", 0)) {
        const QByteArray name = imageName(cls, part, state, size, false);
        QImage source = name.isEmpty() ? QImage() : stateImage(name, cls, part, state);
        if (!source.isNull()) {
            source = cleared(source, name, "transparent", "transparentcolor");
            const int sizing = number(cls, part, state, "sizingtype", Stretch);
            if (sizing == TrueSize) {
                place(source, number(cls, part, state, "truesizestretchmark", 0));
            } else {
                QMargins from = margins(cls, part, state, "sizingmargins"), to = from;
                auto fit = [](int &a, int &b, int room) {
                    if (a + b > room) {
                        const int sum = a + b;
                        a = a * room / sum;
                        b = room - a;
                    }
                };
                int l = from.left(), t = from.top(), r = from.right(), b = from.bottom();
                fit(l, r, source.width());
                fit(t, b, source.height());
                from = QMargins(l, t, r, b);
                fit(l, r, size.width());
                fit(t, b, size.height());
                to = QMargins(l, t, r, b);
                const int sx[] = { 0, from.left(), source.width() - from.right(), source.width() };
                const int sy[] = { 0, from.top(), source.height() - from.bottom(), source.height() };
                const int dx[] = { 0, to.left(), size.width() - to.right(), size.width() };
                const int dy[] = { 0, to.top(), size.height() - to.bottom(), size.height() };
                for (int j = 0; j < 3; j++)
                    for (int i = 0; i < 3; i++)
                        if (i != 1 || j != 1 || !number(cls, part, state, "borderonly", 0))
                            copyPixels(out, QRect(QPoint(dx[i], dy[j]), QPoint(dx[i + 1] - 1, dy[j + 1] - 1)), source,
                                       QRect(QPoint(sx[i], sy[j]), QPoint(sx[i + 1] - 1, sy[j + 1] - 1)),
                                       sizing == Tile);
            }
        }
    }
    if (type != NoBackground && number(cls, part, state, "glyphtype", 0) == 1) {
        const QByteArray name = imageName(cls, part, state, size, true);
        const QImage glyph = name.isEmpty() ? QImage() : stateImage(name, cls, part, state);
        if (!glyph.isNull())
            place(cleared(glyph, name, "glyphtransparent", "glyphtransparentcolor"), 0);
    }
    return out;
}

void Theme::draw(QPainter *p, const QRect &r, const char *cls, int part, int state) const
{
    if (r.width() <= 0 || r.height() <= 0)
        return;
    /* Tall and wide areas repeat; what they look like depends on the size only. */
    const QByteArray id = key(cls, part, state) + '|' + QByteArray::number(r.width()) + 'x' + QByteArray::number(r.height());
    auto found = rendered.find(id);
    if (found == rendered.end()) {
        if (rendered.size() > 600)
            rendered.clear();
        found = rendered.insert(id, render(r.size(), cls, part, state));
    }
    p->drawImage(r.topLeft(), *found);
}

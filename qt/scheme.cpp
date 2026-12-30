/* Reads the classic look's settings from the prefix's registry (user.reg):
 * the colors, sizes and fonts that Display Properties' Appearance tab sets. */
#include "scheme.h"
#include "theme.h"
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHash>
#include <QRawFont>
#include <QScreen>

namespace {

using Values = QHash<QByteArray, QByteArray>;

/* The values of the wanted keys, as "key\name" in lower case. Strings are
 * unquoted, the rest stays as in the file ("dword:...", "hex:..."). */
Values readHive(const QString &path)
{
    static const QList<QByteArray> wanted = {
        "control panel\\\\colors", "control panel\\\\desktop", "control panel\\\\desktop\\\\windowmetrics",
        "control panel\\\\mouse", "software\\\\microsoft\\\\windows\\\\currentversion\\\\thememanager",
    };
    Values values;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return values;
    QByteArray key, pending;
    bool inside = false;
    while (!file.atEnd()) {
        QByteArray line = file.readLine().trimmed();
        if (line.startsWith('[')) {
            key = line.mid(1, line.lastIndexOf(']') - 1).toLower();
            inside = wanted.contains(key);
            key = key.mid(key.lastIndexOf('\\') + 1) + '\\';
            pending.clear();
            continue;
        }
        if (!inside)
            continue;
        if (line.endsWith('\\')) {
            pending += line.left(line.size() - 1);
            continue;
        }
        line = pending + line;
        pending.clear();
        const int split = line.indexOf("\"=");
        if (!line.startsWith('"') || split < 0)
            continue;
        QByteArray value = line.mid(split + 2);
        if (value.startsWith("str(") && value.contains('"'))
            value = value.mid(value.indexOf('"')); /* REG_EXPAND_SZ: str(2):"..." */
        if (value.startsWith('"'))
            value = value.mid(1, value.size() - 2);
        values.insert(key + line.mid(1, split - 1).toLower(), value);
    }
    return values;
}

int number(const Values &values, const char *name, int otherwise)
{
    const QByteArray value = values.value(name);
    bool ok = false;
    const int n = value.startsWith("dword:") ? int(value.mid(6).toUInt(&ok, 16)) : value.toInt(&ok);
    return ok ? n : otherwise;
}

/* WindowMetrics: negative numbers are twips, positive ones pixels. */
int metric(const Values &values, const char *name, int dpi, int otherwise)
{
    const int n = number(values, name, otherwise);
    return n < 0 ? (-n * dpi + 720) / 1440 : n;
}

QByteArray bytes(const Values &values, const char *name)
{
    const QByteArray value = values.value(name);
    return value.startsWith("hex") ? QByteArray::fromHex(value.mid(value.indexOf(':') + 1).replace(',', "")) : QByteArray();
}

/* Windows' standard smoothing leaves the sizes alone that the font asks it to ("gasp"). */
bool wantsSmoothing(const QFont &font, int pixels)
{
    const Reader r { QRawFont::fromFont(font).fontTable("gasp") };
    auto word = [&r](int at) { return r.u8(at) << 8 | r.u8(at + 1); };
    for (quint32 i = 0; i < word(2); i++)
        if (quint32(pixels) <= word(4 + 4 * int(i)))
            return word(6 + 4 * int(i)) & 2;
    return true;
}

/* The em size of FONT whose line is no higher than CELL pixels: what a positive
 * LOGFONT height is. A bitmap font has only a few sizes. */
int emOfCell(QFont font, int cell)
{
    for (int em = cell; em > 1; em--) {
        font.setPixelSize(em);
        if (QFontMetrics(font).height() <= cell)
            return em;
    }
    return cell;
}

/* A LOGFONTW; without one, Tahoma 8. Drawn as GDI draws it: hinted, on whole
 * pixels, without kerning, and smoothed only when the shell's fonts are. */
QFont logFont(const QByteArray &data, int dpi, int smoothing)
{
    int height = -(11 * dpi + 48) / 96, weight = 400;
    bool italic = false, underline = false, strikeOut = false;
    QString face = QStringLiteral("Tahoma");
    if (data.size() >= 92) {
        auto dword = [&data](int at) {
            quint32 n = 0;
            for (int i = 3; i >= 0; i--)
                n = n << 8 | uchar(data[at + i]);
            return qint32(n);
        };
        height = dword(0);
        weight = dword(16);
        italic = data[20];
        underline = data[21];
        strikeOut = data[22];
        QString name;
        for (int at = 28; at + 1 < 92; at += 2) {
            const ushort c = uchar(data[at]) | uchar(data[at + 1]) << 8;
            if (!c)
                break;
            name += QChar(c);
        }
        if (!name.isEmpty() && !name.startsWith(QLatin1String("MS Shell Dlg")))
            face = name;
    }
    QFont font(face);
    /* In points: applications that make a font of another size from this one read its point size. */
    qreal logical = 96;
    if (const QScreen *screen = QGuiApplication::primaryScreen())
        logical = screen->logicalDotsPerInchY();
    font.setBold(weight >= 600);
    if (height > 0)
        height = emOfCell(font, height);
    font.setPointSizeF(qMax(1, qAbs(height)) * 72 / logical);
    font.setItalic(italic);
    font.setUnderline(underline);
    font.setStrikeOut(strikeOut);
    font.setKerning(false);
    font.setHintingPreference(QFont::PreferFullHinting);
    if (smoothing == 1 && !wantsSmoothing(font, qAbs(height)))
        smoothing = 0;
    font.setStyleStrategy(smoothing == 0 ? QFont::NoAntialias
                          : smoothing == 1 ? QFont::StyleStrategy(QFont::PreferAntialias | QFont::NoSubpixelAntialias)
                                           : QFont::PreferAntialias);
    return font;
}

/* The Linux path of C:\\..., in any case, or nothing. */
QString unixPath(QString path)
{
    path.replace(QLatin1String("\\\\"), QLatin1String("/")).replace(QLatin1Char('\\'), QLatin1Char('/'));
    for (const char *variable : { "%systemroot%", "%windir%" })
        path.replace(QLatin1String(variable), QLatin1String("c:/windows"), Qt::CaseInsensitive);
    if (path.size() < 3 || path[1] != QLatin1Char(':'))
        return QString();
    QString at = Scheme::prefix() + QStringLiteral("/dosdevices/") + path.left(2).toLower();
    for (const QString &name : path.mid(3).split(QLatin1Char('/'))) {
        if (name.isEmpty())
            continue;
        QString next = at + QLatin1Char('/') + name;
        if (!QFileInfo::exists(next)) {
            next.clear();
            for (const QString &entry : QDir(at).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot))
                if (!entry.compare(name, Qt::CaseInsensitive))
                    next = at + QLatin1Char('/') + entry;
            if (next.isEmpty())
                return QString();
        }
        at = next;
    }
    return at;
}

/* The display of Windows 2.11 and 1.0 shows its eight colours like this (Wine: dlls/winex11.drv/bitblt.c) */
QColor displayed(const QColor &color)
{
    static const QByteArray version = qgetenv("WIN4WINE_SHELL_VERSION");
    const QRgb rgb = color.rgb() & 0xffffff;
    if ((version != "win211" && version != "win101") || !rgb || rgb == 0xffffff || ((rgb ^ rgb >> 1) & 0x7f7f7f))
        return color;
    return QColor(rgb | 0x555555);
}

} // namespace

QString Scheme::prefix()
{
    return qEnvironmentVariable("WINEPREFIX");
}

QString Scheme::hive()
{
    return prefix().isEmpty() ? QString() : prefix() + QStringLiteral("/user.reg");
}

Scheme Scheme::load()
{
    const Values values = readHive(hive());
    Scheme s;
    /* Without a registry: the Windows Standard scheme. */
    auto color = [&values](const char *name, QRgb otherwise) {
        const QList<QByteArray> parts = values.value(QByteArray("colors\\") + name).simplified().split(' ');
        return displayed(parts.size() == 3 ? QColor(parts[0].toInt(), parts[1].toInt(), parts[2].toInt()) : QColor(otherwise));
    };
    s.face = color("buttonface", 0xd4d0c8);
    s.light = color("buttonlight", 0xd4d0c8);
    s.hilight = color("buttonhilight", 0xffffff);
    s.shadow = color("buttonshadow", 0x808080);
    s.dkShadow = color("buttondkshadow", 0x404040);
    s.buttonText = color("buttontext", 0x000000);
    s.grayText = color("graytext", 0x808080);
    s.window = color("window", 0xffffff);
    s.windowText = color("windowtext", 0x000000);
    s.windowFrame = color("windowframe", 0x000000);
    s.highlight = color("hilight", 0x0a246a);
    s.highlightText = color("hilighttext", 0xffffff);
    s.menu = color("menu", 0xd4d0c8);
    s.menuText = color("menutext", 0x000000);
    s.scrollBar = color("scrollbar", 0xd4d0c8);
    s.info = color("infowindow", 0xffffe1);
    s.infoText = color("infotext", 0x000000);
    s.appWorkspace = color("appworkspace", 0x808080);
    s.hotTrack = color("hottrackingcolor", 0x0000ff);
    s.activeTitle = color("activetitle", 0x0a246a);
    s.activeTitle2 = color("gradientactivetitle", 0xa6caf0);
    s.titleText = color("titletext", 0xffffff);
    s.inactiveTitle = color("inactivetitle", 0x808080);
    s.inactiveTitle2 = color("gradientinactivetitle", 0xc0c0c0);
    s.inactiveTitleText = color("inactivetitletext", 0xd4d0c8);

    s.menuBar = color("menubar", s.menu.rgb() & 0xffffff);
    s.menuHilight = color("menuhilight", s.highlight.rgb() & 0xffffff);

    s.dpi = qBound(48, number(values, "desktop\\logpixels", 96), 480);
    s.scroll = qMax(8, metric(values, "windowmetrics\\scrollwidth", s.dpi, -240));
    s.menuHeight = qMax(8, metric(values, "windowmetrics\\menuheight", s.dpi, -270));
    s.menuDelay = number(values, "desktop\\menushowdelay", 400);
    s.wheelLines = number(values, "desktop\\wheelscrolllines", 3);
    s.doubleClick = number(values, "mouse\\doubleclickspeed", 500);
    s.caretBlink = number(values, "desktop\\cursorblinkrate", 530);
    const QByteArray mask = bytes(values, "desktop\\userpreferencesmask");
    s.flatMenus = mask.size() > 2 && uchar(mask[2]) & 0x02;
    s.underlines = mask.isEmpty() || uchar(mask[0]) & 0x20;

    const int smoothing = !number(values, "desktop\\fontsmoothing", 0) ? 0
                          : number(values, "desktop\\fontsmoothingtype", 1) == 2 ? 2 : 1;
    s.message = logFont(bytes(values, "windowmetrics\\messagefont"), s.dpi, smoothing);
    s.menuFont = logFont(bytes(values, "windowmetrics\\menufont"), s.dpi, smoothing);
    s.status = logFont(bytes(values, "windowmetrics\\statusfont"), s.dpi, smoothing);
    s.caption = logFont(bytes(values, "windowmetrics\\captionfont"), s.dpi, smoothing);

    /* WIN4WINE_QT_THEME=FILE.msstyles[;COLOR[;SIZE]]: a theme for any desktop, with its own colors
     * and fonts; "classic" for none. Otherwise the one the shell uses. */
    const QStringList chosen = qEnvironmentVariable("WIN4WINE_QT_THEME").split(QLatin1Char(';'));
    if (!chosen[0].isEmpty()) {
        s.theme = Theme::open(chosen[0], chosen.value(1), chosen.value(2), s.dpi);
        if (s.theme)
            s.takeTheme(smoothing ? smoothing : 2);
    } else if (values.value("thememanager\\themeactive") == "1") {
        s.theme = Theme::open(unixPath(QString::fromUtf8(values.value("thememanager\\dllname"))),
                              QString::fromUtf8(values.value("thememanager\\colorname")),
                              QString::fromUtf8(values.value("thememanager\\sizename")), s.dpi);
    }
    return s;
}

/* What Windows' settings take over from a theme when it is chosen */
void Scheme::takeTheme(int smoothing)
{
    const struct { QColor Scheme::*to; const char *name; } colors[] = {
        { &Scheme::face, "btnface" }, { &Scheme::light, "light3d" }, { &Scheme::hilight, "btnhighlight" },
        { &Scheme::shadow, "btnshadow" }, { &Scheme::dkShadow, "dkshadow3d" }, { &Scheme::buttonText, "btntext" },
        { &Scheme::grayText, "graytext" }, { &Scheme::window, "window" }, { &Scheme::windowText, "windowtext" },
        { &Scheme::windowFrame, "windowframe" }, { &Scheme::highlight, "highlight" }, { &Scheme::highlightText, "highlighttext" },
        { &Scheme::menu, "menu" }, { &Scheme::menuText, "menutext" }, { &Scheme::scrollBar, "scrollbar" }, { &Scheme::info, "infobk" },
        { &Scheme::infoText, "infotext" }, { &Scheme::appWorkspace, "appworkspace" }, { &Scheme::hotTrack, "hottracking" },
        { &Scheme::activeTitle, "activecaption" }, { &Scheme::activeTitle2, "gradientactivecaption" }, { &Scheme::titleText, "captiontext" },
        { &Scheme::inactiveTitle, "inactivecaption" }, { &Scheme::inactiveTitle2, "gradientinactivecaption" },
        { &Scheme::inactiveTitleText, "inactivecaptiontext" }, { &Scheme::menuBar, "menubar" }, { &Scheme::menuHilight, "menuhilight" },
    };
    for (const auto &c : colors)
        this->*c.to = theme->color("sysmetrics", 0, 0, c.name, this->*c.to);
    flatMenus = theme->number("sysmetrics", 0, 0, "flatmenus", 0);
    scroll = px(theme->number("sysmetrics", 0, 0, "scrollbarwidth", 17));
    menuHeight = px(theme->modern ? theme->number("sysmetrics", 0, 0, "menubarheight", 19) : 18);
    /* The theme's own font names need its language file; these are the ones of all of Microsoft's. */
    message = logFont(QByteArray(), dpi, smoothing);
    if (theme->modern) {
        message.setFamily(QStringLiteral("Segoe UI"));
        message.setPointSizeF(message.pointSizeF() * 12 / 11);
    }
    menuFont = status = caption = message;
    caption.setBold(!theme->modern);
}


QPalette Scheme::palette() const
{
    QPalette p;
    auto all = [&p](QPalette::ColorRole role, const QColor &color) { p.setColor(QPalette::All, role, color); };
    all(QPalette::Window, face);
    all(QPalette::WindowText, windowText);
    all(QPalette::Base, window);
    all(QPalette::AlternateBase, window);
    all(QPalette::Text, windowText);
    all(QPalette::Button, face);
    all(QPalette::ButtonText, buttonText);
    all(QPalette::BrightText, hilight);
    all(QPalette::Light, hilight);
    all(QPalette::Midlight, light);
    all(QPalette::Mid, shadow);
    all(QPalette::Dark, shadow);
    all(QPalette::Shadow, dkShadow);
    all(QPalette::Highlight, highlight);
    all(QPalette::HighlightedText, highlightText);
    all(QPalette::Link, hotTrack);
    all(QPalette::LinkVisited, QColor(128, 0, 128));
    all(QPalette::ToolTipBase, info);
    all(QPalette::ToolTipText, infoText);
#if QT_VERSION >= QT_VERSION_CHECK(5, 12, 0)
    all(QPalette::PlaceholderText, grayText);
#endif
    p.setColor(QPalette::Inactive, QPalette::Highlight, face);
    p.setColor(QPalette::Inactive, QPalette::HighlightedText, buttonText);
    for (QPalette::ColorRole role : { QPalette::WindowText, QPalette::Text, QPalette::ButtonText })
        p.setColor(QPalette::Disabled, role, grayText);
    p.setColor(QPalette::Disabled, QPalette::Base, face);
    p.setColor(QPalette::Disabled, QPalette::AlternateBase, face);
    return p;
}

QByteArray Scheme::kdeColorScheme() const
{
    QByteArray text = "[General]\nName=win4wine\nColorScheme=win4wine\n\n[KDE]\ncontrast=4\n";
    auto line = [&text](const char *key, const QColor &c) {
        text += key + QByteArray("=") + QByteArray::number(c.red()) + ',' + QByteArray::number(c.green()) + ',' +
                QByteArray::number(c.blue()) + '\n';
    };
    auto group = [&](const char *name, const QColor &back, const QColor &front, const QColor &faint) {
        text += QByteArray("\n[Colors:") + name + "]\n";
        line("BackgroundNormal", back);
        line("BackgroundAlternate", back);
        line("ForegroundNormal", front);
        line("ForegroundActive", front);
        line("ForegroundInactive", faint);
        line("ForegroundLink", back == highlight ? front : hotTrack);
        line("ForegroundVisited", back == highlight ? front : QColor(128, 0, 128));
        line("ForegroundNegative", QColor(192, 0, 0));
        line("ForegroundNeutral", QColor(128, 96, 0));
        line("ForegroundPositive", QColor(0, 128, 0));
        line("DecorationFocus", highlight);
        line("DecorationHover", highlight);
    };
    group("Window", face, windowText, grayText);
    group("Header", face, windowText, grayText);
    group("Complementary", face, windowText, grayText);
    group("Button", face, buttonText, grayText);
    group("View", window, windowText, grayText);
    group("Selection", highlight, highlightText, highlightText);
    group("Tooltip", info, infoText, infoText);
    text += "\n[ColorEffects:Inactive]\nEnable=false\nChangeSelectionColor=false\n"
            "\n[ColorEffects:Disabled]\nColorEffect=0\nIntensityEffect=0\nContrastEffect=1\nContrastAmount=0.5\n\n[WM]\n";
    line("activeBackground", activeTitle);
    line("activeForeground", titleText);
    line("inactiveBackground", inactiveTitle);
    line("inactiveForeground", inactiveTitleText);
    return text;
}

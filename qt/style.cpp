/* The classic controls. What they look like was measured on the real ones:
 * tests/qt-style-reference.c shows them as Wine draws them, and
 * tests/qt_style.py compares this style's with them. */
#include "style.h"
#include "theme.h"
#include <QApplication>
#include <QComboBox>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFontDatabase>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QStyleOption>
#include <QToolBar>
#include <QToolButton>
#include <QToolTip>
#include <QTreeView>

/* ---- Settings ---- */

ClassicStyle::ClassicStyle() : QProxyStyle(QStringLiteral("windows")), m(Scheme::load())
{
    setObjectName(QStringLiteral("win4wine"));
    changed.setSingleShot(true);
    changed.setInterval(150);
    connect(&changed, &QTimer::timeout, this, &ClassicStyle::reload);
}

void ClassicStyle::polish(QApplication *app)
{
    QProxyStyle::polish(app);
    /* The disc's own fonts, before another version of it that the system may have. */
    static bool loaded = false;
    if (!loaded && !Scheme::prefix().isEmpty()) {
        const QString fonts = Scheme::prefix() + QStringLiteral("/drive_c/windows/Fonts/");
        for (const char *name : { "tahoma.ttf", "tahomabd.ttf", "segoeui.ttf", "segoeuib.ttf", "trebuc.ttf", "trebucbd.ttf" })
            if (QFileInfo::exists(fonts + QLatin1String(name)))
                QFontDatabase::addApplicationFont(fonts + QLatin1String(name));
        m = Scheme::load(); /* the screen, and so its DPI, is known now */
    }
    loaded = true;
    app->installEventFilter(this);
    applySettings();
    watch();
}

void ClassicStyle::applySettings()
{
    QApplication::setFont(m.message);
    QApplication::setFont(m.menuFont, "QMenu");
    QApplication::setFont(m.menuFont, "QMenuBar");
    QApplication::setFont(m.status, "QStatusBar");
    QApplication::setFont(m.status, "QTipLabel");
    QToolTip::setFont(m.status);
    QPalette tip = m.palette();
    tip.setColor(QPalette::All, QPalette::Window, m.info);
    tip.setColor(QPalette::All, QPalette::WindowText, m.infoText);
    QToolTip::setPalette(tip);
    QApplication::setWheelScrollLines(qMax(1, m.wheelLines));
    QApplication::setDoubleClickInterval(m.doubleClick);
    QApplication::setCursorFlashTime(m.caretBlink > 0 ? m.caretBlink * 2 : 0);
}

/* KDE applications outside Plasma put Breeze's colors over the style's, and
 * read more colors from the color scheme file that the application's
 * KDE_COLOR_SCHEME_PATH names. Give them one with the shell's colors, unless
 * a color scheme was chosen in the application itself. */
bool ClassicStyle::kdeColors()
{
    const QString path = qApp->property("KDE_COLOR_SCHEME_PATH").toString();
    if (path.isEmpty())
        return false;
    QSettings chosen(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QLatin1Char('/') +
                     QCoreApplication::applicationName() + QStringLiteral("rc"), QSettings::IniFormat);
    if (!chosen.value(QStringLiteral("UiSettings/ColorScheme")).toString().isEmpty())
        return false;
    QString folder = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (folder.isEmpty())
        folder = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    const QString ours = folder + QStringLiteral("/win4wine-qt.colors");
    const QByteArray text = m.kdeColorScheme();
    QFile old(ours);
    if (!old.open(QIODevice::ReadOnly) || old.readAll() != text) {
        QSaveFile file(ours);
        if (!file.open(QIODevice::WriteOnly) || file.write(text) != text.size() || !file.commit())
            return false;
    }
    if (path != ours)
        qApp->setProperty("KDE_COLOR_SCHEME_PATH", ours);
    return true;
}

bool ClassicStyle::eventFilter(QObject *object, QEvent *event)
{
    if (object == qApp && !settingColors &&
        (event->type() == QEvent::ApplicationPaletteChange || event->type() == QEvent::DynamicPropertyChange)) {
        settingColors = true;
        if (kdeColors() && QApplication::palette() != m.palette())
            QApplication::setPalette(m.palette());
        settingColors = false;
    }
    /* qt5ct and qt6ct put their own font over the style's once the application runs. */
    if (object == qApp && event->type() == QEvent::ApplicationFontChange && QApplication::font() != m.message) {
        static const bool tool = qgetenv("QT_QPA_PLATFORMTHEME").contains("ct");
        if (tool)
            QTimer::singleShot(0, this, [this] {
                if (QApplication::font() != m.message)
                    applySettings();
            });
    }
    return QProxyStyle::eventFilter(object, event);
}

/* Follow Display Properties. wineserver replaces user.reg when it saves it. */
void ClassicStyle::watch()
{
    const QString hive = Scheme::hive();
    if (hive.isEmpty() || !QFileInfo::exists(hive))
        return;
    if (!watcher) {
        watcher = new QFileSystemWatcher(this);
        connect(watcher, &QFileSystemWatcher::fileChanged, &changed, QOverload<>::of(&QTimer::start));
    }
    if (!watcher->files().contains(hive))
        watcher->addPath(hive);
}

void ClassicStyle::reload()
{
    watch();
    if (!QFileInfo::exists(Scheme::hive())) {
        changed.start(); /* between the old file and the new one */
        return;
    }
    const Scheme fresh = Scheme::load();
    if (fresh.palette() == m.palette() && fresh.message == m.message && fresh.menuFont == m.menuFont &&
        fresh.status == m.status && fresh.scroll == m.scroll && fresh.menuHeight == m.menuHeight &&
        fresh.menu == m.menu && fresh.windowFrame == m.windowFrame && fresh.scrollBar == m.scrollBar &&
        fresh.theme == m.theme && fresh.flatMenus == m.flatMenus && fresh.menuBar == m.menuBar && fresh.menuHilight == m.menuHilight)
        return;
    m = fresh;
    applySettings();
    kdeColors();
    QApplication::setPalette(m.palette());
    for (QWidget *widget : QApplication::allWidgets()) {
        QEvent event(QEvent::StyleChange);
        QApplication::sendEvent(widget, &event);
        polish(widget);
        widget->update();
        widget->updateGeometry();
    }
}

QPalette ClassicStyle::standardPalette() const
{
    return m.palette();
}

void ClassicStyle::polish(QPalette &palette)
{
    palette = m.palette();
}

void ClassicStyle::polish(QWidget *widget)
{
    QProxyStyle::polish(widget);
    if (qobject_cast<QToolButton *>(widget) || widget->inherits("QDockWidget"))
        widget->setAttribute(Qt::WA_Hover);
    /* Themes light up what the pointer is on. */
    static const char *const lit[] = { "QAbstractButton", "QComboBox", "QAbstractSpinBox", "QAbstractSlider", "QTabBar",
                                       "QHeaderView", "QLineEdit", "QTextEdit", "QPlainTextEdit" };
    for (const char *name : lit)
        if (m.theme && widget->inherits(name))
            widget->setAttribute(Qt::WA_Hover);
}

/* ---- Drawing ---- */

namespace {

bool isDefault(const QStyleOptionButton *button)
{
    return button->features & QStyleOptionButton::DefaultButton ||
           (button->state & QStyle::State_HasFocus && button->features & QStyleOptionButton::AutoDefaultButton);
}

/* The widget being painted, when the painter knows it. */
const QWidget *paintedWidget(const QPainter *p)
{
    QPaintDevice *device = p->device();
    return device && device->devType() == 1 /* QInternal::Widget */ ? static_cast<const QWidget *>(device) : nullptr;
}

const char *const checkMark[] = { "......#", ".....##", "#...###", "##.###.", "#####..", ".###...", "..#...." };
const char *const menuCheck[] = { ".....#", "#...##", "##.###", "#####.", ".###..", "..#..." };
const char *const menuDot[] = { ".##.", "####", "####", ".##." };
/* s: shadow, D: dark shadow, L: light, W: highlight, f: the inside */
const char *const radioRing[] = {
    "....ssss....", "..ssDDDDss..", ".ssDffffDLW.", ".sDffffffLW.", "sDffffffffLW", "sDffffffffLW",
    "sDffffffffLW", "sDffffffffLW", ".sDffffffLW.", ".WWLffffLWW.", "..WWLLLLWW..", "....WWWW....",
};

} // namespace

void ClassicStyle::frame(QPainter *p, const QRect &r, const QColor &topLeft, const QColor &bottomRight) const
{
    if (r.width() < 1 || r.height() < 1)
        return;
    p->fillRect(r.left(), r.top(), r.width() - 1, 1, topLeft);
    p->fillRect(r.left(), r.top(), 1, r.height() - 1, topLeft);
    p->fillRect(r.left(), r.bottom(), r.width(), 1, bottomRight);
    p->fillRect(r.right(), r.top(), 1, r.height(), bottomRight);
}

void ClassicStyle::edge(QPainter *p, const QRect &r, Edge kind) const
{
    const QRect inner = r.adjusted(1, 1, -1, -1);
    switch (kind) {
    case Raised: frame(p, r, m.light, m.dkShadow); frame(p, inner, m.hilight, m.shadow); break;
    case RaisedSoft: frame(p, r, m.hilight, m.dkShadow); frame(p, inner, m.light, m.shadow); break;
    case Sunken: frame(p, r, m.shadow, m.hilight); frame(p, inner, m.dkShadow, m.light); break;
    case SunkenSoft: frame(p, r, m.dkShadow, m.hilight); frame(p, inner, m.shadow, m.light); break;
    case Etched: frame(p, r, m.shadow, m.hilight); frame(p, inner, m.hilight, m.shadow); break;
    }
}

void ClassicStyle::pushEdge(QPainter *p, const QRect &r, bool pressed) const
{
    edge(p, r, pressed ? SunkenSoft : RaisedSoft);
}

/* GDI's dithered brush: every other pixel, from the window's origin. */
QBrush ClassicStyle::dither(const QColor &even, const QColor &odd) const
{
    QImage image(2, 2, QImage::Format_RGB32);
    image.setPixel(0, 0, even.rgb());
    image.setPixel(1, 1, even.rgb());
    image.setPixel(1, 0, odd.rgb());
    image.setPixel(0, 1, odd.rgb());
    return QBrush(image);
}

void ClassicStyle::glyph(QPainter *p, int x, int y, const char *const *rows, int count, const QColor &color) const
{
    /* At other DPIs, whole multiples keep the shapes sharp. */
    const int scale = qMax(1, m.dpi / 96);
    for (int j = 0; j < count; j++)
        for (int i = 0; rows[j][i]; i++)
            if (rows[j][i] == '#')
                p->fillRect(x + i * scale, y + j * scale, scale, scale, color);
}

void ClassicStyle::arrow(QPainter *p, const QRect &r, Qt::ArrowType type, bool enabled, const QColor &color) const
{
    const int side = qMin(r.width(), r.height()), rows = side >= 12 ? side / 4 : side >= 7 ? 3 : 2;
    auto draw = [&](int dx, int dy, const QColor &c) {
        const int x = r.left() + dx, y = r.top() + dy;
        const int middleX = x + (r.width() - 1) / 2, middleY = y + (r.height() - 1) / 2;
        for (int i = 0; i < rows; i++) {
            const int half = i, up = (r.height() - rows) / 2 - (side >= 12), down = (r.height() - rows) / 2;
            const int left = (r.width() - rows) / 2 - (side >= 12), right = (r.width() - rows) / 2;
            switch (type) {
            case Qt::UpArrow: p->fillRect(middleX - half, y + up + i, 2 * half + 1, 1, c); break;
            case Qt::DownArrow: p->fillRect(middleX - half, y + down + rows - 1 - i, 2 * half + 1, 1, c); break;
            case Qt::LeftArrow: p->fillRect(x + left + i, middleY - half, 1, 2 * half + 1, c); break;
            case Qt::RightArrow: p->fillRect(x + right + rows - 1 - i, middleY - half, 1, 2 * half + 1, c); break;
            default: break;
            }
        }
    };
    if (!enabled)
        draw(1, 1, m.hilight);
    draw(0, 0, enabled ? color : m.shadow);
}

/* DFC_SCROLL */
void ClassicStyle::arrowButton(QPainter *p, const QRect &r, Qt::ArrowType type, bool enabled, bool pressed) const
{
    p->fillRect(r, m.face);
    if (pressed) {
        frame(p, r, m.shadow, m.shadow);
        arrow(p, r.translated(1, 1), type, enabled, m.buttonText);
    } else {
        edge(p, r, enabled ? Raised : RaisedSoft);
        arrow(p, r, type, enabled, m.buttonText);
    }
}

void ClassicStyle::check(QPainter *p, const QRect &r, State state) const
{
    const QRect inside = r.adjusted(2, 2, -2, -2);
    const bool grayed = !(state & State_Enabled) || state & State_Sunken;
    if (state & State_NoChange && state & State_Enabled)
        p->fillRect(inside, dither(m.hilight, m.face));
    else
        p->fillRect(inside, grayed ? m.face : m.window);
    edge(p, r, Sunken);
    const int scale = qMax(1, m.dpi / 96);
    if (state & (State_On | State_NoChange))
        glyph(p, r.left() + (r.width() - 7 * scale) / 2, r.top() + (r.height() - 7 * scale) / 2, checkMark, 7,
              !(state & State_Enabled) || state & State_NoChange ? m.shadow : m.windowText);
}

void ClassicStyle::radio(QPainter *p, const QRect &r, State state) const
{
    const int scale = qMax(1, m.dpi / 96);
    const int x = r.left() + (r.width() - 11 * scale) / 2, y = r.top() + (r.height() - 11 * scale) / 2;
    const QColor inside = !(state & State_Enabled) || state & State_Sunken ? m.face : m.window;
    for (int j = 0; j < 12; j++)
        for (int i = 0; i < 12; i++) {
            const char c = radioRing[j][i];
            if (c != '.')
                p->fillRect(x + i * scale, y + j * scale, scale, scale,
                            c == 's' ? m.shadow : c == 'D' ? m.dkShadow : c == 'L' ? m.light : c == 'W' ? m.hilight : inside);
        }
    if (state & State_On)
        glyph(p, x + 4 * scale, y + 4 * scale, menuDot, 4, state & State_Enabled ? m.windowText : m.shadow);
}

/* As QPainter::drawText, but the line under the access key is one pixel, as
 * Windows draws it, right below the letters: Qt makes it two with bitmap fonts and bold ones. */
static void drawLabel(QPainter *p, const QRect &r, int flags, const QString &text)
{
    const QFontMetrics metrics = p->fontMetrics();
    int key = -1;
    QString shown;
    for (int i = 0; i < text.size(); i++) {
        if (text[i] == QLatin1Char('&') && i + 1 < text.size()) {
            if (text[++i] != QLatin1Char('&') && key < 0)
                key = shown.size();
        }
        shown += text[i];
    }
    if (!(flags & Qt::TextShowMnemonic) || key < 0 || p->device()->devicePixelRatio() != 1 ||
        (!(flags & Qt::TextSingleLine) && (flags & Qt::TextWordWrap || text.contains(QLatin1Char('\n')))) || p->layoutDirection() == Qt::RightToLeft || text.contains(QLatin1Char('\t'))) {
        p->drawText(r, flags, text);
        return;
    }
    QRectF box;
    p->drawText(QRectF(r), (flags & ~Qt::TextShowMnemonic) | Qt::TextHideMnemonic, text, &box);
    const int from = metrics.horizontalAdvance(shown.left(key)), to = metrics.horizontalAdvance(shown.left(key + 1));
    /* (Text between two pixels is drawn at the next one.) */
    p->fillRect(qRound(box.left()) + from, qRound(box.top() + metrics.ascent()) + 1, to - from, 1, p->pen().color());
}

void ClassicStyle::drawItemText(QPainter *p, const QRect &r, int flags, const QPalette &palette, bool enabled,
                                const QString &text, QPalette::ColorRole role) const
{
    /* Disabled text is embossed, except in static controls. */
    if (!enabled && !text.isEmpty() && m.theme) {
        const QPen pen = p->pen();
        p->setPen(disabledText(paintedWidget(p)));
        drawLabel(p, r, flags, text);
        p->setPen(pen);
        return;
    }
    if (!enabled && !text.isEmpty() && !qobject_cast<const QLabel *>(paintedWidget(p))) {
        const QPen pen = p->pen();
        p->setPen(m.hilight);
        drawLabel(p, r.translated(1, 1), flags, text);
        p->setPen(m.shadow);
        drawLabel(p, r, flags, text);
        p->setPen(pen);
        return;
    }
    if (enabled && flags & Qt::TextShowMnemonic && text.contains(QLatin1Char('&'))) {
        const QPen pen = p->pen();
        if (role != QPalette::NoRole)
            p->setPen(QPen(palette.brush(role), pen.widthF()));
        drawLabel(p, r, flags, text);
        p->setPen(pen);
        return;
    }
    QProxyStyle::drawItemText(p, r, flags, palette, enabled, text, role);
}

void ClassicStyle::drawPrimitive(PrimitiveElement element, const QStyleOption *opt, QPainter *p, const QWidget *w) const
{
    if (m.theme && themedPrimitive(element, opt, p, w))
        return;
    const QRect r = opt->rect;
    const bool sunken = opt->state & (State_Sunken | State_On);
    switch (element) {
    case PE_PanelButtonCommand:
        if (const auto *button = qstyleoption_cast<const QStyleOptionButton *>(opt)) {
            if (button->features & QStyleOptionButton::Flat && !sunken)
                return;
            QRect box = r;
            /* A color the application chose for this button. */
            const QColor chosen = opt->palette.color(QPalette::Button);
            p->fillRect(box, chosen == m.palette().color(QPalette::Button) ? QBrush(m.face) : QBrush(chosen));
            if (isDefault(button) && !(opt->state & State_Sunken)) {
                frame(p, box, m.windowFrame, m.windowFrame);
                box.adjust(1, 1, -1, -1);
            }
            if (opt->state & State_On && !(opt->state & State_Sunken))
                p->fillRect(box, dither(m.hilight, m.face));
            pushEdge(p, box, sunken);
            return;
        }
        break;
    case PE_FrameDefaultButton:
        return;
    case PE_PanelButtonBevel:
    case PE_FrameButtonBevel:
        if (element == PE_PanelButtonBevel)
            p->fillRect(r, m.face);
        pushEdge(p, r, sunken);
        return;
    case PE_PanelButtonTool:
    case PE_FrameButtonTool:
    case PE_IndicatorButtonDropDown: {
        const bool flat = opt->state & State_AutoRaise;
        const bool hot = opt->state & State_MouseOver && opt->state & State_Enabled;
        if (opt->state & State_On && !(opt->state & State_Sunken) && !hot)
            p->fillRect(r, dither(m.hilight, m.face));
        else if (!flat)
            p->fillRect(r, m.face);
        if (!flat)
            pushEdge(p, r, sunken);
        else if (sunken)
            frame(p, r, m.shadow, m.hilight);
        else if (hot || opt->state & State_Raised)
            frame(p, r, m.hilight, m.shadow);
        return;
    }
    case PE_FrameFocusRect: {
        QColor back = m.face;
        if (const auto *focus = qstyleoption_cast<const QStyleOptionFocusRect *>(opt))
            if (focus->backgroundColor.isValid() && focus->backgroundColor.alpha() == 255)
                back = focus->backgroundColor;
        if (r.width() < 2 || r.height() < 2)
            return;
        /* DrawFocusRect inverts every other pixel. */
        const QColor dot(255 - back.red(), 255 - back.green(), 255 - back.blue());
        QVector<QPoint> dots;
        for (int x = r.left(); x <= r.right(); x++) {
            if (!((x - r.left()) & 1))
                dots << QPoint(x, r.top());
            if (!((x - r.left() + r.height() - 1) & 1))
                dots << QPoint(x, r.bottom());
        }
        for (int y = r.top() + 1; y < r.bottom(); y++) {
            if (!((y - r.top()) & 1))
                dots << QPoint(r.left(), y);
            if (!((y - r.top() + r.width() - 1) & 1))
                dots << QPoint(r.right(), y);
        }
        for (const QPoint &at : dots)
            p->fillRect(at.x(), at.y(), 1, 1, dot);
        return;
    }
    case PE_IndicatorCheckBox:
    case PE_IndicatorItemViewItemCheck:
        check(p, r, opt->state);
        return;
    case PE_IndicatorRadioButton:
        radio(p, r, opt->state);
        return;
    case PE_IndicatorMenuCheckMark:
        glyph(p, r.left(), r.top(), menuCheck, 6, opt->state & State_Selected ? m.highlightText : m.menuText);
        return;
    case PE_Frame:
    case PE_FrameLineEdit:
        edge(p, r, opt->state & State_Raised ? Raised : Sunken);
        return;
    case PE_PanelLineEdit:
        if (const auto *box = qstyleoption_cast<const QStyleOptionFrame *>(opt)) {
            p->fillRect(r, opt->palette.brush(QPalette::Base));
            if (box->lineWidth > 0)
                proxy()->drawPrimitive(PE_FrameLineEdit, opt, p, w);
            return;
        }
        break;
    case PE_FrameGroupBox:
        if (const auto *box = qstyleoption_cast<const QStyleOptionFrame *>(opt))
            if (box->features & QStyleOptionFrame::Flat) {
                p->fillRect(r.left(), r.top(), r.width(), 1, m.shadow);
                p->fillRect(r.left(), r.top() + 1, r.width(), 1, m.hilight);
                return;
            }
        edge(p, r, Etched);
        return;
    case PE_FrameMenu:
        edge(p, r, Raised);
        return;
    case PE_PanelMenu:
        p->fillRect(r, m.menu);
        return;
    case PE_PanelMenuBar:
        return;
    case PE_FrameWindow:
    case PE_FrameDockWidget:
        edge(p, r, Raised);
        return;
    case PE_FrameTabWidget:
        p->fillRect(r, m.face);
        edge(p, r, RaisedSoft);
        return;
    case PE_FrameStatusBarItem:
        frame(p, r, m.shadow, m.hilight);
        return;
    case PE_PanelStatusBar:
        return;
    case PE_PanelTipLabel:
        p->fillRect(r, m.info);
        frame(p, r, m.windowFrame, m.windowFrame);
        return;
    case PE_IndicatorArrowUp: arrow(p, r, Qt::UpArrow, opt->state & State_Enabled, m.buttonText); return;
    case PE_IndicatorArrowDown: arrow(p, r, Qt::DownArrow, opt->state & State_Enabled, m.buttonText); return;
    case PE_IndicatorArrowLeft: arrow(p, r, Qt::LeftArrow, opt->state & State_Enabled, m.buttonText); return;
    case PE_IndicatorArrowRight: arrow(p, r, Qt::RightArrow, opt->state & State_Enabled, m.buttonText); return;
    case PE_IndicatorSpinUp:
    case PE_IndicatorSpinPlus: arrow(p, r, Qt::UpArrow, opt->state & State_Enabled, m.buttonText); return;
    case PE_IndicatorSpinDown:
    case PE_IndicatorSpinMinus: arrow(p, r, Qt::DownArrow, opt->state & State_Enabled, m.buttonText); return;
    case PE_IndicatorHeaderArrow:
        if (const auto *header = qstyleoption_cast<const QStyleOptionHeader *>(opt)) {
            if (header->sortIndicator != QStyleOptionHeader::None) {
                /* Explorer's: a flat gray triangle */
                const bool up = header->sortIndicator == QStyleOptionHeader::SortUp;
                const int x = r.center().x(), y = r.center().y() - 2;
                for (int i = 0; i < 4; i++)
                    p->fillRect(x - i, up ? y + i : y + 3 - i, 2 * i + 1, 1, m.shadow);
            }
            return;
        }
        break;
    case PE_IndicatorToolBarHandle:
        if (opt->state & State_Horizontal)
            frame(p, QRect(r.center().x() - 1, r.top() + 2, 3, r.height() - 4), m.hilight, m.shadow);
        else
            frame(p, QRect(r.left() + 2, r.center().y() - 1, r.width() - 4, 3), m.hilight, m.shadow);
        return;
    case PE_IndicatorToolBarSeparator:
        if (opt->state & State_Horizontal) {
            p->fillRect(r.center().x(), r.top() + 2, 1, r.height() - 4, m.shadow);
            p->fillRect(r.center().x() + 1, r.top() + 2, 1, r.height() - 4, m.hilight);
        } else {
            p->fillRect(r.left() + 2, r.center().y(), r.width() - 4, 1, m.shadow);
            p->fillRect(r.left() + 2, r.center().y() + 1, r.width() - 4, 1, m.hilight);
        }
        return;
    case PE_IndicatorBranch: {
        const int box = m.px(9) | 1, x = r.left() + (r.width() - 1) / 2, y = r.top() + r.height() / 2;
        const int gap = opt->state & State_Children ? box / 2 + 1 : 0;
        auto vertical = [&](int from, int to) {
            for (int at = from; at <= to; at++)
                if (!((at ^ y) & 1))
                    p->fillRect(x, at, 1, 1, m.shadow);
        };
        /* Nothing goes up from the first root item. */
        bool root = false;
        if (const auto *view = qobject_cast<const QTreeView *>(w)) {
            const QModelIndex index = view->indexAt(r.center());
            root = index.isValid() && index.row() == 0 && index.parent() == view->rootIndex();
        }
        if (opt->state & (State_Item | State_Sibling) && !root)
            vertical(r.top(), gap ? y - gap : y);
        if (opt->state & State_Sibling)
            vertical(gap ? y + gap : y, r.bottom());
        if (opt->state & State_Item) {
            const bool right = opt->direction == Qt::RightToLeft;
            for (int at = gap ? gap : 0; at <= r.width() / 2; at++)
                if (!(at & 1))
                    p->fillRect(right ? x - at : x + at, y, 1, 1, m.shadow);
        }
        if (gap && m.theme) {
            const QSize size = m.theme->size("treeview", 2);
            m.theme->draw(p, QRect(QPoint(x - size.width() / 2, y - size.height() / 2), size), "treeview", 2,
                          opt->state & State_Open ? 2 : 1);
        } else if (gap) {
            const QRect button(x - box / 2, y - box / 2, box, box);
            p->fillRect(button, m.window);
            frame(p, button, m.shadow, m.shadow);
            p->fillRect(button.left() + 2, y, box - 4, 1, m.windowText);
            if (!(opt->state & State_Open))
                p->fillRect(x, button.top() + 2, 1, box - 4, m.windowText);
        }
        return;
    }
    case PE_IndicatorTabClose: {
        const int size = qMin(m.px(13), qMin(r.width(), r.height()));
        const QRect box = alignedRect(Qt::LeftToRight, Qt::AlignCenter, QSize(size, size), r);
        const bool down = opt->state & State_Sunken;
        if (down)
            frame(p, box, m.shadow, m.hilight);
        else if (opt->state & State_MouseOver && opt->state & State_Enabled)
            frame(p, box, m.hilight, m.shadow);
        /* The caption's close mark */
        const int x = box.left() + (size - 7) / 2 + down, y = box.top() + (size - 6) / 2 + down;
        for (int i = 0; i < 6; i++) {
            p->fillRect(x + i, y + i, 2, 1, m.buttonText);
            p->fillRect(x + 5 - i, y + i, 2, 1, m.buttonText);
        }
        return;
    }
    default:
        break;
    }
    QProxyStyle::drawPrimitive(element, opt, p, w);
}

void ClassicStyle::menuItem(const QStyleOptionMenuItem *item, QPainter *p, const QWidget *w) const
{
    const QRect r = item->rect;
    const bool enabled = item->state & State_Enabled, selected = item->state & State_Selected;
    const bool flat = m.flatMenus; /* XP's: no relief */
    p->fillRect(r, !selected ? m.menu : flat ? m.menuHilight : m.highlight);
    if (item->menuItemType == QStyleOptionMenuItem::Separator) {
        p->fillRect(r, m.menu);
        const int y = r.top() + (r.height() - 1) / 2;
        if (!item->text.isEmpty()) {
            QFont bold = item->font;
            bold.setBold(true);
            p->save();
            p->setFont(bold);
            p->setPen(m.menuText);
            p->drawText(r.adjusted(m.px(16), 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, item->text);
            p->restore();
            return;
        }
        if (flat) {
            p->fillRect(r.left() + 1, r.top() + r.height() / 2 - 1, r.width() - 2, 1, m.shadow);
            return;
        }
        p->fillRect(r.left() + 1, y, r.width() - 2, 1, m.shadow);
        p->fillRect(r.left() + 1, y + 1, r.width() - 2, 1, m.hilight);
        return;
    }
    const bool rtl = item->direction == Qt::RightToLeft;
    const int scale = qMax(1, m.dpi / 96), gutter = qMax(m.px(17), item->maxIconWidth);
    const QColor color = !enabled ? (flat ? m.grayText : m.shadow) : selected ? m.highlightText : m.menuText;
    /* A mark or a picture in the left column */
    const bool checkable = item->checkType != QStyleOptionMenuItem::NotCheckable;
    if (!item->icon.isNull()) {
        const int size = proxy()->pixelMetric(PM_SmallIconSize, item, w);
        const QRect cell = visualRect(item->direction, r, QRect(r.left(), r.top(), gutter - m.px(2), r.height()));
        if (checkable && item->checked)
            frame(p, cell, m.shadow, m.hilight);
        item->icon.paint(p, alignedRect(Qt::LeftToRight, Qt::AlignCenter, QSize(size, size), cell), Qt::AlignCenter,
                         enabled ? QIcon::Normal : QIcon::Disabled, item->checked ? QIcon::On : QIcon::Off);
    } else if (checkable && item->checked) {
        const bool dot = item->checkType == QStyleOptionMenuItem::Exclusive;
        const char *const *rows = dot ? menuDot : menuCheck;
        const int count = dot ? 4 : 6, width = count * scale;
        const int inset = (dot ? 5 : 3) * scale;
        const int x = rtl ? r.right() + 1 - inset - width : r.left() + inset;
        const int y = r.top() + (r.height() - count * scale) / 2 + !flat;
        if (!enabled && !selected && !flat)
            glyph(p, x + 1, y + 1, rows, count, m.hilight);
        glyph(p, x, y, rows, count, color);
    }
    p->save();
    p->setFont(item->font);
    QRect text = r.adjusted(gutter, 0, -m.px(19), 0);
    auto label = [&](int align, const QString &string) {
        const QRect box = visualRect(item->direction, r, text);
        const int flags = int(visualAlignment(item->direction, Qt::Alignment(align))) | Qt::AlignVCenter | Qt::TextSingleLine |
                          Qt::TextDontClip | (m.underlines ? Qt::TextShowMnemonic : Qt::TextHideMnemonic);
        if (!enabled && !selected && !flat) {
            p->setPen(m.hilight);
            drawLabel(p, box.translated(1, 1), flags, string);
        }
        p->setPen(color);
        drawLabel(p, box, flags, string);
    };
    const int tabAt = item->text.indexOf(QLatin1Char('\t'));
    label(Qt::AlignLeft, tabAt < 0 ? item->text : item->text.left(tabAt));
    if (tabAt >= 0) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const int width = item->reservedShortcutWidth;
#else
        const int width = item->tabWidth;
#endif
        text.setLeft(text.right() + 1 - width);
        label(Qt::AlignLeft, item->text.mid(tabAt + 1));
    }
    p->restore();
    if (item->menuItemType == QStyleOptionMenuItem::SubMenu) {
        const int rows = 5 * scale, y = r.top() + (r.height() - 1) / 2;
        for (int i = 0; i < rows; i++) {
            const int x = rtl ? r.left() + 2 + i : r.right() - 2 - i;
            p->fillRect(x, y - i, 1, 2 * i + 1, color);
        }
    }
}

void ClassicStyle::tab(const QStyleOptionTab *t, QPainter *p, const QWidget *w) const
{
    const bool selected = t->state & State_Selected;
    const bool first = t->position == QStyleOptionTab::Beginning || t->position == QStyleOptionTab::OnlyOneTab;
    const bool last = t->position == QStyleOptionTab::End || t->position == QStyleOptionTab::OnlyOneTab;
    /* Drawn for tabs on top; the others are the same with the sides turned. */
    const bool vertical = t->shape == QTabBar::RoundedWest || t->shape == QTabBar::RoundedEast ||
                          t->shape == QTabBar::TriangularWest || t->shape == QTabBar::TriangularEast;
    const bool far = t->shape == QTabBar::RoundedSouth || t->shape == QTabBar::TriangularSouth ||
                     t->shape == QTabBar::RoundedEast || t->shape == QTabBar::TriangularEast;
    const QRect r = t->rect;
    const int length = vertical ? r.height() : r.width(), depth = vertical ? r.width() : r.height();
    int from = 0, to = length - 1, top = 0, bottom = depth - 1;
    if (selected) {
        from -= first ? 0 : 2;
        to += last ? 0 : 2;
    } else {
        top += 2;
        bottom -= 1;
        from += first ? 2 : 0;
        to -= last ? 2 : 0;
    }
    /* (along, deep) with (0, 0) at the outer corner */
    auto fill = [&](int along, int deep, int n, int d, const QColor &c) {
        if (n <= 0 || d <= 0)
            return;
        const int at = far ? depth - deep - d : deep;
        if (vertical)
            p->fillRect(r.left() + at, r.top() + along, d, n, c);
        else
            p->fillRect(r.left() + along, r.top() + at, n, d, c);
    };
    fill(from + 1, top + 1, to - from - 1, bottom - top, m.face);
    fill(from, top + 2, 1, bottom - top - 1, m.hilight);
    fill(from + 1, top + 1, 1, 1, m.hilight);
    if (far) {
        fill(from + 2, top, to - from - 3, 1, m.dkShadow);
        fill(from + 2, top + 1, to - from - 3, 1, m.shadow);
    } else {
        fill(from + 2, top, to - from - 3, 1, m.hilight);
    }
    fill(to - 1, top + 1, 1, 1, m.dkShadow);
    fill(to - 1, top + 2, 1, bottom - top - 1, m.shadow);
    fill(to, top + 2, 1, bottom - top - 1, m.dkShadow);
    Q_UNUSED(w);
}

void ClassicStyle::drawControl(ControlElement element, const QStyleOption *opt, QPainter *p, const QWidget *w) const
{
    if (m.theme && themedControl(element, opt, p, w))
        return;
    const QRect r = opt->rect;
    switch (element) {
    case CE_PushButton:
        /* A button that hands its focus on (Kate's status bar) does not show it. */
        if (const auto *button = qstyleoption_cast<const QStyleOptionButton *>(opt)) {
            QStyleOptionButton copy = *button;
            if (w && w->focusProxy())
                copy.state &= ~State_HasFocus;
            QProxyStyle::drawControl(element, &copy, p, w);
            return;
        }
        break;
    case CE_PushButtonBevel:
        if (const auto *button = qstyleoption_cast<const QStyleOptionButton *>(opt)) {
            proxy()->drawPrimitive(PE_PanelButtonCommand, opt, p, w);
            if (button->features & QStyleOptionButton::HasMenu) {
                QStyleOption menu = *opt;
                const int size = m.px(16);
                menu.rect = visualRect(opt->direction, r, QRect(r.right() - size - 1, r.top(), size, r.height()));
                if (opt->state & State_Sunken && !m.theme)
                    menu.rect.translate(1, 1);
                proxy()->drawPrimitive(PE_IndicatorArrowDown, &menu, p, w);
            }
            return;
        }
        break;
    case CE_MenuItem:
        if (const auto *item = qstyleoption_cast<const QStyleOptionMenuItem *>(opt)) {
            menuItem(item, p, w);
            return;
        }
        break;
    case CE_MenuEmptyArea:
    case CE_MenuHMargin:
    case CE_MenuVMargin:
        p->fillRect(r, m.menu);
        return;
    case CE_MenuBarEmptyArea:
        p->fillRect(r, m.flatMenus ? m.menuBar : m.menu);
        return;
    case CE_MenuBarItem:
        if (const auto *item = qstyleoption_cast<const QStyleOptionMenuItem *>(opt)) {
            const bool enabled = opt->state & State_Enabled, open = opt->state & State_Sunken;
            const bool hot = opt->state & State_Selected && enabled;
            p->fillRect(r, !m.flatMenus ? m.menu : hot ? m.menuHilight : m.menuBar);
            if (hot && !m.flatMenus)
                frame(p, r, open ? m.shadow : m.hilight, open ? m.hilight : m.shadow);
            const QRect text = r;
            if (!item->icon.isNull()) {
                const int size = proxy()->pixelMetric(PM_SmallIconSize, opt, w);
                item->icon.paint(p, alignedRect(Qt::LeftToRight, Qt::AlignCenter, QSize(size, size), text), Qt::AlignCenter,
                                 enabled ? QIcon::Normal : QIcon::Disabled);
                return;
            }
            QPalette palette = opt->palette;
            palette.setColor(QPalette::ButtonText, hot && m.flatMenus ? m.highlightText : m.menuText);
            proxy()->drawItemText(p, text, Qt::AlignCenter | Qt::TextSingleLine | Qt::TextDontClip |
                                  (m.underlines ? Qt::TextShowMnemonic : Qt::TextHideMnemonic),
                                  palette, enabled, item->text, QPalette::ButtonText);
            return;
        }
        break;
    case CE_TabBarTabShape:
        if (const auto *t = qstyleoption_cast<const QStyleOptionTab *>(opt)) {
            tab(t, p, w);
            return;
        }
        break;
    case CE_ProgressBar:
        if (const auto *bar = qstyleoption_cast<const QStyleOptionProgressBar *>(opt)) {
            proxy()->drawControl(CE_ProgressBarGroove, bar, p, w);
            proxy()->drawControl(CE_ProgressBarContents, bar, p, w);
            if (bar->textVisible)
                proxy()->drawControl(CE_ProgressBarLabel, bar, p, w);
            return;
        }
        break;
    case CE_ProgressBarLabel:
        if (const auto *bar = qstyleoption_cast<const QStyleOptionProgressBar *>(opt)) {
            /* The common controls have none: on a plate, to be read over the blocks */
            const QSize size = opt->fontMetrics.size(Qt::TextSingleLine, bar->text) + QSize(m.px(6), 0);
            const QRect plate = alignedRect(opt->direction, Qt::AlignCenter, size.boundedTo(r.size() - QSize(4, 4)), r);
            if (bar->text.isEmpty() || plate.width() < size.width())
                return;
            p->fillRect(plate, m.face);
            p->setPen(opt->state & State_Enabled ? m.windowText : m.grayText);
            p->drawText(plate, Qt::AlignCenter | Qt::TextSingleLine | Qt::TextDontClip, bar->text);
            return;
        }
        break;
    case CE_ProgressBarGroove:
        frame(p, r, m.shadow, m.hilight);
        return;
    case CE_ProgressBarContents:
        if (const auto *bar = qstyleoption_cast<const QStyleOptionProgressBar *>(opt)) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            const bool upright = !(bar->state & State_Horizontal);
#else
            const auto *bar2 = bar;
            const bool upright = bar2->orientation == Qt::Vertical;
#endif
            const QRect inner = r.adjusted(2, 2, -2, -2);
            const int length = upright ? inner.height() : inner.width(), depth = upright ? inner.width() : inner.height();
            const int chunk = qMax(1, depth * 2 / 3), step = chunk + 2;
            const bool reverse = upright != bar->invertedAppearance ? upright || bar->invertedAppearance
                                                                    : opt->direction == Qt::RightToLeft && !upright;
            auto block = [&](int at) {
                const int size = qMin(chunk, length - at);
                if (at < 0 || size <= 0)
                    return;
                const int place = reverse ? length - at - size : at;
                p->fillRect(upright ? QRect(inner.left(), inner.top() + place, depth, size)
                                    : QRect(inner.left() + place, inner.top(), size, depth), m.highlight);
            };
            const qint64 range = qint64(bar->maximum) - bar->minimum;
            if (range <= 0) {
                /* Busy: five blocks going round */
                const int count = qMax(1, length / step), at = int(bar->progress / 2 % count);
                for (int i = 0; i < 5; i++)
                    block((at + i) % count * step);
                if (w)
                    QTimer::singleShot(50, w, QOverload<>::of(&QWidget::update));
            } else {
                const qint64 done = (qint64(bar->progress) - bar->minimum) * length / range;
                for (qint64 at = 0; at < done; at += step)
                    block(int(at));
            }
            return;
        }
        break;
    case CE_HeaderSection:
        p->fillRect(r, m.face);
        if (opt->state & State_Sunken)
            frame(p, r, m.shadow, m.shadow);
        else
            edge(p, r, RaisedSoft);
        return;
    case CE_Header:
        if (const auto *header = qstyleoption_cast<const QStyleOptionHeader *>(opt)) {
            p->save();
            p->setClipRect(r, Qt::IntersectClip);
            proxy()->drawControl(CE_HeaderSection, opt, p, w);
            QStyleOptionHeader part = *header;
            part.rect = proxy()->subElementRect(SE_HeaderLabel, opt, w);
            if (part.rect.isValid())
                proxy()->drawControl(CE_HeaderLabel, &part, p, w);
            if (header->sortIndicator != QStyleOptionHeader::None) {
                part.rect = proxy()->subElementRect(SE_HeaderArrow, opt, w);
                proxy()->drawPrimitive(PE_IndicatorHeaderArrow, &part, p, w);
            }
            p->restore();
            return;
        }
        break;
    case CE_HeaderLabel:
        if (const auto *header = qstyleoption_cast<const QStyleOptionHeader *>(opt)) {
            QRect text = r;
            if (opt->state & State_Sunken && !m.theme)
                text.translate(1, 1);
            const bool enabled = opt->state & State_Enabled;
            if (!header->icon.isNull()) {
                const int size = proxy()->pixelMetric(PM_SmallIconSize, opt, w);
                const Qt::Alignment at = header->text.isEmpty() ? header->iconAlignment : Qt::AlignLeft | Qt::AlignVCenter;
                header->icon.paint(p, alignedRect(opt->direction, at, QSize(size, size), text), Qt::AlignCenter,
                                   enabled ? QIcon::Normal : QIcon::Disabled);
                text = visualRect(opt->direction, text, text.adjusted(size + m.px(4), 0, 0, 0));
            }
            p->setPen(enabled ? m.buttonText : m.grayText);
            int flags = int(visualAlignment(opt->direction, header->textAlignment));
            const bool lines = header->text.contains(QLatin1Char('\n'));
            if (!lines)
                flags |= Qt::TextSingleLine;
            p->drawText(text, flags, lines ? header->text
                        : header->fontMetrics.elidedText(header->text, Qt::ElideRight, text.width() + 1));
            return;
        }
        break;
    case CE_HeaderEmptyArea:
        p->fillRect(r, m.face);
        edge(p, r, RaisedSoft);
        return;
    case CE_ScrollBarAddLine:
    case CE_ScrollBarSubLine: {
        const bool horizontal = opt->state & State_Horizontal, next = element == CE_ScrollBarAddLine;
        const bool forward = next != (horizontal && opt->direction == Qt::RightToLeft);
        bool enabled = opt->state & State_Enabled;
        if (const auto *slider = qstyleoption_cast<const QStyleOptionSlider *>(opt))
            enabled = enabled && slider->maximum > slider->minimum;
        arrowButton(p, r, horizontal ? (forward ? Qt::RightArrow : Qt::LeftArrow) : (forward ? Qt::DownArrow : Qt::UpArrow),
                    enabled, opt->state & State_Sunken);
        return;
    }
    case CE_ScrollBarAddPage:
    case CE_ScrollBarSubPage:
        p->setBrushOrigin(0, 0);
        if (opt->state & State_Sunken) {
            const QColor dark(255 - m.hilight.red(), 255 - m.hilight.green(), 255 - m.hilight.blue());
            const QColor face(255 - m.face.red(), 255 - m.face.green(), 255 - m.face.blue());
            p->fillRect(r, dither(face, dark));
        } else if (m.scrollBar == m.face) {
            p->fillRect(r, dither(m.face, m.hilight));
        } else {
            p->fillRect(r, m.scrollBar);
        }
        return;
    case CE_ScrollBarSlider:
        if (const auto *slider = qstyleoption_cast<const QStyleOptionSlider *>(opt))
            if (!(opt->state & State_Enabled) || slider->maximum <= slider->minimum) {
                QStyleOptionSlider page = *slider;
                page.state &= ~State_Sunken;
                proxy()->drawControl(CE_ScrollBarAddPage, &page, p, w);
                return;
            }
        p->fillRect(r, m.face);
        edge(p, r, Raised);
        return;
    case CE_SizeGrip: {
        /* Three ridges towards the corner */
        const bool left = opt->direction == Qt::RightToLeft;
        const int size = qMin(qMin(r.width(), r.height()), m.px(13));
        for (int d = 0; d < size; d++) {
            const QColor color = d % 4 == 3 ? m.hilight : d % 4 == 0 ? m.face : m.shadow;
            if (color == m.face)
                continue;
            for (int i = 0; i <= d; i++)
                p->fillRect(left ? r.left() + d - i : r.right() - d + i, r.bottom() - i, 1, 1, color);
        }
        return;
    }
    case CE_ToolBar:
        p->fillRect(r, m.face);
        if (const auto *bar = qobject_cast<const QToolBar *>(w))
            if (bar->isFloating())
                edge(p, r, Raised);
        return;
    case CE_Splitter:
        return;
    case CE_RubberBand: {
        QStyleOptionFocusRect focus;
        focus.QStyleOption::operator=(*opt);
        focus.backgroundColor = m.window;
        proxy()->drawPrimitive(PE_FrameFocusRect, &focus, p, w);
        return;
    }
    case CE_ShapedFrame:
        if (const auto *box = qstyleoption_cast<const QStyleOptionFrame *>(opt)) {
            if (box->frameShape == QFrame::StyledPanel || box->frameShape == QFrame::WinPanel) {
                /* A combo box's list has a thin black frame. */
                if (w && w->window()->windowType() == Qt::Popup)
                    frame(p, r, m.windowFrame, m.windowFrame);
                else
                    edge(p, r, opt->state & State_Raised ? Raised : opt->state & State_Sunken ? Sunken : Etched);
                return;
            }
        }
        break;
    case CE_ItemViewItem:
        if (const auto *item = qstyleoption_cast<const QStyleOptionViewItem *>(opt)) {
            /* The selection of a view without the focus is gray. */
            QStyleOptionViewItem copy = *item;
            if (w && w->window()->windowType() != Qt::Popup) {
                bool focus = false;
                for (const QWidget *at = QApplication::focusWidget(); at && !focus; at = at->parentWidget())
                    focus = at == w;
                copy.state.setFlag(State_Active, focus && w->isActiveWindow());
            } else {
                copy.state |= State_Active;
            }
            QProxyStyle::drawControl(element, &copy, p, w);
            return;
        }
        break;
    case CE_ComboBoxLabel:
        if (const auto *combo = qstyleoption_cast<const QStyleOptionComboBox *>(opt)) {
            if (combo->editable)
                break;
            const QRect field = proxy()->subControlRect(CC_ComboBox, combo, SC_ComboBoxEditField, w);
            const bool enabled = opt->state & State_Enabled;
            const bool selected = enabled && opt->state & State_HasFocus && !(opt->state & State_On) &&
                                  !(m.theme && m.theme->modern);
            p->save();
            p->setClipRect(field);
            QRect text = field.adjusted(1, 0, -1, 0);
            if (!combo->currentIcon.isNull()) {
                const QRect icon = visualRect(opt->direction, text, QRect(text.topLeft(), QSize(combo->iconSize.width(), text.height())));
                combo->currentIcon.paint(p, icon, Qt::AlignCenter, enabled ? QIcon::Normal : QIcon::Disabled);
                text = visualRect(opt->direction, text, text.adjusted(combo->iconSize.width() + 4, 0, 0, 0));
            }
            p->setPen(!enabled ? m.grayText : selected ? m.highlightText : opt->palette.color(QPalette::Text));
            p->drawText(text, int(visualAlignment(opt->direction, Qt::AlignLeft | Qt::AlignVCenter)) | Qt::TextSingleLine,
                        combo->fontMetrics.elidedText(combo->currentText, Qt::ElideRight, text.width() + 1));
            p->restore();
            return;
        }
        break;
    case CE_DockWidgetTitle:
        if (const auto *dock = qstyleoption_cast<const QStyleOptionDockWidget *>(opt)) {
            /* A tool window's caption */
            const bool active = w && w->isAncestorOf(QApplication::focusWidget()) && w->isActiveWindow();
            const QColor from = active ? m.activeTitle : m.inactiveTitle, to = active ? m.activeTitle2 : m.inactiveTitle2;
            const QRect bar = r.adjusted(1, 1, -1, -1);
            QLinearGradient gradient(bar.topLeft(), dock->verticalTitleBar ? bar.bottomLeft() : bar.topRight());
            gradient.setColorAt(0, from);
            gradient.setColorAt(1, to);
            if (dock->verticalTitleBar) {
                p->fillRect(bar, from);
                break;
            }
            p->fillRect(bar, gradient);
            p->save();
            QFont bold = m.caption;
            p->setFont(bold);
            p->setPen(active ? m.titleText : m.inactiveTitleText);
            const QRect text = proxy()->subElementRect(SE_DockWidgetTitleBarText, opt, w).intersected(bar).adjusted(2, 0, 0, 0);
            p->drawText(text, int(visualAlignment(opt->direction, Qt::AlignLeft | Qt::AlignVCenter)) | Qt::TextSingleLine,
                        QFontMetrics(bold).elidedText(QString(dock->title).remove(QLatin1Char('&')), Qt::ElideRight, text.width()));
            p->restore();
            return;
        }
        break;
    default:
        break;
    }
    QProxyStyle::drawControl(element, opt, p, w);
}

void ClassicStyle::drawComplexControl(ComplexControl control, const QStyleOptionComplex *opt, QPainter *p,
                                      const QWidget *w) const
{
    if (m.theme && themedComplex(control, opt, p, w))
        return;
    const QRect r = opt->rect;
    switch (control) {
    case CC_ComboBox:
        if (const auto *combo = qstyleoption_cast<const QStyleOptionComboBox *>(opt)) {
            const bool enabled = opt->state & State_Enabled;
            const QRect inside = combo->frame ? r.adjusted(2, 2, -2, -2) : r;
            if (opt->subControls & SC_ComboBoxFrame && combo->frame)
                edge(p, r, Sunken);
            p->fillRect(inside, enabled ? opt->palette.brush(QPalette::Base) : QBrush(m.face));
            if (enabled && !combo->editable && opt->state & State_HasFocus && !(opt->state & State_On)) {
                const QRect field = proxy()->subControlRect(CC_ComboBox, opt, SC_ComboBoxEditField, w);
                p->fillRect(field, m.highlight);
                QStyleOptionFocusRect focus;
                focus.QStyleOption::operator=(*opt);
                focus.rect = field;
                focus.backgroundColor = m.highlight;
                proxy()->drawPrimitive(PE_FrameFocusRect, &focus, p, w);
            }
            if (opt->subControls & SC_ComboBoxArrow)
                arrowButton(p, proxy()->subControlRect(CC_ComboBox, opt, SC_ComboBoxArrow, w), Qt::DownArrow, enabled,
                            opt->activeSubControls & SC_ComboBoxArrow && opt->state & State_Sunken);
            return;
        }
        break;
    case CC_SpinBox:
        if (const auto *spin = qstyleoption_cast<const QStyleOptionSpinBox *>(opt)) {
            const bool enabled = opt->state & State_Enabled;
            if (spin->frame && opt->subControls & SC_SpinBoxFrame)
                edge(p, r, Sunken);
            p->fillRect(spin->frame ? r.adjusted(2, 2, -2, -2) : r, enabled ? opt->palette.brush(QPalette::Base) : QBrush(m.face));
            if (spin->buttonSymbols == QAbstractSpinBox::NoButtons)
                return;
            const QRect up = proxy()->subControlRect(CC_SpinBox, opt, SC_SpinBoxUp, w);
            const QRect down = proxy()->subControlRect(CC_SpinBox, opt, SC_SpinBoxDown, w);
            p->fillRect(up.united(down).adjusted(-2, 0, 0, 0), m.face);
            const bool pressed = opt->state & State_Sunken;
            arrowButton(p, up, Qt::UpArrow, enabled && spin->stepEnabled & QAbstractSpinBox::StepUpEnabled,
                        pressed && opt->activeSubControls == SC_SpinBoxUp);
            arrowButton(p, down, Qt::DownArrow, enabled && spin->stepEnabled & QAbstractSpinBox::StepDownEnabled,
                        pressed && opt->activeSubControls == SC_SpinBoxDown);
            return;
        }
        break;
    case CC_Slider:
        if (const auto *slider = qstyleoption_cast<const QStyleOptionSlider *>(opt)) {
            const bool flat = slider->orientation == Qt::Horizontal, enabled = opt->state & State_Enabled;
            const QRect groove = proxy()->subControlRect(CC_Slider, opt, SC_SliderGroove, w);
            const QRect thumb = proxy()->subControlRect(CC_Slider, opt, SC_SliderHandle, w);
            const bool above = slider->tickPosition & QSlider::TicksAbove, below = slider->tickPosition & QSlider::TicksBelow;
            if (opt->subControls & SC_SliderGroove) {
                p->fillRect(groove, m.face);
                edge(p, groove, Sunken);
            }
            if (opt->subControls & SC_SliderTickmarks && (above || below)) {
                const int length = flat ? thumb.width() : thumb.height(), space = (flat ? r.width() : r.height()) - length;
                int step = slider->tickInterval > 0 ? slider->tickInterval : slider->pageStep;
                while (step > 0 && qint64(slider->maximum) - slider->minimum > qint64(step) * space / 2)
                    step *= 2;
                const int tick = m.px(4), gap = m.px(2);
                for (qint64 value = slider->minimum; step > 0 && value <= slider->maximum; value += step) {
                    const int at = (flat ? r.left() : r.top()) + length / 2 +
                                   sliderPositionFromValue(slider->minimum, slider->maximum, int(value), space, slider->upsideDown);
                    auto mark = [&](int across) {
                        p->fillRect(flat ? QRect(at, across, 1, tick) : QRect(across, at, tick, 1), m.dkShadow);
                    };
                    if (above)
                        mark((flat ? thumb.top() : thumb.left()) - gap - tick);
                    if (below)
                        mark((flat ? thumb.bottom() : thumb.right()) + 1 + gap);
                }
            }
            if (opt->subControls & SC_SliderHandle) {
                /* Pointed towards the ticks; (along, across) from the thumb's blunt end */
                const int length = flat ? thumb.width() : thumb.height(), depth = flat ? thumb.height() : thumb.width();
                const int middle = length / 2, point = above != below ? middle : 0;
                auto fill = [&](int along, int across, int n, int d, const QBrush &brush) {
                    const int at = above && !below ? depth - across - d : across;
                    p->fillRect(flat ? QRect(thumb.left() + along, thumb.top() + at, n, d)
                                     : QRect(thumb.left() + at, thumb.top() + along, d, n), brush);
                };
                const QBrush inside = !enabled || (opt->activeSubControls & SC_SliderHandle && opt->state & State_Sunken)
                                      ? dither(m.hilight, m.face) : QBrush(m.face);
                const int body = depth - point - 1;
                fill(0, 0, length, body, inside);
                for (int i = 0; i < point; i++)
                    fill(i + 1, body + i, length - 2 * (i + 1), 1, inside);
                if (!point) {
                    fill(0, body, length, 1, inside);
                    edge(p, thumb, RaisedSoft);
                } else {
                    const bool turned = above && !below;
                    fill(0, 0, length - 1, 1, turned ? m.dkShadow : m.hilight);
                    if (turned)
                        fill(1, 1, length - 2, 1, m.shadow);
                    fill(0, 0, 1, body, m.hilight);
                    fill(length - 1, 0, 1, body, m.dkShadow);
                    fill(length - 2, 1, 1, body - 1, m.shadow);
                    for (int i = 0; i < point; i++) {
                        fill(i + 1, body + i, 1, 1, m.hilight);
                        if (length - 3 - i > i + 1)
                            fill(length - 3 - i, body + i, 1, 1, m.shadow);
                        fill(length - 2 - i, body + i, 1, 1, m.dkShadow);
                    }
                    fill(middle, depth - 1, 1, 1, m.dkShadow);
                }
            }
            if (opt->state & State_HasFocus && opt->state & State_KeyboardFocusChange) {
                QStyleOptionFocusRect focus;
                focus.QStyleOption::operator=(*opt);
                focus.backgroundColor = m.face;
                proxy()->drawPrimitive(PE_FrameFocusRect, &focus, p, w);
            }
            return;
        }
        break;
    default:
        break;
    }
    QProxyStyle::drawComplexControl(control, opt, p, w);
}

/* ---- Sizes ---- */

int ClassicStyle::pixelMetric(PixelMetric metric, const QStyleOption *opt, const QWidget *w) const
{
    int value = 0;
    if (m.theme && themedMetric(metric, opt, w, &value))
        return value;
    switch (metric) {
    case PM_ScrollBarExtent: return m.scroll;
    case PM_ScrollBarSliderMin: return m.px(8);
    case PM_ButtonDefaultIndicator: return 0;
    case PM_ButtonMargin: return m.px(10);
    case PM_ButtonShiftHorizontal:
    case PM_ButtonShiftVertical: return 1;
    case PM_IndicatorWidth:
    case PM_IndicatorHeight:
    case PM_ExclusiveIndicatorWidth:
    case PM_ExclusiveIndicatorHeight: return m.px(13);
    case PM_CheckBoxLabelSpacing:
    case PM_RadioButtonLabelSpacing: return m.px(5);
    case PM_DefaultFrameWidth:
        if (w && w->window()->windowType() == Qt::Popup && !qobject_cast<const QMenu *>(w))
            return 1;
        return 2;
    case PM_ComboBoxFrameWidth:
    case PM_SpinBoxFrameWidth: return 2;
    case PM_MenuPanelWidth: return 3;
    case PM_MenuHMargin:
    case PM_MenuVMargin:
    case PM_MenuDesktopFrameWidth: return 0;
    case PM_MenuBarPanelWidth:
    case PM_MenuBarItemSpacing:
    case PM_MenuBarHMargin:
    case PM_MenuBarVMargin: return 0;
    case PM_MenuButtonIndicator: return m.px(12);
    case PM_TabBarBaseOverlap: return 1;
    case PM_TabBarTabHSpace: return m.px(14);
    case PM_TabBarTabVSpace: return m.px(8);
    case PM_TabBarTabShiftHorizontal: return 0;
    case PM_TabBarTabShiftVertical: return 1;
    case PM_TabBarTabOverlap: return 2;
    case PM_TabCloseIndicatorWidth:
    case PM_TabCloseIndicatorHeight: return m.px(13);
    case PM_TabBarScrollButtonWidth: return m.scroll;
    case PM_FocusFrameHMargin: return qobject_cast<const QListView *>(w) ? 0 : 1;
    case PM_TreeViewIndentation: return m.px(19);
    case PM_HeaderMargin: return m.px(6);
    case PM_HeaderGripMargin: return m.px(5);
    case PM_SmallIconSize:
    case PM_ListViewIconSize:
    case PM_ButtonIconSize:
    case PM_TabBarIconSize:
    case PM_ToolBarIconSize: return m.px(16);
    case PM_LargeIconSize:
    case PM_IconViewIconSize:
    case PM_MessageBoxIconSize: return m.px(32);
    case PM_ToolBarHandleExtent: return m.px(8);
    case PM_ToolBarSeparatorExtent: return m.px(8);
    case PM_ToolBarFrameWidth: return 1;
    case PM_ToolBarItemMargin: return 1;
    case PM_ToolBarItemSpacing: return 0;
    case PM_ToolBarExtensionExtent: return m.px(11);
    case PM_ToolTipLabelFrameWidth: return 2;
    case PM_SliderLength: return m.px(11) | 1;
    case PM_SliderControlThickness: return m.px(21);
    case PM_SliderThickness: return m.px(21);
    case PM_SliderTickmarkOffset: return m.px(6);
    case PM_SliderSpaceAvailable:
        if (const auto *slider = qstyleoption_cast<const QStyleOptionSlider *>(opt))
            return (slider->orientation == Qt::Horizontal ? opt->rect.width() : opt->rect.height()) -
                   proxy()->pixelMetric(PM_SliderLength, opt, w);
        break;
    case PM_HeaderDefaultSectionSizeVertical: return m.px(19);
    case PM_SplitterWidth: return m.px(4);
    case PM_SizeGripSize: return m.px(13);
    case PM_DockWidgetSeparatorExtent: return m.px(4);
    case PM_DockWidgetTitleMargin: return 2;
    case PM_MaximumDragDistance: return m.px(140);
    case PM_TextCursorWidth: return 1;
    default: break;
    }
    return QProxyStyle::pixelMetric(metric, opt, w);
}

int ClassicStyle::styleHint(StyleHint hint, const QStyleOption *opt, const QWidget *w, QStyleHintReturn *data) const
{
    switch (hint) {
    case SH_EtchDisabledText:
    case SH_DitherDisabledText: return 0; /* drawItemText does it */
    case SH_UnderlineShortcut: return m.underlines;
    case SH_DialogButtonLayout: return 0; /* QDialogButtonBox::WinLayout */
    case SH_DialogButtonBox_ButtonsHaveIcons: return 0;
    case SH_ComboBox_Popup: return 0;
    case SH_ComboBox_ListMouseTracking: return 1;
    case SH_ComboBox_PopupFrameStyle: return QFrame::StyledPanel | QFrame::Plain;
    case SH_Menu_SubMenuPopupDelay: return m.menuDelay;
    case SH_Menu_AllowActiveAndDisabled: return 1;
    case SH_Menu_SloppySubMenus: return 1;
    case SH_Menu_MouseTracking:
    case SH_MenuBar_MouseTracking:
    case SH_MenuBar_AltKeyNavigation: return 1;
    case SH_Menu_FlashTriggeredItem: return 0;
    case SH_ItemView_ActivateItemOnSingleClick: return 0;
    case SH_ItemView_ChangeHighlightOnFocus: return 1;
    case SH_ItemView_PaintAlternatingRowColorsForEmptyArea: return 0;
    case SH_ScrollBar_Transient: return 0;
    case SH_ScrollBar_LeftClickAbsolutePosition: return 0;
    case SH_ScrollBar_ContextMenu: return 1;
    case SH_ScrollView_FrameOnlyAroundContents: return 0;
    case SH_Widget_Animation_Duration: return 0;
    case SH_BlinkCursorWhenTextSelected: return 0;
    case SH_ToolTipLabel_Opacity: return 255;
    case SH_ToolButtonStyle: return Qt::ToolButtonIconOnly;
    case SH_Table_GridLineColor: return int(m.face.rgba());
    case SH_DrawMenuBarSeparator: return 0;
    case SH_GroupBox_TextLabelColor:
        if (m.theme)
            return int(m.theme->color("button", 4, 1, "textcolor", m.windowText).rgba());
        break;
    case SH_ToolTip_Mask:
        /* The rounded corners of Windows 7's tool tips */
        if (auto *mask = qstyleoption_cast<QStyleHintReturnMask *>(data))
            if (m.theme && m.theme->modern && opt) {
                const QRect r = opt->rect;
                mask->region = QRegion(r.adjusted(1, 0, -1, 0)) + QRegion(r.adjusted(0, 1, 0, -1));
                return 1;
            }
        break;
    default: break;
    }
    return QProxyStyle::styleHint(hint, opt, w, data);
}

QSize ClassicStyle::sizeFromContents(ContentsType type, const QStyleOption *opt, const QSize &contents,
                                     const QWidget *w) const
{
    QSize themed;
    if (m.theme && themedSize(type, opt, contents, w, &themed))
        return themed;
    switch (type) {
    case CT_PushButton:
        if (const auto *button = qstyleoption_cast<const QStyleOptionButton *>(opt)) {
            QSize size(contents.width() + m.px(14), contents.height() + m.px(10));
            if (button->features & QStyleOptionButton::HasMenu)
                size.rwidth() += m.px(12);
            if (!button->text.isEmpty())
                size = size.expandedTo(QSize(m.px(75), m.px(23)));
            return size;
        }
        break;
    case CT_LineEdit:
        return QSize(contents.width() + 4, contents.height() + m.px(6)).expandedTo(QSize(0, m.px(21)));
    case CT_ComboBox:
        return QSize(contents.width() + m.scroll + m.px(10), qMax(contents.height() + m.px(6), m.px(21)));
    case CT_SpinBox:
        return QSize(contents.width() + m.px(16), qMax(contents.height(), m.px(21)));
    case CT_MenuBarItem:
        return QSize(contents.width() + m.px(12), qMax(m.menuHeight, contents.height() + 4));
    case CT_MenuItem:
        if (const auto *item = qstyleoption_cast<const QStyleOptionMenuItem *>(opt)) {
            if (item->menuItemType == QStyleOptionMenuItem::Separator && item->text.isEmpty())
                return QSize(contents.width(), m.menuHeight / 2);
            const int icon = item->icon.isNull() ? 0 : proxy()->pixelMetric(PM_SmallIconSize, opt, w) + 2;
            const int height = QFontMetrics(item->font).height() + m.px(2);
            QSize size(contents.width() + qMax(m.px(17), item->maxIconWidth) + m.px(23),
                       qMax(qMax(height, icon), m.flatMenus ? height + m.px(2) : m.menuHeight - 1));
            if (item->text.contains(QLatin1Char('\t')))
                size.rwidth() += m.px(5);
            return size;
        }
        break;
    case CT_HeaderSection:
        return QSize(QProxyStyle::sizeFromContents(type, opt, contents, w).width(), opt->fontMetrics.height() + m.px(4));
    case CT_ItemViewItem: {
        QSize size = QProxyStyle::sizeFromContents(type, opt, contents, w);
        if (w && w->window()->windowType() != Qt::Popup)
            {
            const auto *tree = qobject_cast<const QTreeView *>(w);
            size.setHeight(qMax(size.height(), m.px(tree ? (tree->rootIsDecorated() ? 16 : 14) : 13)));
        }
        return size;
    }
    case CT_GroupBox:
        return contents + QSize(m.px(16), m.px(8));
    case CT_Slider:
        return contents;
    case CT_ToolButton:
        return contents + QSize(m.px(7), m.px(6));
    default:
        break;
    }
    return QProxyStyle::sizeFromContents(type, opt, contents, w);
}

QRect ClassicStyle::subElementRect(SubElement element, const QStyleOption *opt, const QWidget *w) const
{
    QRect themed;
    if (m.theme && themedElement(element, opt, w, &themed))
        return themed;
    const QRect r = opt->rect;
    switch (element) {
    case SE_PushButtonFocusRect: return r.adjusted(4, 4, -4, -4);
    case SE_HeaderLabel: {
        const auto *header = qstyleoption_cast<const QStyleOptionHeader *>(opt);
        const int arrow = header && header->sortIndicator != QStyleOptionHeader::None ? m.px(16) : 0;
        if (header && header->orientation == Qt::Vertical)
            return r.adjusted(m.px(4), 1, -m.px(4), -1);
        return visualRect(opt->direction, r, r.adjusted(m.px(8), 1, -m.px(4) - arrow, -1));
    }
    case SE_HeaderArrow:
        return visualRect(opt->direction, r, QRect(r.right() - m.px(15), r.top(), m.px(12), r.height()));
    case SE_LineEditContents: {
        /* Edit controls have their text one pixel above the middle. */
        const auto *box = qstyleoption_cast<const QStyleOptionFrame *>(opt);
        const int border = box ? box->lineWidth : 0;
        const int up = r.height() - 2 * border >= opt->fontMetrics.height() + 2 ? 2 : 0;
        return r.adjusted(border + 2, border, -border - 2, -border - up);
    }
    case SE_TabBarTabText:
        return QProxyStyle::subElementRect(element, opt, w).adjusted(0, -2, 0, 0);
    case SE_ProgressBarGroove:
    case SE_ProgressBarContents:
    case SE_ProgressBarLabel: return r;
    default: return QProxyStyle::subElementRect(element, opt, w);
    }
}

QRect ClassicStyle::subControlRect(ComplexControl control, const QStyleOptionComplex *opt, SubControl sub,
                                   const QWidget *w) const
{
    QRect themed;
    if (m.theme && themedSub(control, opt, sub, w, &themed))
        return themed;
    const QRect r = opt->rect;
    switch (control) {
    case CC_ComboBox:
        if (const auto *combo = qstyleoption_cast<const QStyleOptionComboBox *>(opt)) {
            const int border = combo->frame ? 2 : 0;
            const QRect inside = r.adjusted(border, border, -border, -border);
            const int button = qMin(m.scroll, inside.width());
            switch (sub) {
            case SC_ComboBoxFrame:
            case SC_ComboBoxListBoxPopup: return r;
            case SC_ComboBoxArrow:
                return visualRect(opt->direction, r, QRect(inside.right() + 1 - button, inside.top(), button, inside.height()));
            case SC_ComboBoxEditField:
                return visualRect(opt->direction, r, inside.adjusted(1, 1, -button - 1, -1));
            default: break;
            }
        }
        break;
    case CC_SpinBox:
        if (const auto *spin = qstyleoption_cast<const QStyleOptionSpinBox *>(opt)) {
            const int border = spin->frame ? 2 : 0;
            const QRect inside = r.adjusted(border, border, -border, -border);
            const bool none = spin->buttonSymbols == QAbstractSpinBox::NoButtons;
            const int button = none ? 0 : m.px(12), half = inside.height() / 2;
            switch (sub) {
            case SC_SpinBoxFrame: return r;
            case SC_SpinBoxUp:
                return none ? QRect() : visualRect(opt->direction, r, QRect(inside.right() + 1 - button, inside.top(), button, half));
            case SC_SpinBoxDown:
                return none ? QRect() : visualRect(opt->direction, r, QRect(inside.right() + 1 - button, inside.bottom() + 1 - half, button, half));
            case SC_SpinBoxEditField: return visualRect(opt->direction, r, inside.adjusted(0, 0, none ? 0 : -button - 2, 0));
            default: break;
            }
        }
        break;
    case CC_Slider:
        if (const auto *slider = qstyleoption_cast<const QStyleOptionSlider *>(opt)) {
            const bool flat = slider->orientation == Qt::Horizontal;
            const int across = flat ? r.height() : r.width(), along = flat ? r.width() : r.height();
            const int length = proxy()->pixelMetric(PM_SliderLength, opt, w);
            const int depth = qMin(across, proxy()->pixelMetric(PM_SliderControlThickness, opt, w));
            const int ticks = m.px(6);
            const bool above = slider->tickPosition & QSlider::TicksAbove, below = slider->tickPosition & QSlider::TicksBelow;
            const int from = qMax(0, (across - depth - (above + below) * ticks) / 2 + above * ticks);
            /* In the middle of the thumb's body */
            const int point = above != below ? length / 2 : 0;
            const int middle = from + (above && !below ? point : 0) + (depth - point - 2) / 2;
            if (sub == SC_SliderGroove)
                return flat ? QRect(r.left(), r.top() + middle - 1, along, 4) : QRect(r.left() + middle - 1, r.top(), 4, along);
            if (sub == SC_SliderHandle) {
                const int at = sliderPositionFromValue(slider->minimum, slider->maximum, slider->sliderPosition, along - length,
                                                       slider->upsideDown);
                return flat ? QRect(r.left() + at, r.top() + from, length, depth) : QRect(r.left() + from, r.top() + at, depth, length);
            }
        }
        break;
    case CC_GroupBox:
        if (const auto *box = qstyleoption_cast<const QStyleOptionGroupBox *>(opt)) {
            const int text = box->fontMetrics.height();
            const bool titled = !box->text.isEmpty() || box->subControls & SC_GroupBoxCheckBox;
            const int mark = box->subControls & SC_GroupBoxCheckBox ? m.px(13) : 0, gap = mark ? m.px(4) : 0;
            const int width = box->fontMetrics.size(Qt::TextShowMnemonic, box->text).width();
            const int height = titled ? qMax(text, mark) : 0, left = m.px(8);
            switch (sub) {
            case SC_GroupBoxFrame: return r.adjusted(0, titled ? height / 2 - 1 : 0, 0, 0);
            case SC_GroupBoxContents: return r.adjusted(2, titled ? height : 2, -2, -2);
            case SC_GroupBoxCheckBox:
                return visualRect(opt->direction, r, QRect(r.left() + left, r.top() + (height - mark) / 2, mark, mark));
            case SC_GroupBoxLabel:
                return visualRect(opt->direction, r, QRect(r.left() + left + mark + gap, r.top() + (height - text) / 2, width, text));
            default: break;
            }
        }
        break;
    default:
        break;
    }
    return QProxyStyle::subControlRect(control, opt, sub, w);
}

/* ---- Icons ---- */

QIcon ClassicStyle::standardIcon(StandardPixmap which, const QStyleOption *opt, const QWidget *w) const
{
    /* Windows Vista and later have them in imageres.dll (LATE), the versions before in the others. */
    static const struct { StandardPixmap which; const char *file; int id, late; } known[] = {
        { SP_MessageBoxWarning, "user32.dll", 101, 84 },
        { SP_MessageBoxQuestion, "user32.dll", 102, 99 },
        { SP_MessageBoxCritical, "user32.dll", 103, 98 },
        { SP_MessageBoxInformation, "user32.dll", 104, 81 },
        { SP_FileIcon, "shell32.dll", 1, 2 },
        { SP_DirIcon, "shell32.dll", 4, 3 },
        { SP_DirClosedIcon, "shell32.dll", 4, 3 },
        { SP_DirOpenIcon, "shell32.dll", 5, 5 },
        { SP_DriveFDIcon, "shell32.dll", 7, 28 },
        { SP_DriveHDIcon, "shell32.dll", 9, 32 },
        { SP_DriveNetIcon, "shell32.dll", 10, 33 },
        { SP_DriveCDIcon, "shell32.dll", 12, 30 },
        { SP_DriveDVDIcon, "shell32.dll", 12, 30 },
        { SP_ComputerIcon, "shell32.dll", 16, 109 },
        { SP_DesktopIcon, "shell32.dll", 35, 110 },
        { SP_TrashIcon, "shell32.dll", 32, 55 },
    };
    for (const auto &k : known) {
        if (k.which != which)
            continue;
        if (!icons.contains(which)) {
            const QString imageres = moduleFile(QStringLiteral("imageres.dll"));
            icons.insert(which, imageres.isEmpty() ? moduleIcon(moduleFile(QLatin1String(k.file)), k.id) : moduleIcon(imageres, k.late));
        }
        if (!icons.value(which).isNull())
            return icons.value(which);
    }
    return QProxyStyle::standardIcon(which, opt, w);
}

QPixmap ClassicStyle::standardPixmap(StandardPixmap which, const QStyleOption *opt, const QWidget *w) const
{
    if (which <= SP_MessageBoxQuestion && which >= SP_MessageBoxInformation) {
        const QPixmap pixmap = standardIcon(which, opt, w).pixmap(m.px(32), m.px(32));
        if (!pixmap.isNull())
            return pixmap;
    }
    return QProxyStyle::standardPixmap(which, opt, w);
}

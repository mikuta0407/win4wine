/* The controls of a visual style (theme.h): XP's Luna and Windows 7's Aero as
 * win4wine's Wine draws them. Each function here answers for a theme what the
 * one of the same kind in style.cpp answers for the classic look, or leaves
 * it to that one by returning false. */
#include "style.h"
#include "theme.h"
#include <QAbstractScrollArea>
#include <QComboBox>
#include <QMenu>
#include <QPainter>
#include <QScrollBar>
#include <QSlider>
#include <QStyleOption>
#include <QTimer>
#include <QToolBar>
#include <QTreeView>

namespace {

enum { Normal = 1, Hot, Pressed, Disabled };

int buttonState(QStyle::State state)
{
    return !(state & QStyle::State_Enabled) ? Disabled : state & QStyle::State_Sunken ? Pressed
           : state & QStyle::State_MouseOver ? Hot : Normal;
}

int editState(QStyle::State state)
{
    enum { EditFocused = 3 };
    return !(state & QStyle::State_Enabled) ? Disabled : state & QStyle::State_HasFocus ? int(EditFocused)
           : state & QStyle::State_MouseOver ? Hot : Normal;
}

bool isTextEdit(const QWidget *w)
{
    return w && (w->inherits("QTextEdit") || w->inherits("QPlainTextEdit") || w->inherits("QLineEdit"));
}

QColor background(const QStyleOption *opt, const QWidget *w)
{
    if (const auto *area = qobject_cast<const QAbstractScrollArea *>(w))
        if (const QWidget *view = area->viewport())
            return view->palette().color(view->backgroundRole());
    return opt->palette.color(QPalette::Window);
}

bool vertical(const QStyleOptionTab *t)
{
    return t->shape == QTabBar::RoundedWest || t->shape == QTabBar::RoundedEast ||
           t->shape == QTabBar::TriangularWest || t->shape == QTabBar::TriangularEast;
}

} // namespace

QColor ClassicStyle::disabledText(const QWidget *w) const
{
    if (w && (w->inherits("QPushButton") || w->inherits("QCheckBox") || w->inherits("QRadioButton")))
        return m.theme->color("button", w->inherits("QPushButton") ? 1 : w->inherits("QRadioButton") ? 2 : 3,
                              w->inherits("QPushButton") ? 4 : 4, "textcolor", m.grayText);
    return m.grayText;
}

/* An edit control's border, two pixels wide; the inside is not touched. */
void ClassicStyle::themedEdit(QPainter *p, const QRect &r, State state, const QWidget *w) const
{
    const Theme &t = *m.theme;
    if (t.has("edit", 6)) {
        int part = 6; /* EP_EDITBORDER_NOSCROLL, _HSCROLL, _VSCROLL, _HVSCROLL */
        if (const auto *area = qobject_cast<const QAbstractScrollArea *>(w))
            part += (area->horizontalScrollBar()->isVisible() ? 1 : 0) + (area->verticalScrollBar()->isVisible() ? 2 : 0);
        p->save();
        p->setClipRegion(QRegion(r).subtracted(r.adjusted(2, 2, -2, -2)), p->hasClipping() ? Qt::IntersectClip : Qt::ReplaceClip);
        t.draw(p, r, "edit", part, editState(state));
        p->restore();
        return;
    }
    const int s = state & State_Enabled ? Normal : Disabled;
    const QColor line = t.color("edit", 1, s, "bordercolor", m.shadow);
    frame(p, r, line, line);
    if (s == Disabled) {
        const QColor ring = t.color("edit", 1, s, "fillcolor", m.face);
        frame(p, r.adjusted(1, 1, -1, -1), ring, ring);
    }
}

/* ---- Drawing ---- */

bool ClassicStyle::themedPrimitive(PrimitiveElement element, const QStyleOption *opt, QPainter *p, const QWidget *w) const
{
    const Theme &t = *m.theme;
    const QRect r = opt->rect;
    const State state = opt->state;
    const bool enabled = state & State_Enabled;
    switch (element) {
    case PE_PanelButtonCommand:
        if (const auto *button = qstyleoption_cast<const QStyleOptionButton *>(opt)) {
            const bool down = state & (State_Sunken | State_On);
            if (button->features & QStyleOptionButton::Flat && !down)
                return true;
            const bool standard = button->features & QStyleOptionButton::DefaultButton ||
                                  (state & State_HasFocus && button->features & QStyleOptionButton::AutoDefaultButton);
            t.draw(p, r, "button", 1, !enabled ? Disabled : down ? Pressed : state & State_MouseOver ? Hot : standard ? 5 : Normal);
            return true;
        }
        return false;
    case PE_PanelButtonBevel:
    case PE_FrameButtonBevel:
        t.draw(p, r, "button", 1, state & State_On ? Pressed : buttonState(state));
        return true;
    case PE_PanelButtonTool:
    case PE_FrameButtonTool:
    case PE_IndicatorButtonDropDown:
        if (!(state & State_AutoRaise)) {
            t.draw(p, r, "button", 1, enabled && state & State_On ? Pressed : buttonState(state));
        } else {
            enum { Checked = 5, HotChecked };
            const int s = buttonState(state);
            t.draw(p, r, "toolbar", 1, state & State_On && s < Pressed ? (s == Hot ? HotChecked : Checked) : s);
        }
        return true;
    case PE_IndicatorCheckBox:
    case PE_IndicatorItemViewItemCheck:
        t.draw(p, r, "button", 3, buttonState(state) + (state & State_NoChange ? 8 : state & State_On ? 4 : 0));
        return true;
    case PE_IndicatorRadioButton:
        t.draw(p, r, "button", 2, buttonState(state) + (state & State_On ? 4 : 0));
        return true;
    case PE_Frame:
    case PE_FrameLineEdit: {
        if (state & State_Raised)
            return false;
        if (isTextEdit(w) || element == PE_FrameLineEdit) {
            if (element == PE_Frame) {
                const QColor back = background(opt, w);
                frame(p, r.adjusted(1, 1, -1, -1), back, back);
            }
            themedEdit(p, r, state, w);
            return true;
        }
        const QColor line = t.color(w && w->inherits("QTreeView") ? "treeview" : "listbox", 0, 0, "bordercolor", m.shadow);
        const QColor back = background(opt, w);
        frame(p, r, line, line);
        frame(p, r.adjusted(1, 1, -1, -1), back, back);
        return true;
    }
    case PE_FrameGroupBox:
        if (const auto *box = qstyleoption_cast<const QStyleOptionFrame *>(opt))
            if (box->features & QStyleOptionFrame::Flat) {
                p->save();
                p->setClipRect(r.left(), r.top(), r.width(), 1, Qt::IntersectClip);
                t.draw(p, r.adjusted(-8, 0, 8, 0), "button", 4, enabled ? 1 : 2);
                p->restore();
                return true;
            }
        t.draw(p, r, "button", 4, enabled ? 1 : 2);
        return true;
    case PE_PanelMenu:
        p->fillRect(r, m.menu);
        if (t.has("menu", 9))
            t.draw(p, r, "menu", 9);
        return true;
    case PE_FrameMenu:
        if (t.has("menu", 10)) {
            t.draw(p, r, "menu", 10);
        } else {
            frame(p, r, m.shadow, m.shadow);
            for (int i = 1; i < 3; i++)
                frame(p, r.adjusted(i, i, -i, -i), m.menu, m.menu);
        }
        return true;
    case PE_FrameTabWidget:
        t.draw(p, r, "tab", 9);
        return true;
    case PE_FrameStatusBarItem:
        t.draw(p, r, "status", 1);
        return true;
    case PE_PanelStatusBar:
        t.draw(p, r, "status", 0);
        return true;
    case PE_PanelTipLabel:
        if (!t.modern)
            return false;
        t.draw(p, r, "tooltip", 1);
        return true;
    case PE_IndicatorHeaderArrow:
        if (const auto *header = qstyleoption_cast<const QStyleOptionHeader *>(opt)) {
            if (!t.modern || header->sortIndicator == QStyleOptionHeader::None)
                return false;
            t.draw(p, r, "header", 4, header->sortIndicator == QStyleOptionHeader::SortUp ? 1 : 2);
            return true;
        }
        return false;
    case PE_IndicatorToolBarHandle:
        if (!t.has("rebar", state & State_Horizontal ? 1 : 2))
            return false;
        if (state & State_Horizontal)
            t.draw(p, r.adjusted(1, 2, -1, -2), "rebar", 1);
        else
            t.draw(p, r.adjusted(2, 1, -2, -1), "rebar", 2);
        return true;
    case PE_IndicatorToolBarSeparator:
        if (!t.has("toolbar", state & State_Horizontal ? 5 : 6))
            return false;
        t.draw(p, r, "toolbar", state & State_Horizontal ? 5 : 6);
        return true;
    case PE_IndicatorTabClose: {
        const int size = qMin(m.px(14), qMin(r.width(), r.height()));
        const QRect box = alignedRect(Qt::LeftToRight, Qt::AlignCenter, QSize(size, size), r);
        if (buttonState(state) == Hot || buttonState(state) == Pressed)
            t.draw(p, box, "toolbar", 1, buttonState(state));
        const int x = box.left() + (size - 7) / 2, y = box.top() + (size - 6) / 2;
        for (int i = 0; i < 6; i++) {
            p->fillRect(x + i, y + i, 2, 1, enabled ? m.buttonText : m.grayText);
            p->fillRect(x + 5 - i, y + i, 2, 1, enabled ? m.buttonText : m.grayText);
        }
        return true;
    }
    default:
        return false;
    }
}

/* Windows 7's menu, by the rules of win4wine's patch for menus with the theme's parts */
void ClassicStyle::modernMenuItem(const QStyleOptionMenuItem *item, QPainter *p, const QWidget *w) const
{
    enum { CheckMark = 1, CheckDisabled, Bullet, BulletDisabled };
    const Theme &t = *m.theme;
    const QRect r = item->rect;
    const bool enabled = item->state & State_Enabled, hot = item->state & State_Selected;
    auto place = [&](const QRect &box) { return visualRect(item->direction, r, box); };
    const QMargins mark = t.margins("menu", 11, 0, "contentmargins"), cell = t.margins("menu", 12, 0, "contentmargins");
    const int gutter = menuGutter(item);
    p->fillRect(r, m.menu);
    t.draw(p, r, "menu", 9);
    p->save();
    if (item->direction == Qt::RightToLeft) {
        p->translate(2 * r.left() + r.width(), 0);
        p->scale(-1, 1);
    }
    t.draw(p, QRect(r.left(), r.top(), gutter, r.height()), "menu", 13);
    p->restore();
    if (item->menuItemType == QStyleOptionMenuItem::Separator) {
        const int height = t.size("menu", 15).height();
        t.draw(p, place(QRect(r.left() + gutter, r.top() + (r.height() - height) / 2, r.width() - gutter, height)), "menu", 15);
        if (!item->text.isEmpty()) {
            p->save();
            QFont bold = item->font;
            bold.setBold(true);
            p->setFont(bold);
            p->fillRect(r, m.menu);
            p->setPen(m.menuText);
            p->drawText(place(r.adjusted(gutter + 4, 0, 0, 0)), int(visualAlignment(item->direction, Qt::AlignLeft | Qt::AlignVCenter)) |
                        Qt::TextSingleLine, item->text);
            p->restore();
        }
        return;
    }
    const int state = hot ? (enabled ? 2 : 4) : enabled ? 1 : 3;
    t.draw(p, r, "menu", 14, state);
    const QSize glyph = t.size("menu", 11);
    const int side = gutter - cell.left() - cell.right();
    const QRect box = place(QRect(r.left() + cell.left(), r.top(), side, r.height()));
    const bool on = item->checkType != QStyleOptionMenuItem::NotCheckable && item->checked;
    if (!item->icon.isNull()) {
        const int size = proxy()->pixelMetric(PM_SmallIconSize, item, w);
        if (on)
            t.draw(p, box, "menu", 12, 3);
        item->icon.paint(p, alignedRect(Qt::LeftToRight, Qt::AlignCenter, QSize(size, size), box), Qt::AlignCenter,
                         enabled ? QIcon::Normal : QIcon::Disabled, on ? QIcon::On : QIcon::Off);
    } else if (on) {
        const bool dot = item->checkType == QStyleOptionMenuItem::Exclusive;
        t.draw(p, box, "menu", 12, enabled ? 2 : 1);
        t.draw(p, alignedRect(Qt::LeftToRight, Qt::AlignCenter, glyph, box), "menu", 11,
               dot ? (enabled ? Bullet : BulletDisabled) : enabled ? CheckMark : CheckDisabled);
    }
    Q_UNUSED(mark);
    p->save();
    p->setFont(item->font);
    p->setPen(t.color("menu", 14, state, "textcolor", enabled ? m.menuText : m.grayText));
    QRect text = r.adjusted(gutter + t.number("menu", 9, 0, "bordersize", 4), 0, -m.px(19), 0);
    const int flags = int(visualAlignment(item->direction, Qt::AlignLeft | Qt::AlignVCenter)) | Qt::TextSingleLine |
                      Qt::TextDontClip | (m.underlines ? Qt::TextShowMnemonic : Qt::TextHideMnemonic);
    const int tabAt = int(item->text.indexOf(QLatin1Char('\t')));
    p->drawText(place(text), flags, tabAt < 0 ? item->text : item->text.left(tabAt));
    if (tabAt >= 0) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const int width = item->reservedShortcutWidth;
#else
        const int width = item->tabWidth;
#endif
        text.setLeft(text.right() + 1 - width);
        p->drawText(place(text), flags, item->text.mid(tabAt + 1));
    }
    p->restore();
    if (item->menuItemType == QStyleOptionMenuItem::SubMenu) {
        const QSize size = t.size("menu", 16);
        const int right = t.margins("menu", 16, 0, "contentmargins").right();
        const QRect at(r.right() + 1 - right - size.width(), r.top() + (r.height() - size.height()) / 2, size.width(), size.height());
        p->save();
        if (item->direction == Qt::RightToLeft) {
            p->translate(2 * r.left() + r.width(), 0);
            p->scale(-1, 1);
        }
        t.draw(p, at, "menu", 16, enabled ? 1 : 2);
        p->restore();
    }
}

int ClassicStyle::menuGutter(const QStyleOptionMenuItem *item) const
{
    const Theme &t = *m.theme;
    const QMargins mark = t.margins("menu", 11, 0, "contentmargins"), cell = t.margins("menu", 12, 0, "contentmargins");
    return qMax(t.size("menu", 11).width() + mark.left() + mark.right(), item->maxIconWidth) + cell.left() + cell.right();
}

void ClassicStyle::themedTab(const QStyleOptionTab *o, QPainter *p) const
{
    enum { TabSelected = 3, TabDisabled, Middle = 0, LeftEdge, RightEdge, BothEdges };
    const Theme &t = *m.theme;
    const bool selected = o->state & State_Selected, upright = vertical(o);
    const bool first = o->position == QStyleOptionTab::Beginning || o->position == QStyleOptionTab::OnlyOneTab;
    const bool last = o->position == QStyleOptionTab::End || o->position == QStyleOptionTab::OnlyOneTab;
    const bool far = o->shape == QTabBar::RoundedSouth || o->shape == QTabBar::TriangularSouth ||
                     o->shape == QTabBar::RoundedEast || o->shape == QTabBar::TriangularEast;
    const QRect r = o->rect;
    const int length = upright ? r.height() : r.width(), depth = upright ? r.width() : r.height();
    /* The theme has tabs on top: draw one there and turn it. */
    QRect tab(0, 0, length, depth);
    if (selected)
        tab.adjust(first ? 0 : -2, 0, last ? 0 : 2, 0);
    else
        tab.adjust(first ? 2 : 0, 2, last ? -3 : 0, -1);
    const int edge = first && last ? BothEdges : first ? LeftEdge : Middle;
    p->save();
    QTransform turn;
    if (upright)
        turn = QTransform(0, 1, far ? -1 : 1, 0, far ? r.right() + 1 : r.left(), r.top());
    else
        turn = QTransform(1, 0, 0, far ? -1 : 1, r.left(), far ? r.bottom() + 1 : r.top());
    p->setTransform(turn, true);
    t.draw(p, tab, "tab", (selected ? 5 : 1) + edge,
           selected ? int(TabSelected) : !(o->state & State_Enabled) ? int(TabDisabled) : o->state & State_MouseOver ? Hot : Normal);
    p->restore();
}

bool ClassicStyle::themedControl(ControlElement element, const QStyleOption *opt, QPainter *p, const QWidget *w) const
{
    const Theme &t = *m.theme;
    const QRect r = opt->rect;
    const State state = opt->state;
    const bool enabled = state & State_Enabled;
    /* The whole menu bar's background, seen through R */
    auto menuBar = [&] {
        if (!t.has("menu", 7)) {
            p->fillRect(r, m.menuBar);
            return;
        }
        p->save();
        p->setClipRect(r, Qt::IntersectClip);
        t.draw(p, w ? QRect(0, 0, w->width(), w->height()) : r, "menu", 7, !w || w->isActiveWindow() ? 1 : 2);
        p->restore();
    };
    switch (element) {
    case CE_MenuItem:
        if (const auto *item = qstyleoption_cast<const QStyleOptionMenuItem *>(opt))
            if (t.has("menu", 14)) {
                modernMenuItem(item, p, w);
                return true;
            }
        return false;
    case CE_MenuEmptyArea:
    case CE_MenuHMargin:
    case CE_MenuVMargin:
        p->fillRect(r, m.menu);
        if (t.has("menu", 9))
            t.draw(p, r, "menu", 9);
        return true;
    case CE_MenuBarEmptyArea:
        menuBar();
        return true;
    case CE_MenuBarItem:
        if (const auto *item = qstyleoption_cast<const QStyleOptionMenuItem *>(opt)) {
            const bool hot = state & State_Selected && enabled;
            menuBar();
            QColor text = !enabled ? m.grayText : hot ? m.highlightText : m.menuText;
            if (t.has("menu", 8)) {
                const int s = !enabled ? 4 : !hot ? 1 : state & State_Sunken ? 3 : 2;
                t.draw(p, r, "menu", 8, s);
                text = t.color("menu", 8, s, "textcolor", m.menuText);
            } else if (hot) {
                p->fillRect(r, m.menuHilight);
            }
            if (!item->icon.isNull()) {
                const int size = proxy()->pixelMetric(PM_SmallIconSize, opt, w);
                item->icon.paint(p, alignedRect(Qt::LeftToRight, Qt::AlignCenter, QSize(size, size), r), Qt::AlignCenter,
                                 enabled ? QIcon::Normal : QIcon::Disabled);
                return true;
            }
            const QPen pen = p->pen();
            p->setPen(text);
            p->drawText(r, Qt::AlignCenter | Qt::TextSingleLine | Qt::TextDontClip |
                        (m.underlines ? Qt::TextShowMnemonic : Qt::TextHideMnemonic), item->text);
            p->setPen(pen);
            return true;
        }
        return false;
    case CE_TabBarTabShape:
        if (const auto *tab = qstyleoption_cast<const QStyleOptionTab *>(opt)) {
            themedTab(tab, p);
            return true;
        }
        return false;
    case CE_ProgressBarLabel:
        if (const auto *bar = qstyleoption_cast<const QStyleOptionProgressBar *>(opt)) {
            p->setPen(enabled ? m.windowText : m.grayText);
            p->drawText(r, Qt::AlignCenter | Qt::TextSingleLine, bar->text);
            return true;
        }
        return false;
    case CE_ProgressBarGroove:
    case CE_ProgressBarContents:
        if (const auto *bar = qstyleoption_cast<const QStyleOptionProgressBar *>(opt)) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            const bool upright = !(state & State_Horizontal);
#else
            const bool upright = bar->orientation == Qt::Vertical;
#endif
            const bool smooth = t.has("progress", 5);
            if (element == CE_ProgressBarGroove) {
                t.draw(p, r, "progress", (smooth ? 11 : 1) + upright);
                return true;
            }
            const bool reverse = upright != bar->invertedAppearance ? upright || bar->invertedAppearance
                                                                    : opt->direction == Qt::RightToLeft && !upright;
            const QRect inner = smooth ? r : upright ? r.adjusted(3, 4, -3, -4) : r.adjusted(4, 3, -4, -3);
            const int length = upright ? inner.height() : inner.width(), depth = upright ? inner.width() : inner.height();
            auto part = [&](int from, int size) {
                const int at = reverse ? length - from - size : from;
                return upright ? QRect(inner.left(), inner.top() + at, depth, size) : QRect(inner.left() + at, inner.top(), size, depth);
            };
            const qint64 range = qint64(bar->maximum) - bar->minimum;
            const int done = range > 0 ? int((qint64(bar->progress) - bar->minimum) * length / range) : 0;
            if (range <= 0 && w)
                QTimer::singleShot(smooth ? 33 : 50, w, QOverload<>::of(&QWidget::update));
            if (smooth && range > 0) {
                t.draw(p, part(0, done), "progress", 5 + upright);
            } else if (smooth) {
                /* Busy: a light going round */
                const int size = qMax(1, t.size("progress", 8 + 2 * upright).width());
                const int at = int(bar->progress * 4ll % (length + size)) - size;
                p->save();
                p->setClipRect(inner, Qt::IntersectClip);
                t.draw(p, part(at, size), "progress", upright ? 10 : 8);
                p->restore();
            } else {
                const int chunk = qBound(1, t.number("progress", 0, 0, "progresschunksize", 6), 1000);
                const int step = chunk + qBound(0, t.number("progress", 0, 0, "progressspacesize", 2), 1000);
                p->save();
                p->setClipRect(inner, Qt::IntersectClip);
                if (range > 0) {
                    for (int at = 0; at < done; at += step)
                        t.draw(p, part(at, chunk), "progress", 3 + upright);
                } else {
                    const int count = qMax(1, (length + step - 1) / step), first = int(bar->progress / 2 % count);
                    for (int i = 0; i < 5; i++)
                        t.draw(p, part((first + i) % count * step, chunk), "progress", 3 + upright);
                }
                p->restore();
            }
            return true;
        }
        return false;
    case CE_HeaderSection: {
        int s = state & State_Sunken ? Pressed : state & State_MouseOver && enabled ? Hot : Normal;
        const auto *header = qstyleoption_cast<const QStyleOptionHeader *>(opt);
        if (t.modern && header && header->sortIndicator != QStyleOptionHeader::None)
            s += 3;
        t.draw(p, r, "header", 1, s);
        return true;
    }
    case CE_HeaderEmptyArea:
        t.draw(p, r, "header", 0);
        return true;
    case CE_ScrollBarAddLine:
    case CE_ScrollBarSubLine: {
        const bool horizontal = state & State_Horizontal, next = element == CE_ScrollBarAddLine;
        const bool forward = next != (horizontal && opt->direction == Qt::RightToLeft);
        const auto *slider = qstyleoption_cast<const QStyleOptionSlider *>(opt);
        const int kind = (horizontal ? 2 : 0) + forward; /* up, down, left, right */
        int s = !enabled || (slider && slider->maximum <= slider->minimum) ? Disabled : buttonState(state);
        if (s == Normal && t.modern && w && w->underMouse())
            s = 17 + kind;
        else
            s += 4 * kind;
        t.draw(p, r, "scrollbar", 1, s);
        return true;
    }
    case CE_ScrollBarAddPage:
    case CE_ScrollBarSubPage: {
        const bool horizontal = state & State_Horizontal;
        const auto *slider = qstyleoption_cast<const QStyleOptionSlider *>(opt);
        const bool off = !enabled || (slider && slider->maximum <= slider->minimum);
        const int part = (horizontal ? 4 : 6) + (element == CE_ScrollBarSubPage);
        t.draw(p, r, "scrollbar", part, off ? Disabled : buttonState(state));
        return true;
    }
    case CE_ScrollBarSlider: {
        const bool horizontal = state & State_Horizontal;
        const auto *slider = qstyleoption_cast<const QStyleOptionSlider *>(opt);
        if (!enabled || (slider && slider->maximum <= slider->minimum)) {
            t.draw(p, r, "scrollbar", horizontal ? 4 : 6, Disabled);
            return true;
        }
        int s = buttonState(state);
        if (s == Normal && t.modern && w && w->underMouse())
            s = 5;
        t.draw(p, r, "scrollbar", horizontal ? 2 : 3, s);
        const QSize grip = t.size("scrollbar", horizontal ? 8 : 9);
        if (t.has("scrollbar", horizontal ? 8 : 9) && grip.width() + (horizontal ? 4 : 0) <= r.width() && grip.height() + (horizontal ? 0 : 4) <= r.height())
            t.draw(p, r, "scrollbar", horizontal ? 8 : 9, s);
        return true;
    }
    case CE_SizeGrip:
        if (!t.has("status", 3))
            return false;
        t.draw(p, r, "status", 3, opt->direction == Qt::RightToLeft ? 2 : 1);
        return true;
    case CE_ToolBar: {
        const auto *bar = qobject_cast<const QToolBar *>(w);
        if (bar && bar->isFloating())
            return false;
        p->fillRect(r, m.face);
        if (!bar || bar->orientation() == Qt::Horizontal)
            t.draw(p, r, "rebar", 0);
        return true;
    }
    case CE_ShapedFrame:
        if (const auto *box = qstyleoption_cast<const QStyleOptionFrame *>(opt)) {
            if (box->frameShape != QFrame::StyledPanel && box->frameShape != QFrame::WinPanel)
                return false;
            if (w && w->window()->windowType() == Qt::Popup)
                return false;
            if (state & State_Sunken || qobject_cast<const QAbstractScrollArea *>(w))
                themedPrimitive(PE_Frame, opt, p, w);
            else if (state & State_Raised)
                return false;
            else
                t.draw(p, r, "button", 4);
            return true;
        }
        return false;
    default:
        return false;
    }
}

bool ClassicStyle::themedComplex(ComplexControl control, const QStyleOptionComplex *opt, QPainter *p, const QWidget *w) const
{
    const Theme &t = *m.theme;
    const QRect r = opt->rect;
    const State state = opt->state;
    const bool enabled = state & State_Enabled;
    switch (control) {
    case CC_ComboBox:
        if (const auto *combo = qstyleoption_cast<const QStyleOptionComboBox *>(opt)) {
            const QRect button = subControlRect(CC_ComboBox, opt, SC_ComboBoxArrow, w);
            const bool open = state & State_On || (opt->activeSubControls & SC_ComboBoxArrow && state & State_Sunken);
            const int s = !enabled ? Disabled : open ? Pressed : state & State_MouseOver ? Hot : Normal;
            const QBrush inside = enabled ? opt->palette.brush(QPalette::Base) : QBrush(m.face);
            if (t.has("combobox", 5) && !combo->editable) {
                /* One button with an arrow on it */
                t.draw(p, r, "combobox", 5, s);
                t.draw(p, button, "combobox", 6, enabled ? Normal : Disabled);
                if (enabled && state & State_HasFocus && !(state & State_On)) {
                    QStyleOptionFocusRect focus;
                    focus.QStyleOption::operator=(*opt);
                    focus.rect = QRect(QPoint(r.left() + 3, r.top() + 3), QPoint(button.left() - 4, r.bottom() - 3));
                    focus.rect = visualRect(opt->direction, r, focus.rect);
                    focus.backgroundColor = m.face;
                    proxy()->drawPrimitive(PE_FrameFocusRect, &focus, p, w);
                }
                return true;
            }
            if (combo->frame && opt->subControls & SC_ComboBoxFrame) {
                const QColor line = t.color("combobox", 0, enabled ? Normal : Disabled, "bordercolor", m.shadow);
                p->fillRect(r, line);
                p->fillRect(r.adjusted(1, 1, -1, -1), enabled ? inside : QBrush(t.color("combobox", 0, Disabled, "fillcolor", m.face)));
                if (!enabled)
                    p->fillRect(visualRect(opt->direction, r, QRect(QPoint(r.left() + 3, r.top() + 3),
                                                                    QPoint(r.right() - 1 - button.width() - 2, r.bottom() - 3))), m.face);
            } else {
                p->fillRect(r, inside);
            }
            if (!combo->editable && enabled && state & State_HasFocus && !(state & State_On)) {
                QStyleOptionFocusRect focus;
                focus.QStyleOption::operator=(*opt);
                focus.rect = proxy()->subControlRect(CC_ComboBox, opt, SC_ComboBoxEditField, w);
                focus.backgroundColor = m.highlight;
                p->fillRect(focus.rect, m.highlight);
                proxy()->drawPrimitive(PE_FrameFocusRect, &focus, p, w);
            }
            if (opt->subControls & SC_ComboBoxArrow)
                t.draw(p, button, "combobox", 1, combo->editable && s == Hot && !(opt->activeSubControls & SC_ComboBoxArrow) ? int(Normal) : s);
            return true;
        }
        return false;
    case CC_SpinBox:
        if (const auto *spin = qstyleoption_cast<const QStyleOptionSpinBox *>(opt)) {
            p->fillRect(spin->frame ? r.adjusted(1, 1, -1, -1) : r, enabled ? opt->palette.brush(QPalette::Base) : QBrush(m.face));
            if (spin->frame && opt->subControls & SC_SpinBoxFrame) {
                if (enabled && t.modern) {
                    const QColor line = t.color("edit", 0, 0, "bordercolor", m.shadow);
                    frame(p, r, line, line);
                } else {
                    themedEdit(p, r, state, w);
                }
            }
            if (spin->buttonSymbols == QAbstractSpinBox::NoButtons)
                return true;
            for (SubControl sub : { SC_SpinBoxUp, SC_SpinBoxDown }) {
                const bool up = sub == SC_SpinBoxUp, active = opt->activeSubControls == sub;
                const bool can = enabled && spin->stepEnabled & (up ? QAbstractSpinBox::StepUpEnabled : QAbstractSpinBox::StepDownEnabled);
                t.draw(p, proxy()->subControlRect(CC_SpinBox, opt, sub, w), "spin", up ? 1 : 2,
                       !can ? Disabled : !active ? Normal : state & State_Sunken ? Pressed : state & State_MouseOver ? Hot : Normal);
            }
            return true;
        }
        return false;
    case CC_Slider:
        if (const auto *slider = qstyleoption_cast<const QStyleOptionSlider *>(opt)) {
            enum { ThumbFocused = 4, ThumbDisabled };
            const bool flat = slider->orientation == Qt::Horizontal;
            const QRect groove = proxy()->subControlRect(CC_Slider, opt, SC_SliderGroove, w);
            const QRect thumb = proxy()->subControlRect(CC_Slider, opt, SC_SliderHandle, w);
            const bool above = slider->tickPosition & QSlider::TicksAbove, below = slider->tickPosition & QSlider::TicksBelow;
            const int length = flat ? thumb.width() : thumb.height(), space = (flat ? groove.width() : groove.height()) - length;
            if (opt->subControls & SC_SliderGroove)
                t.draw(p, groove, "trackbar", flat ? 1 : 2);
            if (opt->subControls & SC_SliderTickmarks && (above || below)) {
                int step = slider->tickInterval > 0 ? slider->tickInterval : slider->pageStep;
                while (step > 0 && qint64(slider->maximum) - slider->minimum > qint64(step) * space / 2)
                    step *= 2;
                const QColor color = t.color("trackbar", flat ? 9 : 10, 1, "color", m.dkShadow);
                const int tick = m.px(4), gap = t.modern ? 1 : 2;
                for (qint64 value = slider->minimum; step > 0 && value <= slider->maximum; value += step) {
                    const int at = (flat ? groove.left() : groove.top()) + length / 2 +
                                   sliderPositionFromValue(slider->minimum, slider->maximum, int(value), space, slider->upsideDown);
                    auto mark = [&](int across) {
                        p->fillRect(flat ? QRect(at, across, 1, tick) : QRect(across, at, tick, 1), color);
                    };
                    if (above)
                        mark((flat ? thumb.top() : thumb.left()) - gap - tick);
                    if (below)
                        mark((flat ? thumb.bottom() : thumb.right()) + 1 + gap);
                }
            }
            if (opt->subControls & SC_SliderHandle) {
                const bool active = opt->activeSubControls & SC_SliderHandle;
                const int s = !enabled ? int(ThumbDisabled) : active && state & State_Sunken ? int(Pressed)
                              : active && state & State_MouseOver ? int(Hot) : state & State_HasFocus ? int(ThumbFocused) : int(Normal);
                t.draw(p, thumb, "trackbar", (flat ? 3 : 6) + (above == below ? 0 : flat == below ? (flat ? 1 : 1) : 2), s);
            }
            if (state & State_HasFocus && state & State_KeyboardFocusChange) {
                QStyleOptionFocusRect focus;
                focus.QStyleOption::operator=(*opt);
                focus.backgroundColor = m.face;
                proxy()->drawPrimitive(PE_FrameFocusRect, &focus, p, w);
            }
            return true;
        }
        return false;
    default:
        return false;
    }
}

/* ---- Sizes ---- */

bool ClassicStyle::themedMetric(PixelMetric metric, const QStyleOption *opt, const QWidget *w, int *value) const
{
    const Theme &t = *m.theme;
    const auto *slider = qstyleoption_cast<const QStyleOptionSlider *>(opt);
    switch (metric) {
    case PM_ButtonShiftHorizontal:
    case PM_ButtonShiftVertical: *value = 0; return true;
    case PM_IndicatorWidth:
    case PM_IndicatorHeight: *value = qMax(9, t.size("button", 3).width()); return true;
    case PM_ExclusiveIndicatorWidth:
    case PM_ExclusiveIndicatorHeight: *value = qMax(9, t.size("button", 2).width()); return true;
    case PM_SliderLength:
    case PM_SliderControlThickness:
    case PM_SliderThickness: {
        /* The pointed thumb is as long and as deep as the plain one in Windows' own themes. */
        const bool upright = slider && slider->orientation == Qt::Vertical;
        const QSize size = t.size("trackbar", upright ? 8 : 4);
        if (size.isEmpty())
            return false;
        *value = (metric == PM_SliderLength) != upright ? size.width() : size.height();
        return true;
    }
    case PM_SliderSpaceAvailable:
        if (!slider)
            return false;
        *value = (slider->orientation == Qt::Horizontal ? opt->rect.width() : opt->rect.height()) -
                 2 * proxy()->pixelMetric(PM_SliderLength, opt, w) - 2 * m.px(3) + 1;
        return true;
    case PM_CheckBoxLabelSpacing:
    case PM_RadioButtonLabelSpacing: *value = m.px(4); return true;
    case PM_TabBarTabHSpace: {
        /* The selected tab is wider than its place: the first and the last one have room for that. */
        const auto *tab = qstyleoption_cast<const QStyleOptionTab *>(opt);
        const bool only = tab && tab->position == QStyleOptionTab::OnlyOneTab;
        *value = m.px(12) + (only ? 4 : tab && tab->position != QStyleOptionTab::Middle ? 2 : 0);
        return true;
    }
    case PM_ToolBarHandleExtent: *value = m.px(t.modern ? 9 : 7); return true;
    case PM_FocusFrameHMargin: *value = 1; return true;
    case PM_SplitterWidth: *value = m.px(4); return true;
    default: break;
    }
    Q_UNUSED(w);
    return false;
}

bool ClassicStyle::themedSize(ContentsType type, const QStyleOption *opt, const QSize &contents, const QWidget *w, QSize *size) const
{
    const Theme &t = *m.theme;
    switch (type) {
    case CT_MenuBarItem:
        *size = QSize(contents.width() + m.px(t.modern ? 14 : 12), qMax(m.px(19), contents.height() + 4));
        return true;
    case CT_MenuItem:
        if (const auto *item = qstyleoption_cast<const QStyleOptionMenuItem *>(opt)) {
            if (!t.has("menu", 14))
                return false;
            const QMargins line = t.margins("menu", 14, 0, "contentmargins"), mark = t.margins("menu", 11, 0, "contentmargins");
            if (item->menuItemType == QStyleOptionMenuItem::Separator && item->text.isEmpty()) {
                *size = QSize(contents.width(), t.size("menu", 15).height() + line.top() + line.bottom());
                return true;
            }
            const int icon = item->icon.isNull() ? 0 : proxy()->pixelMetric(PM_SmallIconSize, opt, w) + 4;
            const int text = QFontMetrics(item->font).height() + line.top() + line.bottom();
            const int cell = t.size("menu", 11).height() + mark.top() + mark.bottom();
            *size = QSize(contents.width() + menuGutter(item) + t.number("menu", 9, 0, "bordersize", 4) + m.px(19),
                          qMax(qMax(text, cell), icon));
            /* The shortcuts' column starts 33 pixels after the longest text. */
            bool shortcuts = item->text.contains(QLatin1Char('\t'));
            if (const auto *menu = qobject_cast<const QMenu *>(w))
                for (const QAction *action : menu->actions())
                    shortcuts = shortcuts || !action->shortcut().isEmpty() || action->text().contains(QLatin1Char('\t'));
            if (shortcuts)
                size->rwidth() += m.px(33);
            return true;
        }
        return false;
    case CT_ComboBox:
        *size = QSize(contents.width() + m.scroll + m.px(10), qMax(contents.height() + m.px(6), m.px(t.modern ? 23 : 21)));
        return true;
    case CT_ItemViewItem: {
        *size = QProxyStyle::sizeFromContents(type, opt, contents, w);
        const auto *tree = qobject_cast<const QTreeView *>(w);
        const int line = opt->fontMetrics.height() - (t.modern && m.dpi == 96);
        if (size->height() <= opt->fontMetrics.height()) /* nothing taller than the text */
            size->setHeight(!tree ? line : tree->rootIsDecorated() ? qMax(line, m.px(t.modern ? 18 : 16)) : line + m.px(t.modern ? 4 : 1));
        return true;
    }
    case CT_HeaderSection:
        *size = QSize(QProxyStyle::sizeFromContents(type, opt, contents, w).width(),
                      t.modern ? qMax(m.px(24), opt->fontMetrics.height() + m.px(8)) : opt->fontMetrics.height() + m.px(7));
        return true;
    default:
        return false;
    }
}

bool ClassicStyle::themedElement(SubElement element, const QStyleOption *opt, const QWidget *w, QRect *rect) const
{
    const Theme &t = *m.theme;
    const QRect r = opt->rect;
    Q_UNUSED(w);
    switch (element) {
    case SE_HeaderArrow:
        if (!t.modern)
            return false;
        *rect = QRect(r.left() + (r.width() - t.size("header", 4).width()) / 2, r.top(), t.size("header", 4).width(), t.size("header", 4).height());
        return true;
    case SE_HeaderLabel: {
        const auto *header = qstyleoption_cast<const QStyleOptionHeader *>(opt);
        if (!header || header->orientation == Qt::Vertical)
            return false;
        const int arrow = !t.modern && header->sortIndicator != QStyleOptionHeader::None ? m.px(16) : 0;
        *rect = visualRect(opt->direction, r, r.adjusted(m.px(t.modern ? 7 : 9), 0, -m.px(4) - arrow, t.modern ? -4 : -3));
        return true;
    }
    case SE_CheckBoxIndicator:
    case SE_RadioButtonIndicator:
    case SE_CheckBoxContents:
    case SE_RadioButtonContents: {
        const bool check = element == SE_CheckBoxIndicator || element == SE_CheckBoxContents;
        const int side = proxy()->pixelMetric(check ? PM_IndicatorWidth : PM_ExclusiveIndicatorWidth, opt, w);
        const int up = t.modern && r.height() > side + 2;
        if (element == SE_CheckBoxIndicator || element == SE_RadioButtonIndicator)
            *rect = QRect(r.left(), r.top() + (r.height() - side) / 2 - up, side, side);
        else
            *rect = r.adjusted(side + m.px(4), -1, 0, t.modern ? -1 : -2);
        *rect = visualRect(opt->direction, r, *rect);
        return true;
    }
    case SE_TabBarTabText:
        if (const auto *tab = qstyleoption_cast<const QStyleOptionTab *>(opt)) {
            const bool selected = opt->state & State_Selected, end = tab->position == QStyleOptionTab::OnlyOneTab;
            const bool first = end || tab->position == QStyleOptionTab::Beginning, last = end || tab->position == QStyleOptionTab::End;
            *rect = QProxyStyle::subElementRect(element, opt, w);
            if (vertical(tab))
                return true;
            const bool far = tab->shape == QTabBar::RoundedSouth || tab->shape == QTabBar::TriangularSouth;
            const int down = selected ? -1 : t.modern ? 1 : 2;
            rect->translate(int(first) - int(last), far ? -down : down);
            return true;
        }
        return false;
    default:
        return false;
    }
}

bool ClassicStyle::themedSub(ComplexControl control, const QStyleOptionComplex *opt, SubControl sub, const QWidget *w, QRect *rect) const
{
    const Theme &t = *m.theme;
    const QRect r = opt->rect;
    Q_UNUSED(w);
    switch (control) {
    case CC_ComboBox:
        if (const auto *combo = qstyleoption_cast<const QStyleOptionComboBox *>(opt)) {
            const bool list = t.has("combobox", 5) && !combo->editable; /* one button */
            const int border = combo->frame || list ? 1 : 0, width = qMin(m.scroll, r.width() - 2 * border);
            const QRect button = list ? QRect(r.right() + 1 - width, r.top() + 1, width, r.height() - 2)
                                      : QRect(r.right() + 1 - border - width, r.top() + border, width, r.height() - 2 * border)
                                            .adjusted(-t.modern * border, t.modern * border, -t.modern * border, -t.modern * border);
            if (sub == SC_ComboBoxArrow)
                *rect = visualRect(opt->direction, r, button);
            else if (sub == SC_ComboBoxEditField)
                *rect = visualRect(opt->direction, r, QRect(QPoint(r.left() + 3, r.top() + 3), QPoint(button.left() - 2, r.bottom() - 3)));
            else
                return false;
            return true;
        }
        return false;
    case CC_SpinBox:
        if (const auto *spin = qstyleoption_cast<const QStyleOptionSpinBox *>(opt)) {
            if (spin->buttonSymbols == QAbstractSpinBox::NoButtons)
                return false;
            const int border = spin->frame ? 1 : 0, width = m.px(15), half = (r.height() - 2 * border) / 2;
            const QRect column(r.right() + 1 - border - width, r.top() + border, width, r.height() - 2 * border);
            if (sub == SC_SpinBoxUp)
                *rect = visualRect(opt->direction, r, QRect(column.left(), column.top(), width, half));
            else if (sub == SC_SpinBoxDown)
                *rect = visualRect(opt->direction, r, QRect(column.left(), column.bottom() + 1 - half, width, half));
            else if (sub == SC_SpinBoxEditField)
                *rect = visualRect(opt->direction, r, QRect(QPoint(r.left() + 2 * border, r.top() + 2 * border),
                                                            QPoint(column.left() - 1, r.bottom() - 2 * border)));
            else
                return false;
            return true;
        }
        return false;
    case CC_Slider:
        if (const auto *slider = qstyleoption_cast<const QStyleOptionSlider *>(opt)) {
            /* The thumb stays inside the channel, which ends some way before the control does. */
            if (sub != SC_SliderGroove && sub != SC_SliderHandle)
                return false;
            const bool flat = slider->orientation == Qt::Horizontal;
            const int across = flat ? r.height() : r.width();
            const int length = proxy()->pixelMetric(PM_SliderLength, opt, w);
            const int depth = qMin(across, proxy()->pixelMetric(PM_SliderControlThickness, opt, w)), ticks = m.px(6);
            const bool above = slider->tickPosition & QSlider::TicksAbove, below = slider->tickPosition & QSlider::TicksBelow;
            const int from = qMax(0, (across - depth - (above + below) * ticks + !t.modern) / 2 + above * ticks);
            const int point = above != below ? length / 2 : 0;
            const int middle = from + (above && !below ? point : 0) + (depth - point) / 2 + !t.modern;
            const int inset = length / 2 + m.px(3), along = (flat ? r.width() : r.height()) - 2 * inset;
            if (sub == SC_SliderGroove) {
                *rect = flat ? QRect(r.left() + inset, r.top() + middle - 1, along, 4) : QRect(r.left() + middle - 1, r.top() + inset, 4, along);
                return true;
            }
            const int at = inset + sliderPositionFromValue(slider->minimum, slider->maximum, slider->sliderPosition, along - length,
                                                           slider->upsideDown);
            *rect = flat ? QRect(r.left() + at, r.top() + from, length, depth) : QRect(r.left() + from, r.top() + at, depth, length);
            return true;
        }
        return false;
    case CC_GroupBox:
        if (const auto *box = qstyleoption_cast<const QStyleOptionGroupBox *>(opt)) {
            if (sub != SC_GroupBoxFrame)
                return false;
            const bool check = box->subControls & SC_GroupBoxCheckBox;
            const int title = !box->text.isEmpty() || check ? qMax(box->fontMetrics.height(), check ? m.px(13) : 0) : 0;
            *rect = r.adjusted(0, title / 2, 0, 0);
            return true;
        }
        return false;
    default:
        return false;
    }
}

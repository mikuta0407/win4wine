#pragma once
#include "scheme.h"
#include <QHash>
#include <QPointer>
#include <QProxyStyle>
#include <QTimer>

class QFileSystemWatcher;

/* Windows' classic look for Qt Widgets, pixel for pixel as win4wine's Wine
 * draws it. Only Qt's public API is used, so that an update of Qt does not
 * need the plugin rebuilt. */
class ClassicStyle : public QProxyStyle
{
    Q_OBJECT
public:
    ClassicStyle();

    using QProxyStyle::polish;
    using QProxyStyle::unpolish;
    void polish(QApplication *app) override;
    void polish(QPalette &palette) override;
    void polish(QWidget *widget) override;
    QPalette standardPalette() const override;

    void drawPrimitive(PrimitiveElement, const QStyleOption *, QPainter *, const QWidget * = nullptr) const override;
    void drawControl(ControlElement, const QStyleOption *, QPainter *, const QWidget * = nullptr) const override;
    void drawComplexControl(ComplexControl, const QStyleOptionComplex *, QPainter *, const QWidget * = nullptr) const override;
    void drawItemText(QPainter *, const QRect &, int flags, const QPalette &, bool enabled, const QString &,
                      QPalette::ColorRole = QPalette::NoRole) const override;
    int pixelMetric(PixelMetric, const QStyleOption * = nullptr, const QWidget * = nullptr) const override;
    int styleHint(StyleHint, const QStyleOption * = nullptr, const QWidget * = nullptr,
                  QStyleHintReturn * = nullptr) const override;
    QSize sizeFromContents(ContentsType, const QStyleOption *, const QSize &, const QWidget * = nullptr) const override;
    QRect subElementRect(SubElement, const QStyleOption *, const QWidget * = nullptr) const override;
    QRect subControlRect(ComplexControl, const QStyleOptionComplex *, SubControl, const QWidget * = nullptr) const override;
    QIcon standardIcon(StandardPixmap, const QStyleOption * = nullptr, const QWidget * = nullptr) const override;
    QPixmap standardPixmap(StandardPixmap, const QStyleOption * = nullptr, const QWidget * = nullptr) const override;

private:
    void applySettings();
    void reload();
    void watch();
    bool kdeColors();
    bool eventFilter(QObject *, QEvent *) override;

    enum Edge { Raised, RaisedSoft, Sunken, SunkenSoft, Etched };
    void edge(QPainter *, const QRect &, Edge) const;
    void frame(QPainter *, const QRect &, const QColor &topLeft, const QColor &bottomRight) const;
    void pushEdge(QPainter *, const QRect &, bool pressed) const;
    void arrow(QPainter *, const QRect &, Qt::ArrowType, bool enabled, const QColor &color) const;
    void arrowButton(QPainter *, const QRect &, Qt::ArrowType, bool enabled, bool pressed) const;
    void glyph(QPainter *, int x, int y, const char *const *rows, int count, const QColor &) const;
    void check(QPainter *, const QRect &, State) const;
    void radio(QPainter *, const QRect &, State) const;
    void menuItem(const class QStyleOptionMenuItem *, QPainter *, const QWidget *) const;
    void tab(const class QStyleOptionTab *, QPainter *, const QWidget *) const;
    QBrush dither(const QColor &, const QColor &) const;

    /* themed.cpp: with a visual style (m.theme). False: as in the classic look */
    bool themedPrimitive(PrimitiveElement, const QStyleOption *, QPainter *, const QWidget *) const;
    bool themedControl(ControlElement, const QStyleOption *, QPainter *, const QWidget *) const;
    bool themedComplex(ComplexControl, const QStyleOptionComplex *, QPainter *, const QWidget *) const;
    bool themedMetric(PixelMetric, const QStyleOption *, const QWidget *, int *) const;
    bool themedSize(ContentsType, const QStyleOption *, const QSize &, const QWidget *, QSize *) const;
    bool themedElement(SubElement, const QStyleOption *, const QWidget *, QRect *) const;
    bool themedSub(ComplexControl, const QStyleOptionComplex *, SubControl, const QWidget *, QRect *) const;
    void themedEdit(QPainter *, const QRect &, State, const QWidget *) const;
    void themedTab(const class QStyleOptionTab *, QPainter *) const;
    void modernMenuItem(const class QStyleOptionMenuItem *, QPainter *, const QWidget *) const;
    int menuGutter(const class QStyleOptionMenuItem *) const;
    QColor disabledText(const QWidget *) const;

    Scheme m;
    QFileSystemWatcher *watcher = nullptr;
    QTimer changed;
    bool settingColors = false;
    mutable QHash<int, QIcon> icons;
};

/* The desktop's look, as the shell's prefix has it. */
#pragma once
#include <QColor>
#include <QFont>
#include <QIcon>
#include <QPalette>
#include <QSharedPointer>
#include <QString>

class Theme;

struct Scheme {
    /* COLOR_* of GetSysColor, by their names in HKCU\Control Panel\Colors */
    QColor face, light, hilight, shadow, dkShadow, buttonText, grayText, window, windowText, windowFrame,
        highlight, highlightText, menu, menuText, scrollBar, info, infoText, appWorkspace, hotTrack,
        activeTitle, activeTitle2, titleText, inactiveTitle, inactiveTitle2, inactiveTitleText, menuBar, menuHilight;
    QFont message, menuFont, status, caption;
    int dpi = 96;
    int scroll = 16;        /* SM_CXVSCROLL */
    int menuHeight = 18;    /* SM_CYMENUSIZE */
    int menuDelay = 400, wheelLines = 3, doubleClick = 500, caretBlink = 530;
    bool underlines = true; /* SPI_GETKEYBOARDCUES */
    bool flatMenus = false; /* SPI_GETFLATMENU */
    /* The visual style in use; null in the classic look. */
    QSharedPointer<const Theme> theme;

    /* A length at 96 DPI in this scheme's DPI. */
    int px(int length) const { return (length * dpi + 48) / 96; }
    QPalette palette() const;
    /* The same colors as a KDE color scheme (.colors) file */
    QByteArray kdeColorScheme() const;

    static QString prefix();
    static QString hive();
    static Scheme load();
    void takeTheme(int smoothing);
};

/* The icon group ID of a Windows module; the sizes and depths it has. */
QIcon moduleIcon(const QString &file, int id);
/* A module as extracted from the disc: "user32.dll", "shell32.dll". */
QString moduleFile(const QString &name);

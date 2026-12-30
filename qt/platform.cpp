/* The shell's own file dialogs in Qt applications (docs/qt.md): a platform theme that is the one
 * Qt would take anyway, but for the file dialog, which WIN4WINE_FILE_DIALOG (session/file-dialog.c)
 * shows. Nothing in Qt is changed for it.
 *
 * These classes are not of Qt's public API and change between minor versions: the plugin is
 * built for one, and does nothing in another (create() below). */
#include <QCoreApplication>
#include <QEventLoop>
#include <QFileInfo>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QUrl>
#include <QWindow>
#include <QtGui/private/qguiapplication_p.h>
#include <qpa/qplatformdialoghelper.h>
#include <qpa/qplatformintegration.h>
#include <qpa/qplatformtheme.h>
#include <qpa/qplatformthemeplugin.h>
#include <memory>

namespace {

bool broken; /* The program ended without an answer: Qt's own dialogs from then on */

QString program()
{
    static const QString path = [] {
        const QString chosen = qEnvironmentVariable("WIN4WINE_FILE_DIALOG");
        return QFileInfo(chosen).isExecutable() ? chosen : QString();
    }();
    return broken || QGuiApplication::platformName() != QLatin1String("xcb") ? QString() : path;
}

class FileDialog : public QPlatformFileDialogHelper
{
public:
    ~FileDialog() override { stop(); }

    void exec() override
    {
        if (!m_process)
            return;
        QEventLoop loop;
        m_loop = &loop;
        loop.exec(QEventLoop::DialogExec);
    }

    bool show(Qt::WindowFlags, Qt::WindowModality modality, QWindow *parent) override
    {
        const QString path = program();
        if (path.isEmpty() || !isPossible())
            return false;
        if (m_process) {
            m_process->write("raise\n");
            return true;
        }
        m_process = new QProcess;
        m_process->setProcessChannelMode(QProcess::ForwardedErrorChannel);
        QObject::connect(m_process, &QProcess::readyReadStandardOutput, this, [this] { readAnswers(); });
        QObject::connect(m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, [this] { ended(); });
        m_process->start(path, QStringList());
        if (!m_process->waitForStarted(2000)) {
            broken = true;
            stop();
            return false;
        }
        m_process->write(request(modality, parent));
        m_answer.clear();
        return true;
    }

    void hide() override
    {
        stop();
        if (m_loop)
            m_loop->quit();
    }

    bool defaultNameFilterDisables() const override { return false; }
    void setDirectory(const QUrl &directory) override { m_directory = directory; }
    QUrl directory() const override { return m_directory; }
    void selectFile(const QUrl &file) override { m_files = { file }; }
    QList<QUrl> selectedFiles() const override { return m_files; }
    void setFilter() override {}
    void selectNameFilter(const QString &filter) override { m_filter = filter; }
    QString selectedNameFilter() const override { return m_filter; }

private:
    /* Only files that have a path */
    bool isPossible() const
    {
        const QStringList schemes = options()->supportedSchemes();
        return schemes.isEmpty() || schemes.contains(QLatin1String("file"));
    }

    static void put(QByteArray *request, const char *key, const QString &value)
    {
        *request += key + QByteArray("=") + QUrl::toPercentEncoding(value, " /:") + '\n';
    }

    static void put(QByteArray *request, const char *key, const QUrl &url)
    {
        put(request, key, QString::fromLatin1(url.toEncoded()));
    }

    QByteArray request(Qt::WindowModality modality, QWindow *parent) const
    {
        QFileDialogOptions &o = *options();
        const bool saving = o.acceptMode() == QFileDialogOptions::AcceptSave;
        const bool folders = o.fileMode() == QFileDialogOptions::Directory || o.fileMode() == QFileDialogOptions::DirectoryOnly;
        QByteArray r;
        put(&r, "mode", QLatin1String(folders ? saving ? "create-folder" : "folder" : saving ? "save" : "open"));
        put(&r, "title", o.windowTitle());
        put(&r, "name", QCoreApplication::applicationName());
        if (parent)
            put(&r, "parent", QStringLiteral("x11:%1").arg(qulonglong(parent->winId()), 0, 16));
        if (modality != Qt::NonModal)
            put(&r, "modal", QStringLiteral("1"));
        if (o.isLabelExplicitlySet(QFileDialogOptions::Accept)) {
            /* The mnemonics as GTK has them, which the program takes */
            QString label = o.labelText(QFileDialogOptions::Accept);
            label.replace(QLatin1Char('_'), QLatin1String("__")).replace(QLatin1String("&&"), QString(QChar(1)));
            label.replace(QLatin1Char('&'), QLatin1Char('_')).replace(QChar(1), QLatin1Char('&'));
            put(&r, "accept", label);
        }
        const QUrl directory = m_directory.isEmpty() ? o.initialDirectory() : m_directory;
        if (!directory.isEmpty())
            put(&r, "folder", directory);
        const QList<QUrl> files = m_files.isEmpty() ? o.initiallySelectedFiles() : m_files;
        for (const QUrl &file : files) {
            if (saving)
                put(&r, "file-name", file.fileName());
            else
                put(&r, "select", file.isRelative() ? directory.resolved(QUrl(directory.path() + QLatin1Char('/') + file.path())) : file);
            if (saving)
                break;
        }
        if (o.fileMode() == QFileDialogOptions::ExistingFiles)
            put(&r, "multiple", QStringLiteral("1"));
        if (o.filter() & QDir::Hidden)
            put(&r, "hidden", QStringLiteral("1"));
        if (!o.testOption(QFileDialogOptions::DontConfirmOverwrite))
            put(&r, "confirm", QStringLiteral("1"));
        if (o.testOption(QFileDialogOptions::ReadOnly))
            put(&r, "no-new-folders", QStringLiteral("1"));
        if (saving && !o.defaultSuffix().isEmpty())
            put(&r, "suffix", o.defaultSuffix());

        const QStringList filters = o.nameFilters();
        const QString wanted = m_filter.isEmpty() ? o.initiallySelectedNameFilter() : m_filter;
        for (const QString &filter : filters) {
            QString name = filter;
            if (o.testOption(QFileDialogOptions::HideNameFilterDetails))
                name.remove(QRegularExpression(QStringLiteral("\\s*\\([^()]*\\)\\s*$")));
            put(&r, "filter", name.isEmpty() ? filter : name);
            for (const QString &glob : cleanFilterList(filter))
                put(&r, "glob", glob);
        }
        if (filters.contains(wanted))
            put(&r, "selected-filter", QString::number(filters.indexOf(wanted)));
        return r + "show\n";
    }

    void readAnswers()
    {
        while (m_process && m_process->canReadLine()) {
            const QByteArray line = m_process->readLine().trimmed();
            const int split = int(line.indexOf('='));
            const QByteArray key = line.left(split < 0 ? line.size() : split);
            const QString value = split < 0 ? QString() : QUrl::fromPercentEncoding(line.mid(split + 1));
            if (key == "file")
                m_chosen += QUrl(value);
            else if (key == "folder")
                m_chosenFolder = QUrl(value);
            else if (key == "filter" && value.toInt() < options()->nameFilters().size())
                m_chosenFilter = options()->nameFilters().at(value.toInt());
            else if (key == "accept" || key == "cancel")
                m_answer = key;
        }
    }

    void ended()
    {
        readAnswers();
        const QByteArray answer = m_answer;
        const QList<QUrl> chosen = m_chosen;
        stop();
        if (m_loop)
            m_loop->quit();
        if (answer == "accept" && !chosen.isEmpty()) {
            m_files = chosen;
            m_directory = m_chosenFolder;
            if (!m_chosenFilter.isEmpty() && m_chosenFilter != m_filter) {
                m_filter = m_chosenFilter;
                emit filterSelected(m_filter);
            }
            emit accept();
        } else {
            broken = answer.isEmpty();
            emit reject();
        }
    }

    void stop()
    {
        m_chosen.clear();
        if (QProcess *process = m_process) {
            m_process = nullptr;
            process->disconnect();
            /* The end of its input closes the dialog; it goes on for a moment. */
            QObject::connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), process, &QObject::deleteLater);
            if (process->state() == QProcess::NotRunning)
                process->deleteLater();
            else
                process->closeWriteChannel();
        }
    }

    QProcess *m_process = nullptr;
    QPointer<QEventLoop> m_loop;
    QUrl m_directory, m_chosenFolder;
    QList<QUrl> m_files, m_chosen;
    QString m_filter, m_chosenFilter;
    QByteArray m_answer;
};

/* The theme that Qt would have without this one, but for the file dialog */
class PlatformTheme : public QPlatformTheme
{
public:
    explicit PlatformTheme(QPlatformTheme *base) : m_base(base) {}

    bool usePlatformNativeDialog(DialogType type) const override
    {
        return type == FileDialog ? !program().isEmpty() : m_base->usePlatformNativeDialog(type);
    }
    QPlatformDialogHelper *createPlatformDialogHelper(DialogType type) const override
    {
        return type == FileDialog && !program().isEmpty() ? new ::FileDialog : m_base->createPlatformDialogHelper(type);
    }

    QPlatformMenuItem *createPlatformMenuItem() const override { return m_base->createPlatformMenuItem(); }
    QPlatformMenu *createPlatformMenu() const override { return m_base->createPlatformMenu(); }
    QPlatformMenuBar *createPlatformMenuBar() const override { return m_base->createPlatformMenuBar(); }
    void showPlatformMenuBar() override { m_base->showPlatformMenuBar(); }
#ifndef QT_NO_SYSTEMTRAYICON
    QPlatformSystemTrayIcon *createPlatformSystemTrayIcon() const override { return m_base->createPlatformSystemTrayIcon(); }
#endif
    const QPalette *palette(Palette type) const override { return m_base->palette(type); }
    const QFont *font(Font type) const override { return m_base->font(type); }
    QVariant themeHint(ThemeHint hint) const override { return m_base->themeHint(hint); }
    QPixmap standardPixmap(StandardPixmap pixmap, const QSizeF &size) const override { return m_base->standardPixmap(pixmap, size); }
    QIcon fileIcon(const QFileInfo &file, QPlatformTheme::IconOptions options) const override { return m_base->fileIcon(file, options); }
    QIconEngine *createIconEngine(const QString &name) const override { return m_base->createIconEngine(name); }
    QList<QKeySequence> keyBindings(QKeySequence::StandardKey key) const override { return m_base->keyBindings(key); }
    QString standardButtonText(int button) const override { return m_base->standardButtonText(button); }
    QKeySequence standardButtonShortcut(int button) const override { return m_base->standardButtonShortcut(button); }
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    Qt::ColorScheme colorScheme() const override { return m_base->colorScheme(); }
#endif
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    void requestColorScheme(Qt::ColorScheme scheme) override { m_base->requestColorScheme(scheme); }
#endif
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    Qt::ContrastPreference contrastPreference() const override { return m_base->contrastPreference(); }
#endif

private:
    std::unique_ptr<QPlatformTheme> m_base;
};

/* As QGuiApplication, if no plugin has the theme that was asked for */
QPlatformTheme *baseTheme()
{
    QPlatformIntegration *integration = QGuiApplicationPrivate::platformIntegration();
    if (!integration)
        return nullptr;
    for (const QString &name : integration->themeNames())
        if (name != QLatin1String("win4wine"))
            if (QPlatformTheme *theme = integration->createPlatformTheme(name))
                return theme;
    return new QPlatformTheme;
}

} // namespace

class Win4WinePlatformTheme : public QPlatformThemePlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QPlatformThemeFactoryInterface_iid FILE "platform.json")

public:
    QPlatformTheme *create(const QString &key, const QStringList &) override
    {
        const QString built = QString::fromLatin1(QT_VERSION_STR), running = QString::fromLatin1(qVersion());
        if (key.compare(QLatin1String("win4wine"), Qt::CaseInsensitive) != 0 ||
            built.section(QLatin1Char('.'), 0, 1) != running.section(QLatin1Char('.'), 0, 1))
            return nullptr;
        QPlatformTheme *base = baseTheme();
        return base ? new PlatformTheme(base) : nullptr;
    }
};

#include "platform.moc"

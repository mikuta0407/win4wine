/* The controls of qt-style-items.h as Qt widgets, for tests/qt_style.py.
 * Usage: qt-style-gallery OUT.png [menu | menubar | file | message | main] */
#include <QtWidgets>
#include "qt-style-items.h"

enum Kind { PUSH, CHECK, RADIO, EDIT, COMBO, COMBOEDIT, SPIN, GROUP, LABEL, PROGRESS, SCROLL, SLIDER,
            TABS, LIST, TREE, TABLE, MULTILINE };

static QWidget *add(QWidget *window, Kind kind, int w, int h, const QString &text, int flags)
{
    switch (kind) {
    case PUSH: {
        auto *b = new QPushButton(text, window);
        b->setDefault(flags & F_DEFAULT);
        b->setAutoDefault(false);
        b->setDefault(flags & F_DEFAULT);
        b->setDown(flags & F_PRESSED);
        return b;
    }
    case CHECK: {
        auto *b = new QCheckBox(text, window);
        b->setTristate(true);
        b->setCheckState(flags & F_PARTIAL ? Qt::PartiallyChecked : flags & F_CHECKED ? Qt::Checked : Qt::Unchecked);
        b->setDown(flags & F_PRESSED);
        return b;
    }
    case RADIO: {
        auto *b = new QRadioButton(text, window);
        b->setAutoExclusive(false);
        b->setChecked(flags & F_CHECKED);
        b->setDown(flags & F_PRESSED);
        return b;
    }
    case EDIT: return new QLineEdit(text, window);
    case MULTILINE: {
        auto *e = new QPlainTextEdit(text, window);
        e->setLineWrapMode(QPlainTextEdit::NoWrap);
        e->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        e->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        return e;
    }
    case COMBO:
    case COMBOEDIT: {
        auto *c = new QComboBox(window);
        c->addItem(text);
        c->setEditable(kind == COMBOEDIT);
        return c;
    }
    case SPIN: {
        auto *s = new QSpinBox(window);
        s->setValue(text.toInt());
        return s;
    }
    case GROUP: return new QGroupBox(text, window);
    case LABEL: return new QLabel(text, window);
    case PROGRESS: {
        auto *b = new QProgressBar(window);
        b->setValue(60);
        b->setTextVisible(false);
        return b;
    }
    case SCROLL: {
        auto *s = new QScrollBar(flags & F_VERTICAL ? Qt::Vertical : Qt::Horizontal, window);
        s->setRange(0, 100);
        s->setPageStep(10);
        s->setValue(30);
        return s;
    }
    case SLIDER: {
        auto *s = new QSlider(Qt::Horizontal, window);
        s->setRange(0, 10);
        s->setValue(3);
        s->setTickPosition(QSlider::TicksBelow);
        s->setTickInterval(1);
        return s;
    }
    case TABS: {
        auto *t = new QTabWidget(window);
        for (const char *name : { "General", "Sharing", "Security" })
            t->addTab(new QWidget, name);
        return t;
    }
    case LIST: {
        auto *l = new QListWidget(window);
        for (int i = 1; i <= 20; i++)
            l->addItem(QStringLiteral("Item %1").arg(i));
        return l;
    }
    case TREE: {
        auto *t = new QTreeWidget(window);
        t->setHeaderHidden(true);
        auto *root = new QTreeWidgetItem(t, { "Desktop" });
        new QTreeWidgetItem(new QTreeWidgetItem(root, { "Documents" }), { "Letters" });
        new QTreeWidgetItem(root, { "Computer" });
        root->setExpanded(true);
        return t;
    }
    case TABLE: {
        auto *t = new QTreeWidget(window);
        t->setRootIsDecorated(false);
        t->setHeaderLabels({ "Name", "Size" });
        t->header()->resizeSection(0, 100);
        t->header()->setStretchLastSection(false);
        t->header()->resizeSection(1, 100);
        new QTreeWidgetItem(t, { "second.txt", "2 KB" });
        new QTreeWidgetItem(t, { "first.txt", "1 KB" });
        return t;
    }
    }
    Q_UNUSED(w); Q_UNUSED(h);
    return nullptr;
}

static QMenu *fileMenu(QWidget *parent)
{
    auto *menu = new QMenu("&File", parent);
    menu->addAction("&New")->setShortcut(QKeySequence("Ctrl+N"));
    menu->addAction("&Open...")->setShortcut(QKeySequence("Ctrl+O"));
    QAction *save = menu->addAction("&Save");
    save->setShortcut(QKeySequence("Ctrl+S"));
    save->setEnabled(false);
    menu->addSeparator();
    for (const char *name : { "&Word Wrap", "Checked, disabled", "Radio" }) {
        QAction *a = menu->addAction(name);
        a->setCheckable(true);
        a->setChecked(true);
        a->setEnabled(!QString(name).endsWith("disabled"));
        if (!strcmp(name, "Radio")) {
            auto *group = new QActionGroup(menu);
            group->addAction(a);
        }
    }
    menu->addMenu("&Recent")->addAction("One");
    menu->addSeparator();
    menu->addAction("E&xit");
    return menu;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    const QStringList args = app.arguments();
    const QString out = args.value(1), mode = args.value(2);
    if (mode == "menu") {
        QMenu *menu = fileMenu(nullptr);
        menu->popup(QPoint(0, 0));
        menu->setActiveAction(menu->actions().at(1));
        QTimer::singleShot(300, [&] { menu->grab().save(out); app.quit(); });
        return app.exec();
    }
    if (mode == "menubar") {
        QMenuBar bar;
        bar.addMenu(fileMenu(&bar));
        bar.addAction("&Edit");
        bar.addAction("&View")->setEnabled(false);
        bar.setGeometry(0, 0, 200, bar.sizeHint().height());
        bar.show();
        QTimer::singleShot(300, [&] { bar.grab().save(out); app.quit(); });
        return app.exec();
    }
    QScopedPointer<QWidget> shown;
    if (mode == "file") {
        auto *d = new QFileDialog(nullptr, "Open", "/usr/share");
        d->setNameFilters({ "Text Documents (*.txt)", "All Files (*)" });
        d->selectNameFilter("All Files (*)");
        shown.reset(d);
    } else if (mode == "message") {
        shown.reset(new QMessageBox(QMessageBox::Warning, "Notepad", "The text in the Untitled file has changed.\n\n"
                                    "Do you want to save the changes?",
                                    QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel));
    } else if (mode == "main") {
        auto *w = new QMainWindow;
        w->menuBar()->addMenu(fileMenu(w));
        w->menuBar()->addAction("&Edit");
        QToolBar *bar = w->addToolBar("Main");
        for (auto which : { QStyle::SP_FileIcon, QStyle::SP_DirOpenIcon, QStyle::SP_DriveFDIcon, QStyle::SP_TrashIcon })
            bar->addAction(app.style()->standardIcon(which), "Tool");
        bar->actions().at(1)->setCheckable(true);
        bar->actions().at(1)->setChecked(true);
        bar->addSeparator();
        bar->addWidget(new QComboBox);
        auto *table = new QTableWidget(4, 3);
        table->setItem(0, 0, new QTableWidgetItem("Cell"));
        w->setCentralWidget(table);
        auto *dock = new QDockWidget("&Properties", w);
        auto *progress = new QProgressBar;
        progress->setValue(42);
        auto *slider = new QSlider(Qt::Vertical);
        slider->setValue(40);
        auto *side = new QTabWidget;
        side->setTabPosition(QTabWidget::South);
        side->addTab(slider, "One");
        side->addTab(new QTextEdit("Text"), "Two");
        side->setTabsClosable(true);
        dock->setWidget(side);
        w->addDockWidget(Qt::RightDockWidgetArea, dock);
        w->statusBar()->showMessage("Ready");
        w->statusBar()->addPermanentWidget(progress);
        w->resize(640, 320);
        shown.reset(w);
    }
    if (shown) {
        shown->show();
        QTimer::singleShot(600, [&] { shown->grab().save(out); app.quit(); });
        return app.exec();
    }
    QWidget window;
    window.setFixedSize(GALLERY_WIDTH, GALLERY_HEIGHT);
    window.setFocusPolicy(Qt::StrongFocus);
#define ITEM(kind, x, y, w, h, text, flags) { \
        QWidget *item = add(&window, kind, w, h, QStringLiteral(text), flags); \
        item->setEnabled(!((flags) & F_DISABLED)); \
        item->setGeometry(x, y, w, h); }
    GALLERY_ITEMS
#undef ITEM
    window.show();
    window.setFocus();
    QTimer::singleShot(300, [&] { window.grab().save(out); app.quit(); });
    return app.exec();
}

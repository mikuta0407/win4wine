#include "style.h"
#include <QStylePlugin>

class ClassicStylePlugin : public QStylePlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QStyleFactoryInterface_iid FILE "style.json")
public:
    QStyle *create(const QString &key) override
    {
        return key.compare(QLatin1String("win4wine"), Qt::CaseInsensitive) ? nullptr : new ClassicStyle;
    }
};

#include "plugin.moc"

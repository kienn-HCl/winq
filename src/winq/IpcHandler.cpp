#include "IpcHandler.h"

#include <QJSEngine>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QMetaMethod>
#include <QQmlEngine>

namespace winq {

namespace {

QList<IpcHandler *> &registry()
{
    static QList<IpcHandler *> handlers;
    return handlers;
}

IpcHandler *findHandler(const QString &target)
{
    // Iterate from the back: during a reload the new generation registers after the old one.
    const auto &handlers = registry();
    for (auto it = handlers.crbegin(); it != handlers.crend(); ++it) {
        if ((*it)->enabled() && (*it)->target() == target)
            return *it;
    }
    return nullptr;
}

}  // namespace

IpcHandler::IpcHandler(QObject *parent)
    : QObject(parent)
{
}

IpcHandler::~IpcHandler()
{
    registry().removeAll(this);
}

void IpcHandler::setTarget(const QString &target)
{
    if (m_target == target)
        return;
    m_target = target;
    emit targetChanged();
}

void IpcHandler::setEnabled(bool enabled)
{
    if (m_enabled == enabled)
        return;
    m_enabled = enabled;
    emit enabledChanged();
}

void IpcHandler::componentComplete()
{
    registry().append(this);
}

QStringList IpcHandler::functionSignatures() const
{
    QStringList out;
    const QMetaObject *mo = metaObject();
    // Methods added by the QML declaration come after IpcHandler's own.
    for (int i = IpcHandler::staticMetaObject.methodCount(); i < mo->methodCount(); ++i) {
        const QMetaMethod m = mo->method(i);
        if (m.methodType() != QMetaMethod::Method && m.methodType() != QMetaMethod::Slot)
            continue;
        QStringList params;
        for (const QByteArray &p : m.parameterNames())
            params << QString::fromUtf8(p);
        out << QStringLiteral("%1(%2)").arg(QString::fromUtf8(m.name()), params.join(QStringLiteral(", ")));
    }
    return out;
}

IpcHandler::Result IpcHandler::call(const QString &target, const QString &function, const QStringList &args)
{
    IpcHandler *handler = findHandler(target);
    if (!handler)
        return {false, QStringLiteral("no IpcHandler with target \"%1\"").arg(target)};

    QJSEngine *engine = qjsEngine(handler);
    if (!engine)
        return {false, QStringLiteral("handler \"%1\" has no engine").arg(target)};

    // Call through JavaScript so that typed parameters (`arg: int`) are converted the same
    // way as in QML.
    const QJSValue self = engine->newQObject(handler);
    const QJSValue fn = self.property(function);
    if (!fn.isCallable())
        return {false, QStringLiteral("\"%1\" has no function \"%2\"").arg(target, function)};

    // Arguments arrive as strings. Convert them for typed parameters: in JavaScript any non-empty
    // string (even "false") is truthy, so `on: bool` would always be true otherwise.
    QMetaMethod method;
    const QMetaObject *mo = handler->metaObject();
    for (int i = mo->methodCount() - 1; i >= 0; --i) {
        if (mo->method(i).name() == function.toUtf8()) {
            method = mo->method(i);
            break;
        }
    }
    QJSValueList jsArgs;
    for (int i = 0; i < args.size(); ++i) {
        const QString &a = args[i];
        const int type = method.isValid() && i < method.parameterCount() ? method.parameterType(i) : QMetaType::UnknownType;
        if (type == QMetaType::Bool) {
            const QString v = a.trimmed().toLower();
            if (v != QLatin1String("true") && v != QLatin1String("false") && v != QLatin1String("1") && v != QLatin1String("0"))
                return {false, QStringLiteral("argument %1 must be true or false").arg(i + 1)};
            jsArgs << QJSValue(v == QLatin1String("true") || v == QLatin1String("1"));
        } else if (type == QMetaType::Int || type == QMetaType::Double || type == QMetaType::LongLong) {
            bool ok = false;
            const double n = a.toDouble(&ok);
            if (!ok)
                return {false, QStringLiteral("argument %1 must be a number").arg(i + 1)};
            jsArgs << QJSValue(n);
        } else {
            jsArgs << QJSValue(a);
        }
    }
    const QJSValue result = fn.callWithInstance(self, jsArgs);
    if (result.isError())
        return {false, result.toString()};

    if (result.isUndefined() || result.isNull())
        return {true, QString()};
    if (result.isString())
        return {true, result.toString()};
    const QJsonValue json = QJsonValue::fromVariant(result.toVariant());
    if (json.isObject())
        return {true, QString::fromUtf8(QJsonDocument(json.toObject()).toJson(QJsonDocument::Compact))};
    if (json.isArray())
        return {true, QString::fromUtf8(QJsonDocument(json.toArray()).toJson(QJsonDocument::Compact))};
    return {true, result.toString()};
}

QStringList IpcHandler::describe()
{
    QStringList out;
    for (const IpcHandler *h : std::as_const(registry())) {
        if (!h->enabled() || findHandler(h->target()) != h)
            continue;  // shadowed by a newer generation
        for (const QString &sig : h->functionSignatures())
            out << h->target() + QLatin1Char('.') + sig;
    }
    return out;
}

}  // namespace winq

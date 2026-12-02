#pragma once

#include <QObject>
#include <QStringList>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

namespace winq {

// Fuzzy matching for launchers (FR-9.1, FR-9.2).
// - fzf-like subsequence matching with bonuses for prefixes, word starts and consecutive runs
// - whitespace-separated terms must all match
// - case, width (full/half) and kana (katakana/hiragana) are ignored
// - romaji typed with the IME off also matches kana: "memo" finds "メモ帳"
class Fuzzy : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    explicit Fuzzy(QObject *parent = nullptr);

    // Score of `text` for `query`; -1 if it does not match. An empty query scores 0.
    Q_INVOKABLE qreal score(const QString &query, const QString &text) const;
    // { score, positions: [indices into text] }
    Q_INVOKABLE QVariantMap match(const QString &query, const QString &text) const;
    // Filter and sort `items` (strings, objects or maps). `keys` names the fields to search
    // (a string or a list); the best-scoring field wins.
    // Returns [{ item, score, key, positions }] sorted by score (stable). An empty query keeps all items in order.
    Q_INVOKABLE QVariantList filter(const QString &query, const QVariantList &items, const QVariant &keys = {}) const;
    // Romaji to hiragana ("memo" -> "めも"); letters that don't form kana are kept.
    Q_INVOKABLE QString toKana(const QString &romaji) const;

    struct Result {
        qreal score = -1;
        QList<int> positions;
    };
    static Result matchText(const QString &query, const QString &text);
    static QString romajiToHiragana(const QString &romaji);
};

}  // namespace winq

#include "Fuzzy.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace winq {

namespace {

// Text folded for comparison, with a map back to indices in the original string.
struct Folded {
    QString text;
    QList<int> origin;
};

QChar foldChar(QChar c)
{
    // Katakana -> hiragana (ァ..ヶ -> ぁ..ゖ).
    if (c.unicode() >= 0x30A1 && c.unicode() <= 0x30F6)
        return QChar(char16_t(c.unicode() - 0x60));
    return c;
}

Folded fold(const QString &s)
{
    Folded f;
    f.text.reserve(s.size());
    for (int i = 0; i < s.size();) {
        const int len = (s[i].isHighSurrogate() && i + 1 < s.size()) ? 2 : 1;
        // NFKC: full-width ASCII -> ASCII, half-width katakana -> katakana.
        const QString piece = s.mid(i, len).normalized(QString::NormalizationForm_KC).toCaseFolded();
        for (QChar c : piece) {
            f.text += foldChar(c);
            f.origin += i;
        }
        i += len;
    }
    return f;
}

bool isSeparator(QChar c)
{
    return c.isSpace() || c.isPunct() || c.isSymbol();
}

// Word start in the original text: after a separator, or a lower->upper / script change.
bool isWordStart(const QString &original, int index)
{
    if (index <= 0)
        return true;
    const QChar prev = original[index - 1];
    const QChar cur = original[index];
    if (isSeparator(prev))
        return true;
    if (prev.isLower() && cur.isUpper())
        return true;
    return (prev.unicode() < 0x80) != (cur.unicode() < 0x80);
}

qreal scorePositions(const QString &original, const Folded &f, const QList<int> &pos)
{
    qreal score = 0;
    for (int k = 0; k < pos.size(); ++k) {
        score += 16;
        const int origIndex = f.origin[pos[k]];
        if (pos[k] == 0)
            score += 24;  // prefix
        else if (isWordStart(original, origIndex))
            score += 12;
        if (k > 0) {
            if (pos[k] == pos[k - 1] + 1)
                score += 10;  // consecutive
            else
                score -= qMin(pos[k] - pos[k - 1] - 1, 8);  // gap
        }
    }
    if (!pos.isEmpty())
        score -= qMin(pos.first(), 10) * 0.5;  // prefer matches near the start
    return score;
}

// Best placement of one (already folded) term in `f`.
Fuzzy::Result matchTerm(const QString &original, const Folded &f, const QString &term)
{
    Fuzzy::Result best;
    if (term.isEmpty()) {
        best.score = 0;
        return best;
    }
    const QString &t = f.text;
    int starts = 0;
    for (int s = t.indexOf(term[0]); s >= 0 && starts < 24; s = t.indexOf(term[0], s + 1), ++starts) {
        QList<int> pos{s};
        int ti = s + 1;
        for (int k = 1; k < term.size(); ++k) {
            ti = t.indexOf(term[k], ti);
            if (ti < 0)
                break;
            pos += ti++;
        }
        if (pos.size() != term.size())
            break;  // later starts can't match either
        // Tighten: walk back from the end so the match is as compact as possible.
        for (int k = pos.size() - 2; k >= 0; --k) {
            const int candidate = t.lastIndexOf(term[k], pos[k + 1] - 1);
            if (candidate > pos[k])
                pos[k] = candidate;
        }
        qreal score = scorePositions(original, f, pos);
        if (t == term)
            score += 50;  // exact
        if (score > best.score) {
            best.score = score;
            best.positions = pos;
        }
    }
    return best;
}

const QHash<QString, QString> &romajiTable()
{
    static const QHash<QString, QString> table = [] {
        QHash<QString, QString> m;
        const char *pairs[][2] = {
            {"a", "あ"}, {"i", "い"}, {"u", "う"}, {"e", "え"}, {"o", "お"},
            {"ka", "か"}, {"ki", "き"}, {"ku", "く"}, {"ke", "け"}, {"ko", "こ"},
            {"sa", "さ"}, {"si", "し"}, {"shi", "し"}, {"su", "す"}, {"se", "せ"}, {"so", "そ"},
            {"ta", "た"}, {"ti", "ち"}, {"chi", "ち"}, {"tu", "つ"}, {"tsu", "つ"}, {"te", "て"}, {"to", "と"},
            {"na", "な"}, {"ni", "に"}, {"nu", "ぬ"}, {"ne", "ね"}, {"no", "の"},
            {"ha", "は"}, {"hi", "ひ"}, {"hu", "ふ"}, {"fu", "ふ"}, {"he", "へ"}, {"ho", "ほ"},
            {"ma", "ま"}, {"mi", "み"}, {"mu", "む"}, {"me", "め"}, {"mo", "も"},
            {"ya", "や"}, {"yu", "ゆ"}, {"yo", "よ"},
            {"ra", "ら"}, {"ri", "り"}, {"ru", "る"}, {"re", "れ"}, {"ro", "ろ"},
            {"wa", "わ"}, {"wo", "を"}, {"nn", "ん"}, {"n'", "ん"}, {"xn", "ん"},
            {"ga", "が"}, {"gi", "ぎ"}, {"gu", "ぐ"}, {"ge", "げ"}, {"go", "ご"},
            {"za", "ざ"}, {"zi", "じ"}, {"ji", "じ"}, {"zu", "ず"}, {"ze", "ぜ"}, {"zo", "ぞ"},
            {"da", "だ"}, {"di", "ぢ"}, {"du", "づ"}, {"de", "で"}, {"do", "ど"},
            {"ba", "ば"}, {"bi", "び"}, {"bu", "ぶ"}, {"be", "べ"}, {"bo", "ぼ"},
            {"pa", "ぱ"}, {"pi", "ぴ"}, {"pu", "ぷ"}, {"pe", "ぺ"}, {"po", "ぽ"},
            {"kya", "きゃ"}, {"kyu", "きゅ"}, {"kyo", "きょ"},
            {"sya", "しゃ"}, {"syu", "しゅ"}, {"syo", "しょ"}, {"sha", "しゃ"}, {"shu", "しゅ"}, {"sho", "しょ"}, {"she", "しぇ"},
            {"tya", "ちゃ"}, {"tyu", "ちゅ"}, {"tyo", "ちょ"}, {"cha", "ちゃ"}, {"chu", "ちゅ"}, {"cho", "ちょ"}, {"che", "ちぇ"},
            {"nya", "にゃ"}, {"nyu", "にゅ"}, {"nyo", "にょ"},
            {"hya", "ひゃ"}, {"hyu", "ひゅ"}, {"hyo", "ひょ"},
            {"mya", "みゃ"}, {"myu", "みゅ"}, {"myo", "みょ"},
            {"rya", "りゃ"}, {"ryu", "りゅ"}, {"ryo", "りょ"},
            {"gya", "ぎゃ"}, {"gyu", "ぎゅ"}, {"gyo", "ぎょ"},
            {"zya", "じゃ"}, {"zyu", "じゅ"}, {"zyo", "じょ"}, {"ja", "じゃ"}, {"ju", "じゅ"}, {"jo", "じょ"}, {"je", "じぇ"},
            {"bya", "びゃ"}, {"byu", "びゅ"}, {"byo", "びょ"},
            {"pya", "ぴゃ"}, {"pyu", "ぴゅ"}, {"pyo", "ぴょ"},
            {"fa", "ふぁ"}, {"fi", "ふぃ"}, {"fe", "ふぇ"}, {"fo", "ふぉ"},
            {"thi", "てぃ"}, {"dhi", "でぃ"}, {"twu", "とぅ"}, {"dwu", "どぅ"},
            {"va", "ゔぁ"}, {"vi", "ゔぃ"}, {"vu", "ゔ"}, {"ve", "ゔぇ"}, {"vo", "ゔぉ"},
            {"xa", "ぁ"}, {"xi", "ぃ"}, {"xu", "ぅ"}, {"xe", "ぇ"}, {"xo", "ぉ"},
            {"la", "ぁ"}, {"li", "ぃ"}, {"lu", "ぅ"}, {"le", "ぇ"}, {"lo", "ぉ"},
            {"xtu", "っ"}, {"ltu", "っ"}, {"xya", "ゃ"}, {"xyu", "ゅ"}, {"xyo", "ょ"},
            {"lya", "ゃ"}, {"lyu", "ゅ"}, {"lyo", "ょ"}, {"-", "ー"},
        };
        for (const auto &p : pairs)
            m.insert(QString::fromUtf8(p[0]), QString::fromUtf8(p[1]));
        return m;
    }();
    return table;
}

bool isVowel(QChar c)
{
    return QStringLiteral("aiueo").contains(c);
}

}  // namespace

Fuzzy::Fuzzy(QObject *parent)
    : QObject(parent)
{
}

QString Fuzzy::romajiToHiragana(const QString &input)
{
    const QString s = input.toLower();
    const auto &table = romajiTable();
    QString out;
    for (int i = 0; i < s.size();) {
        const QChar c = s[i];
        const QChar next = i + 1 < s.size() ? s[i + 1] : QChar();
        // Doubled consonant -> small tsu ("kka" -> "っか").
        if (c.isLetter() && c.unicode() < 0x80 && c == next && !isVowel(c) && c != QLatin1Char('n')) {
            out += QChar(0x3063);
            ++i;
            continue;
        }
        bool matched = false;
        for (int len = 3; len >= 1 && !matched; --len) {
            if (i + len > s.size())
                continue;
            const auto it = table.constFind(s.mid(i, len));
            if (it != table.constEnd()) {
                out += *it;
                i += len;
                matched = true;
            }
        }
        if (matched)
            continue;
        // "n" before a consonant (or at the end) is ん.
        if (c == QLatin1Char('n') && (next.isNull() || (next.unicode() < 0x80 && next.isLetter() && !isVowel(next) && next != QLatin1Char('y')))) {
            out += QChar(0x3093);
            ++i;
            continue;
        }
        out += c;  // not part of any kana
        ++i;
    }
    return out;
}

Fuzzy::Result Fuzzy::matchText(const QString &query, const QString &text)
{
    Result total;
    total.score = 0;
    const QStringList terms = query.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    if (terms.isEmpty())
        return total;

    const Folded f = fold(text);
    QSet<int> positions;
    for (const QString &term : terms) {
        const QString folded = fold(term).text;
        Result best = matchTerm(text, f, folded);
        // Romaji typed with the IME off: also try it as kana.
        bool asciiOnly = std::all_of(folded.cbegin(), folded.cend(), [](QChar c) { return c.unicode() < 0x80; });
        if (asciiOnly) {
            QString kana = romajiToHiragana(folded);
            // Still typing ("mem" -> "めm"): drop the unfinished romaji at the end.
            while (!kana.isEmpty() && kana.back().unicode() < 0x80 && kana.back().isLetter()
                   && std::any_of(kana.cbegin(), kana.cend(), [](QChar c) { return c.unicode() >= 0x80; }))
                kana.chop(1);
            if (!kana.isEmpty() && kana != folded) {
                Result viaKana = matchTerm(text, f, kana);
                // One kana stands for about two typed letters; score it for what was typed.
                if (viaKana.score > 0)
                    viaKana.score *= qreal(folded.size()) / kana.size();
                if (viaKana.score > best.score)
                    best = viaKana;
            }
        }
        if (best.score < 0)
            return Result{};
        total.score += best.score;
        for (int p : std::as_const(best.positions))
            positions.insert(f.origin[p]);
    }
    total.positions = positions.values();
    std::sort(total.positions.begin(), total.positions.end());
    return total;
}

qreal Fuzzy::score(const QString &query, const QString &text) const
{
    return matchText(query, text).score;
}

QVariantMap Fuzzy::match(const QString &query, const QString &text) const
{
    const Result r = matchText(query, text);
    QVariantList positions;
    for (int p : r.positions)
        positions << p;
    return {{QStringLiteral("score"), r.score}, {QStringLiteral("positions"), positions}};
}

QVariantList Fuzzy::filter(const QString &query, const QVariantList &items, const QVariant &keys) const
{
    QStringList keyList;
    if (keys.canConvert<QStringList>() && keys.metaType().id() != QMetaType::QString)
        keyList = keys.toStringList();
    else if (!keys.toString().isEmpty())
        keyList << keys.toString();

    auto fieldText = [](const QVariant &item, const QString &key) -> QString {
        if (key.isEmpty())
            return item.toString();
        if (auto *obj = item.value<QObject *>())
            return obj->property(key.toUtf8()).toString();
        return item.toMap().value(key).toString();
    };

    struct Scored {
        QVariantMap entry;
        qreal score;
        int index;
    };
    QList<Scored> scored;
    const bool empty = query.trimmed().isEmpty();
    for (int i = 0; i < items.size(); ++i) {
        const QVariant &item = items[i];
        Result best;
        QString bestKey;
        const QStringList fields = keyList.isEmpty() ? QStringList{QString()} : keyList;
        for (const QString &key : fields) {
            const Result r = empty ? Result{0, {}} : matchText(query, fieldText(item, key));
            if (r.score > best.score) {
                best = r;
                bestKey = key;
            }
        }
        if (best.score < 0)
            continue;
        QVariantList positions;
        for (int p : std::as_const(best.positions))
            positions << p;
        scored.append({{{QStringLiteral("item"), item},
                        {QStringLiteral("score"), best.score},
                        {QStringLiteral("key"), bestKey},
                        {QStringLiteral("positions"), positions}},
                       best.score,
                       i});
    }
    std::stable_sort(scored.begin(), scored.end(), [](const Scored &a, const Scored &b) { return a.score > b.score; });
    QVariantList out;
    out.reserve(scored.size());
    for (const Scored &s : std::as_const(scored))
        out.append(s.entry);
    return out;
}

QString Fuzzy::toKana(const QString &romaji) const
{
    return romajiToHiragana(romaji);
}

}  // namespace winq

#include "FileSearch.h"

#include "Threading.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QRegularExpression>
#include <QUrl>

#include <memory>
#include <thread>

#include <windows.h>
#include <objbase.h>
#include <oledb.h>
#include <shellapi.h>
#include <shlobj.h>

namespace winq {

namespace {

template<typename T>
void release(T *&p)
{
    if (p) {
        p->Release();
        p = nullptr;
    }
}

// A word for a LIKE pattern inside a SQL string literal.
QString likeWord(const QString &word)
{
    QString out;
    for (const QChar c : word) {
        if (c == QLatin1Char('\''))
            out += QStringLiteral("''");
        else if (c == QLatin1Char('[') || c == QLatin1Char('%') || c == QLatin1Char('_'))
            out += QLatin1Char('[') + c + QLatin1Char(']');
        else
            out += c;
    }
    return out;
}

QString hresultText(HRESULT hr)
{
    return QStringLiteral("0x%1").arg(quint32(hr), 8, 16, QLatin1Char('0'));
}

// One row of the result: three columns bound as wide strings.
constexpr int kColumns = 3;           // System.ItemUrl, System.FileName, System.ItemType
constexpr int kColumnChars = 1024;
struct Column
{
    DBSTATUS status;
    DBLENGTH length;
    wchar_t value[kColumnChars];
};
struct Row
{
    Column columns[kColumns];
};

QString columnText(const Column &c)
{
    if (c.status != DBSTATUS_S_OK && c.status != DBSTATUS_S_TRUNCATED)
        return {};
    return QString::fromWCharArray(c.value, qMin<qsizetype>(c.length / sizeof(wchar_t), kColumnChars - 1));
}

// Runs on a worker thread with its own COM apartment. Talks to the index through its OLE DB
// provider ("Search.CollatorDSO"), as the Windows Search SDK samples do.
QVariantList queryIndex(const QStringList &words, int limit, QString *error)
{
    QVariantList out;
    QString sql = QStringLiteral("SELECT TOP %1 System.ItemUrl, System.FileName, System.ItemType "
                                 "FROM SYSTEMINDEX WHERE SCOPE='file:'")
                      .arg(limit);
    for (const QString &w : words)
        sql += QStringLiteral(" AND System.FileName LIKE '%%1%'").arg(likeWord(w));
    sql += QStringLiteral(" ORDER BY System.DateModified DESC");

    CLSID clsid;
    IDBInitialize *init = nullptr;
    IDBCreateSession *session = nullptr;
    IDBCreateCommand *creator = nullptr;
    ICommandText *command = nullptr;
    IRowset *rowset = nullptr;
    IAccessor *accessor = nullptr;
    HACCESSOR handle = DB_NULL_HACCESSOR;
    HRESULT hr = CLSIDFromProgID(L"Search.CollatorDSO", &clsid);
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IDBInitialize),
                              reinterpret_cast<void **>(&init));
    if (SUCCEEDED(hr))
        hr = init->Initialize();
    if (SUCCEEDED(hr))
        hr = init->QueryInterface(__uuidof(IDBCreateSession), reinterpret_cast<void **>(&session));
    if (SUCCEEDED(hr))
        hr = session->CreateSession(nullptr, __uuidof(IDBCreateCommand), reinterpret_cast<IUnknown **>(&creator));
    if (SUCCEEDED(hr))
        hr = creator->CreateCommand(nullptr, __uuidof(ICommandText), reinterpret_cast<IUnknown **>(&command));
    if (SUCCEEDED(hr))
        hr = command->SetCommandText(DBGUID_DEFAULT, reinterpret_cast<LPCWSTR>(sql.utf16()));
    if (SUCCEEDED(hr))
        hr = command->Execute(nullptr, __uuidof(IRowset), nullptr, nullptr, reinterpret_cast<IUnknown **>(&rowset));
    if (SUCCEEDED(hr) && rowset)
        hr = rowset->QueryInterface(__uuidof(IAccessor), reinterpret_cast<void **>(&accessor));
    if (SUCCEEDED(hr) && accessor) {
        DBBINDING bindings[kColumns] = {};
        for (int i = 0; i < kColumns; ++i) {
            DBBINDING &b = bindings[i];
            b.iOrdinal = i + 1;
            b.obValue = offsetof(Row, columns) + i * sizeof(Column) + offsetof(Column, value);
            b.obLength = offsetof(Row, columns) + i * sizeof(Column) + offsetof(Column, length);
            b.obStatus = offsetof(Row, columns) + i * sizeof(Column) + offsetof(Column, status);
            b.dwPart = DBPART_VALUE | DBPART_LENGTH | DBPART_STATUS;
            b.dwMemOwner = DBMEMOWNER_CLIENTOWNED;
            b.eParamIO = DBPARAMIO_NOTPARAM;
            b.cbMaxLen = sizeof(Column::value);
            b.wType = DBTYPE_WSTR;
        }
        hr = accessor->CreateAccessor(DBACCESSOR_ROWDATA, kColumns, bindings, sizeof(Row), &handle, nullptr);
    }
    if (SUCCEEDED(hr) && handle != DB_NULL_HACCESSOR) {
        auto row = std::make_unique<Row>();
        for (;;) {
            HROW rows[32];
            HROW *p = rows;
            DBCOUNTITEM got = 0;
            const HRESULT next = rowset->GetNextRows(DB_NULL_HCHAPTER, 0, 32, &got, &p);
            for (DBCOUNTITEM i = 0; i < got; ++i) {
                *row = {};
                if (FAILED(rowset->GetData(rows[i], handle, row.get())))
                    continue;
                QString url = columnText(row->columns[0]);
                if (!url.startsWith(QLatin1String("file:"), Qt::CaseInsensitive))
                    continue;
                const QString path = QDir::toNativeSeparators(url.mid(5));
                const QString name = columnText(row->columns[1]);
                const bool isDir = columnText(row->columns[2]) == QLatin1String("Directory");
                const QString folder = QDir::toNativeSeparators(QFileInfo(path).path());
                out.append(QVariantMap{
                    {QStringLiteral("path"), path},
                    {QStringLiteral("name"), name.isEmpty() ? QFileInfo(path).fileName() : name},
                    {QStringLiteral("folder"), folder},
                    {QStringLiteral("isDir"), isDir},
                    {QStringLiteral("icon"), QStringLiteral("image://icon/file/")
                                                 + QString::fromLatin1(QUrl::toPercentEncoding(path))},
                });
            }
            if (got > 0)
                rowset->ReleaseRows(got, rows, nullptr, nullptr, nullptr);
            if (next != S_OK || got == 0)
                break;
        }
    }
    if (FAILED(hr))
        *error = QStringLiteral("Windows Search に問い合わせできませんでした (%1)").arg(hresultText(hr));

    if (handle != DB_NULL_HACCESSOR)
        accessor->ReleaseAccessor(handle, nullptr);
    release(accessor);
    release(rowset);
    release(command);
    release(creator);
    release(session);
    if (init) {
        init->Uninitialize();
        release(init);
    }
    return out;
}

// ShellExecute and friends can block for a second or more; keep them off the GUI thread.
template<typename Fn>
void runShell(Fn &&fn)
{
    std::thread([fn = std::forward<Fn>(fn)] {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        fn();
        if (SUCCEEDED(com))
            CoUninitialize();
    }).detach();
}

}  // namespace

FileSearch::FileSearch(QObject *parent)
    : QObject(parent)
{
}

void FileSearch::setLimit(int limit)
{
    limit = qBound(1, limit, 1000);
    if (limit == m_limit)
        return;
    m_limit = limit;
    emit limitChanged();
}

void FileSearch::search(const QString &text)
{
    const quint64 generation = ++m_generation;
    static const QRegularExpression space(QStringLiteral("\\s+"));
    const QStringList words = text.split(space, Qt::SkipEmptyParts);
    if (words.isEmpty()) {
        applyResult(generation, text, {}, {});
        return;
    }
    if (!m_busy) {
        m_busy = true;
        emit busyChanged();
    }
    QPointer<FileSearch> self(this);
    const int limit = m_limit;
    std::thread([self, generation, text, words, limit] {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        QString error;
        QVariantList results = queryIndex(words, limit, &error);
        if (SUCCEEDED(com))
            CoUninitialize();
        postToGui(self, [generation, text, results = std::move(results), error](FileSearch *s) {
            s->applyResult(generation, text, results, error);
        });
    }).detach();
}

void FileSearch::applyResult(quint64 generation, const QString &query, const QVariantList &results,
                             const QString &error)
{
    if (generation != m_generation)
        return;  // a newer search is running
    if (m_busy) {
        m_busy = false;
        emit busyChanged();
    }
    if (!error.isEmpty())
        qWarning().noquote() << "FileSearch:" << error;
    m_query = query;
    m_results = results;
    m_error = error;
    emit resultsChanged();
}

bool FileSearch::open(const QString &path)
{
    if (!QFileInfo::exists(path))
        return false;
    const std::wstring file = QDir::toNativeSeparators(path).toStdWString();
    runShell([file] {
        const auto result = reinterpret_cast<INT_PTR>(
            ShellExecuteW(nullptr, nullptr, file.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
        if (result <= 32)
            qWarning().noquote() << "FileSearch: failed to open" << QString::fromStdWString(file) << "error" << result;
    });
    return true;
}

bool FileSearch::reveal(const QString &path)
{
    if (!QFileInfo::exists(path))
        return false;
    const std::wstring file = QDir::toNativeSeparators(path).toStdWString();
    runShell([file] {
        PIDLIST_ABSOLUTE item = ILCreateFromPathW(file.c_str());
        if (!item)
            return;
        const HRESULT hr = SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
        if (FAILED(hr))
            qWarning().noquote() << "FileSearch: failed to reveal" << QString::fromStdWString(file);
        ILFree(item);
    });
    return true;
}

}  // namespace winq

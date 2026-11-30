#include "readwise.h"
#include "support/qt_compat.h"
#include <QJsonArray>
#include <QRegularExpression>
#include <cmath>

namespace kobalt::readwise {
bool isServer(const QUrl &url)
{
    return url.scheme() == "https" && url.host() == "readwise.io"
            && (url.path().isEmpty() || url.path() == "/") && url.port(-1) == -1
            && url.userInfo().isEmpty() && !url.hasQuery() && !url.hasFragment();
}

QString bookId(const QString &link)
{
    auto id = link.trimmed();
    if (id.contains("://")) {
        const QUrl url(id);
        if (url.scheme() != "https" || url.host() != "read.readwise.io" || !url.userInfo().isEmpty()
            || url.port(-1) != -1 || url.hasQuery() || url.hasFragment())
            return { };
        const auto parts = url.path().split('/', qt::skipEmptyParts);
        const bool location = parts.size() == 3
                && QStringList{ "new", "later", "archive", "feed" }.contains(parts.first());
        if ((!location && parts.size() != 2) || parts.at(parts.size() - 2) != "read")
            return { };
        id = parts.last();
    }
    static const QRegularExpression valid(QStringLiteral("^[A-Za-z0-9_-]{20,64}$"));
    return valid.match(id).hasMatch() ? id : QString();
}

bool validToken(const QByteArray &token)
{
    if (token.isEmpty() || token.size() > 1024)
        return false;
    for (const char ch : token)
        if (ch <= 32 || ch >= 127)
            return false;
    return true;
}

QString position(double value)
{
    return QStringLiteral("readwise:") + QString::number(value, 'g', 17);
}

bool fraction(const QString &location, double *value)
{
    if (!location.startsWith("readwise:"))
        return false;
    bool ok = false;
    const auto number = location.mid(9).toDouble(&ok);
    if (!ok || !std::isfinite(number) || number < 0 || number > 1)
        return false;
    *value = number;
    return true;
}

bool sameFraction(double a, double b)
{
    return std::isfinite(a) && std::isfinite(b) && std::abs(a - b) < 0.000001;
}

bool parseBook(const QJsonObject &response, const QString &expectedId, Book *book)
{
    const auto results = response.value("results");
    if (!results.isArray() || results.toArray().size() != 1)
        return false;
    const auto object = results.toArray().first().toObject();
    if (object.value("id").toString() != expectedId || object.value("category").toString() != "epub"
        || object.value("is_deleted").toBool())
        return false;
    const auto progress = object.value("reading_progress");
    if (!progress.isNull()
        && (!progress.isDouble() || !std::isfinite(progress.toDouble()) || progress.toDouble() < 0
            || progress.toDouble() > 1))
        return false;
    *book = { expectedId, progress.toDouble(), progress.isDouble(),
              object.value("title").toString(), object.value("author").toString() };
    return true;
}

QString normalized(const QString &text)
{
    auto result = text.normalized(QString::NormalizationForm_KC).toCaseFolded();
    static const QRegularExpression separators(QStringLiteral("[^\\p{L}\\p{N}]+"));
    result.replace(separators, QStringLiteral(" "));
    return result.simplified();
}

bool parseLibraryPage(const QJsonObject &response, QVector<Book> *books, QString *cursor)
{
    if (!response.value("results").isArray())
        return false;
    const auto next = response.value("nextPageCursor");
    if (!next.isNull() && !next.isString())
        return false;
    *cursor = next.toString();
    if (cursor->size() > 2048)
        return false;
    for (const auto &value : response.value("results").toArray()) {
        if (!value.isObject())
            return false;
        const auto object = value.toObject();
        if (object.value("is_deleted").toBool() || object.value("category").toString() != "epub")
            continue;
        Book book;
        const auto id = object.value("id").toString();
        if (bookId(id) != id || id.isEmpty()
            || !parseBook(qt::object({ { "results", qt::array({ object }) } }), id, &book)
            || normalized(book.title).isEmpty())
            return false;
        books->append(book);
    }
    return true;
}

QString matchingBook(const QVector<Book> &books, const QString &title, const QString &author)
{
    const auto wantedTitle = normalized(title), wantedAuthor = normalized(author);
    if (wantedTitle.isEmpty() || wantedAuthor.isEmpty())
        return { };
    QString result;
    for (const auto &book : books) {
        if (normalized(book.title) != wantedTitle || normalized(book.author) != wantedAuthor)
            continue;
        if (!result.isEmpty() && result != book.id)
            return { };
        result = book.id;
    }
    return result;
}
} // namespace kobalt::readwise

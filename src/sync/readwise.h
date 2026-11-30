#pragma once
#include <QJsonObject>
#include <QUrl>
#include <QVector>

namespace kobalt::readwise {
// Readwise is a fixed HTTPS origin. A pasted book link never selects an API host.
bool isServer(const QUrl &url);
QString bookId(const QString &link);
bool validToken(const QByteArray &token);
QString position(double fraction);
bool fraction(const QString &position, double *value);
bool sameFraction(double a, double b);

struct Book
{
    QString id;
    double progress = 0;
    bool hasProgress = false;
    QString title, author;
};

QString normalized(const QString &text);
bool parseLibraryPage(const QJsonObject &response, QVector<Book> *books, QString *cursor);
QString matchingBook(const QVector<Book> &books, const QString &title, const QString &author);

// Only an explicitly linked EPUB can be read or updated. Empty/ambiguous replies fail closed.
bool parseBook(const QJsonObject &response, const QString &expectedId, Book *book);
} // namespace kobalt::readwise

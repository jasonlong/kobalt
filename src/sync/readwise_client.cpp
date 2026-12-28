#include "kosync.h"
#include "readwise.h"
#include "support/strings.h"
#include <cmath>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QUrlQuery>

namespace kobalt::kosync {
namespace rw = kobalt::readwise;

namespace {
struct LibraryCache
{
    QByteArray identity;
    QVector<rw::Book> books;
    QElapsedTimer age;
};

LibraryCache &libraryCache()
{
    static LibraryCache cache;
    return cache;
}

QString bookPath(const QString &id)
{
    return QStringLiteral("/api/v3/list/?id=") + id + QStringLiteral("&withHtmlContent=false");
}

QString invalidBook()
{
    return strings::get("readwise.invalid_book");
}
} // namespace

bool Client::readwise() const
{
    return rw::isServer(server_);
}

QString Client::readwiseBook() const
{
    return readwiseBooks_.value(QString::fromLatin1(activeDocument_))
            .toObject()
            .value("id")
            .toString();
}

void Client::loginReadwise(const QString &link, const QString &token, Done done)
{
    const auto id = rw::bookId(link);
    if ((!link.trimmed().isEmpty() && id.isEmpty())
        || (!id.isEmpty() && activeDocument_.isEmpty())) {
        done(invalidBook());
        return;
    }
    const auto key = token.isEmpty() && readwise() ? key_ : "Token " + token.toLatin1();
    if (!key.startsWith("Token ") || !rw::validToken(key.mid(6))) {
        done(strings::get("readwise.invalid_token"));
        return;
    }
    const QUrl server(QStringLiteral("https://readwise.io"));
    const auto document = activeDocument_;
    const auto path = id.isEmpty()
            ? QStringLiteral("/api/v3/list/?category=epub&withHtmlContent=false&limit=100")
            : bookPath(id);
    transport_.request(
            "GET", path, server, {}, key, {},
            [this, id, key, server, document, done](int, QJsonObject response, QString error) {
                rw::Book book;
                if (error.isEmpty()) {
                    QVector<rw::Book> books;
                    QString cursor;
                    const bool valid = id.isEmpty()
                            ? rw::parseLibraryPage(response, &books, &cursor)
                            : rw::parseBook(response, id, &book);
                    if (!valid)
                        error = invalidBook();
                }
                if (!error.isEmpty()) {
                    done(error);
                    return;
                }
                const auto previous = readwiseBooks_;
                if (key != key_)
                    readwiseBooks_ = {};
                const auto hash = QString::fromLatin1(document);
                auto mapping = readwiseBooks_.value(hash).toObject();
                if (mapping.value("id").toString() != id)
                    mapping = {};
                mapping["id"] = id;
                if (!id.isEmpty())
                    readwiseBooks_[hash] = mapping;
                if (!save(server, QStringLiteral("Readwise"), key, Mode::Automatic, {}, deviceName_,
                          false, false, manualExplanation_, schedule_, QStringLiteral("readwise"),
                          ServerType::Automatic)) {
                    readwiseBooks_ = previous;
                    done(strings::get("kosync.storage_error"));
                    return;
                }
                done({});
            });
}

void Client::pullReadwise(const QByteArray &document, std::function<void(Progress, QString)> done)
{
    activeDocument_ = document;
    readwiseFraction_ = -1;
    const auto id = rw::bookId(readwiseBook());
    if (!signedIn()) {
        done({}, strings::get("readwise.link_book"));
        return;
    }
    if (id.isEmpty()) {
        if (rw::normalized(readwiseMetadata_.title).isEmpty()
            || rw::normalized(readwiseMetadata_.authors).isEmpty()) {
            done({}, strings::get("readwise.no_match"));
            return;
        }
        readwiseLibrary([this, document, done](QVector<rw::Book> books, QString error) {
            const auto match =
                    rw::matchingBook(books, readwiseMetadata_.title, readwiseMetadata_.authors);
            if (error.isEmpty() && match.isEmpty())
                error = strings::get("readwise.no_match");
            if (!error.isEmpty()) {
                done({}, error);
                return;
            }
            linkReadwiseBook(match, [this, document, done](QString error) {
                if (!error.isEmpty())
                    done({}, error);
                else
                    pullReadwise(document, done);
            });
        });
        return;
    }
    transport_.request(
            "GET", bookPath(id), server_, {}, key_, {},
            [this, id, document, done](int, QJsonObject response, QString error) {
                rw::Book book;
                if (error.isEmpty() && !rw::parseBook(response, id, &book))
                    error = invalidBook();
                if (!error.isEmpty()) {
                    done({}, error);
                    return;
                }
                readwiseHasProgress_ = book.hasProgress;
                readwiseFraction_ = book.progress;
                Progress remote;
                if (book.hasProgress) {
                    remote.found = true;
                    remote.percentage = book.progress;
                    remote.device = QStringLiteral("Readwise Books / Reader");
                    remote.deviceId = QStringLiteral("readwise");
                    remote.position = rw::position(book.progress);
                    // Reader's updated_at also changes on open and metadata edits.
                    // Compare the actual fraction against our last acknowledged write,
                    // and return the exact local anchor for an unchanged remote value.
                    const auto mapping =
                            readwiseBooks_.value(QString::fromLatin1(document)).toObject();
                    if (mapping.value("fraction").isDouble()
                        && rw::sameFraction(mapping.value("fraction").toDouble(), book.progress)
                        && !mapping.value("position").toString().isEmpty()) {
                        remote.position = mapping.value("position").toString();
                        remote.deviceId = deviceId_;
                        remote.device = deviceName();
                    }
                }
                done(remote, {});
            });
}

void Client::pushReadwise(const QByteArray &document, const Progress &progress, Done done)
{
    const auto id = rw::bookId(readwiseBook());
    if (!signedIn() || id.isEmpty() || document != activeDocument_ || readwiseFraction_ < 0
        || progress.position.isEmpty() || !std::isfinite(progress.percentage)
        || progress.percentage < 0 || progress.percentage > 1) {
        done(strings::get("readwise.link_book"));
        return;
    }
    // Recheck before writing: a phone may have read further while the conflict
    // dialog was visible. Reader has no conditional progress-update API.
    const auto expected = readwiseFraction_;
    const bool expectedProgress = readwiseHasProgress_;
    transport_.request(
            "GET", bookPath(id), server_, {}, key_, {},
            [this, id, document, progress, expected, expectedProgress,
             done](int, QJsonObject response, QString error) {
                rw::Book book;
                if (error.isEmpty() && !rw::parseBook(response, id, &book))
                    error = invalidBook();
                if (error.isEmpty()
                    && (book.hasProgress != expectedProgress
                        || (book.hasProgress && !rw::sameFraction(book.progress, expected))))
                    error = strings::get("readwise.changed");
                if (!error.isEmpty()) {
                    done(error);
                    return;
                }
                QJsonObject update;
                update["reading_progress"] = progress.percentage;
                transport_.request(
                        "PATCH", QStringLiteral("/api/v3/update/") + id + '/', server_, {}, key_,
                        update,
                        [this, id, document, progress, done](int, QJsonObject result,
                                                             QString error) {
                            if (error.isEmpty() && result.value("id").toString() != id)
                                error = strings::get("kosync.invalid_response");
                            if (error.isEmpty())
                                rememberReadwise(document, progress.position, progress.percentage);
                            done(error);
                        },
                        false);
            });
}

void Client::acceptedPosition(const QString &position)
{
    if (readwise() && readwiseFraction_ >= 0)
        rememberReadwise(activeDocument_, position, readwiseFraction_);
}

void Client::readwiseSource(const QString &id, std::function<void(QUrl, QString)> done)
{
    if (!readwise() || !signedIn() || rw::bookId(id) != id || id.isEmpty()) {
        done({}, invalidBook());
        return;
    }
    transport_.request("GET", bookPath(id) + QStringLiteral("&withRawSourceUrl=true"), server_, {},
                       key_, {}, [id, done](int, QJsonObject result, QString error) {
                           rw::Book book;
                           if (error.isEmpty() && !rw::parseBook(result, id, &book))
                               error = invalidBook();
                           QUrl source;
                           if (error.isEmpty()) {
                               const auto value = result.value("results")
                                                          .toArray()
                                                          .first()
                                                          .toObject()
                                                          .value("raw_source_url")
                                                          .toString();
                               source = QUrl(value, QUrl::StrictMode);
                               const auto host = source.host();
                               const bool assetHost = host == "readwise-assets.s3.amazonaws.com"
                                       || (host.startsWith("readwise-assets.s3.")
                                           && host.endsWith(".amazonaws.com"));
                               if (value.size() > 8192 || source.scheme() != "https" || !assetHost
                                   || !source.userInfo().isEmpty() || source.port(443) != 443
                                   || source.hasFragment())
                                   error = strings::get("readwise.download_unavailable");
                           }
                           done(error.isEmpty() ? source : QUrl(), error);
                       });
}

void Client::readwiseLibrary(ReadwiseLibrary done, bool refresh)
{
    if (!readwise() || !signedIn()) {
        done({}, strings::get("readwise.invalid_token"));
        return;
    }
    if (busy()) {
        done({}, strings::get("kosync.busy"));
        return;
    }
    auto &cache = libraryCache();
    const auto identity = QCryptographicHash::hash(key_, QCryptographicHash::Sha256);
    if (!refresh && cache.identity == identity && cache.age.isValid()
        && cache.age.elapsed() < 300000) {
        // A stale negative must not hide a book just uploaded from the phone.
        if (rw::matchingBook(cache.books, readwiseMetadata_.title, readwiseMetadata_.authors)
                    .isEmpty())
            refresh = true;
        else {
            done(cache.books, {});
            return;
        }
    }
    fetchReadwiseLibrary(key_, {}, {}, {}, done);
}

void Client::fetchReadwiseLibrary(const QByteArray &key, QVector<rw::Book> books,
                                  QSet<QString> cursors, const QString &cursor,
                                  ReadwiseLibrary done)
{
    QString path = QStringLiteral("/api/v3/list/?category=epub&withHtmlContent=false&limit=100");
    if (!cursor.isEmpty())
        path += QStringLiteral("&pageCursor=")
                + QString::fromLatin1(QUrl::toPercentEncoding(cursor));
    transport_.request(
            "GET", path, server_, {}, key, {},
            [this, key, books, cursors, done](int, QJsonObject response, QString error) mutable {
                QVector<rw::Book> page;
                QString next;
                if (error.isEmpty() && !rw::parseLibraryPage(response, &page, &next))
                    error = strings::get("kosync.invalid_response");
                QSet<QString> ids;
                for (const auto &book : books)
                    ids.insert(book.id);
                for (const auto &book : page) {
                    if (ids.contains(book.id))
                        error = strings::get("kosync.invalid_response");
                    ids.insert(book.id);
                    books.append(book);
                }
                if (error.isEmpty()
                    && (!next.isEmpty() && (cursors.contains(next) || cursors.size() >= 9)))
                    error = strings::get("readwise.library_limit");
                if (error.isEmpty() && books.size() > 1000)
                    error = strings::get("readwise.library_limit");
                if (!error.isEmpty()) {
                    done({}, error);
                    return;
                }
                if (!next.isEmpty()) {
                    cursors.insert(next);
                    fetchReadwiseLibrary(key, books, cursors, next, done);
                    return;
                }
                auto &cache = libraryCache();
                cache.identity = QCryptographicHash::hash(key, QCryptographicHash::Sha256);
                cache.books = books;
                cache.age.start();
                done(books, {});
            });
}
} // namespace kobalt::kosync

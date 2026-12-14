#include "kosync.h"
#include "storage/readwise_sessions.h"
#include "storage/record_writer.h"
#include "support/qt_compat.h"
#include "support/strings.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QUrlQuery>
#include <memory>

namespace kobalt::kosync {
namespace {
using Session = storage::ReadwiseSessionRecord;

storage::RecordWriter &sessionWriter()
{
    static auto *writer = new storage::RecordWriter(storage::RecordWriter::Delivery::All);
    return *writer;
}

QString iso(qint64 milliseconds)
{
    return QDateTime::fromMSecsSinceEpoch(milliseconds)
            .toUTC()
            .toString(QStringLiteral("yyyy-MM-dd'T'HH:mm:ss'Z'"));
}

QString encoded(const QString &value)
{
    return QString::fromLatin1(QUrl::toPercentEncoding(value));
}

QString accountIdentity(const QByteArray &key)
{
    return QString::fromLatin1(QCryptographicHash::hash(key, QCryptographicHash::Sha256).toHex());
}

QString profileDirectory(const QString &account)
{
    return QFileInfo(account).absolutePath();
}

bool optionalMiddleInitial(const QString &left, const QString &right)
{
    const auto a = kobalt::readwise::normalized(left);
    const auto b = kobalt::readwise::normalized(right);
    const auto withoutInitials = [](const QString &name) {
        auto parts = name.split(' ');
        for (int index = parts.size() - 2; index > 0; --index)
            if (parts[index].size() == 1 && parts[index].at(0).isLetter())
                parts.removeAt(index);
        return parts.join(' ');
    };
    const auto shortA = withoutInitials(a), shortB = withoutInitials(b);
    // Explicitly different initials identify different authors. Only accept
    // an omitted initial, with the rest of the full name unchanged.
    return !shortA.isEmpty() && shortA == shortB && (shortA == a || shortB == b);
}

QJsonObject sessionRequest(const Session &session, qint64 book, QString device)
{
    device.replace(QStringLiteral(" Colour"), QString());
    if (device.startsWith("Kobo "))
        device.remove(0, 5);
    device.remove(QStringLiteral(" (Kobalt)"));
    device.remove(QStringLiteral(" (modded Kobalt)"));
    device += QStringLiteral(" (modded Kobalt)");
    device.truncate(100);
    const auto wall = session.ended / 1000 - session.started / 1000;
    const auto active = qMin(wall, session.active / 1000);
    return qt::object({ { "book_id", double(book) },
                        { "started_at", iso(session.started) },
                        { "ended_at", iso(session.ended) },
                        { "paused_seconds", double(wall - active) },
                        { "format", QStringLiteral("ebook") },
                        { "percent_at_start", session.startFraction },
                        { "percent_at_end", session.endFraction },
                        { "publish_to_feed", true },
                        { "device",
                          qt::object({ { "vendor", QStringLiteral("Kobo") },
                                       { "type", QStringLiteral("E-Reader") },
                                       { "model", device } }) } });
}

bool sameSession(const QJsonObject &remote, const QJsonObject &request)
{
    return remote.value("book_id") == request.value("book_id")
            && !remote.value("is_deleted").toBool() && remote.value("format").toString() == "ebook"
            && QDateTime::fromString(remote.value("started_at").toString(), Qt::ISODate)
            == QDateTime::fromString(request.value("started_at").toString(), Qt::ISODate)
            && QDateTime::fromString(remote.value("ended_at").toString(), Qt::ISODate)
            == QDateTime::fromString(request.value("ended_at").toString(), Qt::ISODate)
            && remote.value("paused_seconds").toInt() == request.value("paused_seconds").toInt()
            && remote.value("percent_at_start").isDouble()
            && remote.value("percent_at_end").isDouble()
            && kobalt::readwise::sameFraction(remote.value("percent_at_start").toDouble(),
                                              request.value("percent_at_start").toDouble())
            && kobalt::readwise::sameFraction(remote.value("percent_at_end").toDouble(),
                                              request.value("percent_at_end").toDouble());
}
} // namespace

void Client::readwiseSessionWork(std::function<bool()> work, Done done)
{
    readwiseSessionPending_ = true;
    const auto epoch = readwiseEpoch_;
    QPointer<Client> guard(this);
    sessionWriter().post(std::move(work), [guard, epoch, done](bool ok) {
        qt::invoke(
                QCoreApplication::instance(),
                [guard, epoch, done, ok] {
                    if (!guard || epoch != guard->readwiseEpoch_)
                        return;
                    guard->readwiseSessionPending_ = false;
                    done(ok ? QString() : strings::get("kosync.storage_error"));
                },
                Qt::QueuedConnection);
    });
}

void Client::syncReadwiseSessions(Done done, int limit)
{
    if (!readwise() || !signedIn() || busy()) {
        done(strings::get("kosync.busy"));
        return;
    }
    readwiseSessionCount_ = 0;
    readwiseSessionBatch(limit, std::move(done));
}

void Client::readwiseSessionBatch(int remaining, Done done)
{
    if (remaining <= 0) {
        done({});
        return;
    }
    auto record = std::make_shared<Session>();
    auto found = std::make_shared<bool>(false);
    readwiseSessionWork(
            [directory = profileDirectory(accountPath_), record, found] {
                return storage::nextReadwiseSession(directory, record.get(), found.get());
            },
            [this, record, found, done, remaining](QString error) {
                if (!error.isEmpty() || !*found) {
                    done(error);
                    return;
                }
                if (!record->delivery.isEmpty()
                    && record->delivery.value("account").toString() != accountIdentity(key_)) {
                    done(strings::get("readwise.session_account_changed"));
                    return;
                }
                const auto completed = [this, remaining, done](QString error) {
                    if (!error.isEmpty()) {
                        done(error);
                        return;
                    }
                    ++readwiseSessionCount_;
                    readwiseSessionBatch(remaining - 1, done);
                };
                if (record->delivery.value("request").isObject())
                    checkReadwiseSession(*record, completed);
                else
                    findReadwiseSessionBook(*record, {}, 0, 0, {}, completed);
            });
}

void Client::findReadwiseSessionBook(Session record, const QString &cursor, qint64 match,
                                     qint64 ebookMatch, QSet<QString> cursors, Done done)
{
    auto path = QStringLiteral("/books/api/v1/books?limit=100");
    if (!cursor.isEmpty())
        path += QStringLiteral("&cursor=") + encoded(cursor);
    transport_.request(
            "GET", path, server_, {}, key_, {},
            [this, record, match, ebookMatch, cursors, done](int, QJsonObject result,
                                                             QString error) mutable {
                if (error.isEmpty()
                    && (!result.value("results").isArray()
                        || (!result.value("next").isNull() && !result.value("next").isString())))
                    error = strings::get("kosync.invalid_response");
                for (const auto &value : result.value("results").toArray()) {
                    const auto book = value.toObject();
                    if (book.value("status").toString() == "deleted"
                        || kobalt::readwise::normalized(book.value("title").toString())
                                != kobalt::readwise::normalized(record.title))
                        continue;
                    const auto id = qint64(book.value("id").toDouble());
                    const auto author = book.value("author").toString();
                    if (kobalt::readwise::normalized(author)
                        == kobalt::readwise::normalized(record.author)) {
                        if (id <= 0 || (match && match != id))
                            error = strings::get("readwise.session_no_book");
                        match = id;
                    } else if (book.value("product").toObject().value("format").toString()
                                       == "ebook"
                               && optionalMiddleInitial(author, record.author)) {
                        ebookMatch = id > 0 && (!ebookMatch || ebookMatch == id) ? id : -1;
                    }
                }
                const auto next = result.value("next");
                if (!error.isEmpty()) {
                    done(error);
                    return;
                }
                if (!next.toString().isEmpty()) {
                    const QUrl url(next.toString());
                    const auto cursor = QUrlQuery(url).queryItemValue("cursor");
                    if (url.scheme() != "https" || url.host() != "readwise.io"
                        || url.path() != "/books/api/v1/books" || !url.userInfo().isEmpty()
                        || cursor.isEmpty() || cursor.size() > 512 || cursors.contains(cursor)
                        || cursors.size() >= 9) {
                        done(strings::get("readwise.library_limit"));
                        return;
                    }
                    cursors.insert(cursor);
                    findReadwiseSessionBook(record, cursor, match, ebookMatch, cursors, done);
                    return;
                }
                if (!match && ebookMatch > 0)
                    match = ebookMatch;
                if (!match) {
                    done(strings::get("readwise.session_no_book"));
                    return;
                }
                record.delivery["account"] = accountIdentity(key_);
                record.delivery["request"] = sessionRequest(record, match, deviceName());
                record.delivery["state"] = QStringLiteral("prepared");
                checkReadwiseSession(record, done);
            });
}

void Client::checkReadwiseSession(Session record, Done done)
{
    const auto body = record.delivery.value("request").toObject();
    const auto path = QStringLiteral("/books/api/v1/sessions?book_ids=")
            + QString::number(qint64(body.value("book_id").toDouble()))
            + QStringLiteral("&started_after=") + encoded(iso(record.started / 1000 * 1000 - 1000))
            + QStringLiteral("&started_before=") + encoded(iso(record.started / 1000 * 1000 + 1000))
            + QStringLiteral("&limit=100");
    transport_.request(
            "GET", path, server_, {}, key_, {},
            [this, record, body, done](int, QJsonObject result, QString error) mutable {
                if (error.isEmpty()
                    && (!result.value("results").isArray()
                        || (!result.value("next").isNull() && !result.value("next").isString())))
                    error = strings::get("kosync.invalid_response");
                if (!error.isEmpty()) {
                    done(error);
                    return;
                }
                for (const auto &value : result.value("results").toArray()) {
                    if (!sameSession(value.toObject(), body))
                        continue;
                    if (value.toObject().value("id").toDouble() <= 0) {
                        done(strings::get("kosync.invalid_response"));
                        return;
                    }
                    record.delivery["remote_id"] = value.toObject().value("id");
                    readwiseSessionWork(
                            [directory = profileDirectory(accountPath_), record] {
                                return storage::saveReadwiseSessionDelivery(directory, record.id,
                                                                            record.delivery, true);
                            },
                            done);
                    return;
                }
                if (!result.value("next").isNull() && !result.value("next").toString().isEmpty()) {
                    done(strings::get("readwise.session_unconfirmed"));
                    return;
                }
                if (record.delivery.value("state").toString() == "uncertain") {
                    done(strings::get("readwise.session_unconfirmed"));
                    return;
                }
                sendReadwiseSession(record, done);
            });
}

void Client::sendReadwiseSession(Session record, Done done)
{
    // A known rejection may have been queued by the older private-session
    // build. Only a confirmed-absent request reaches this send path; uncertain
    // deliveries still require reconciliation instead of another POST.
    auto body = record.delivery.value("request").toObject();
    body["publish_to_feed"] = true;
    record.delivery["request"] = body;
    record.delivery["state"] = QStringLiteral("uncertain");
    readwiseSessionWork(
            [directory = profileDirectory(accountPath_), record] {
                return storage::saveReadwiseSessionDelivery(directory, record.id, record.delivery);
            },
            [this, record, done](QString error) mutable {
                if (!error.isEmpty()) {
                    done(error);
                    return;
                }
                const auto item = record.delivery.value("request").toObject();
                transport_.request(
                        "POST", QStringLiteral("/books/api/v1/sessions"), server_, {}, key_,
                        qt::object({ { "items", qt::array({ item }) } }),
                        [this, record, done](int status, QJsonObject response,
                                             QString error) mutable {
                            const auto results = response.value("results").toArray();
                            const auto result = results.size() == 1 ? results.first().toObject()
                                                                    : QJsonObject();
                            const auto outcome = result.value("status").toString();
                            if (error.isEmpty() && (outcome == "created" || outcome == "existing")
                                && result.value("session_id").toDouble() > 0) {
                                record.delivery["remote_id"] = result.value("session_id");
                                readwiseSessionWork(
                                        [directory = profileDirectory(accountPath_), record] {
                                            return storage::saveReadwiseSessionDelivery(
                                                    directory, record.id, record.delivery, true);
                                        },
                                        done);
                                return;
                            }
                            const bool rejected = (status >= 400 && status < 500)
                                    || (status == 200 && outcome == "error")
                                    || error == strings::get("kosync.dns_error")
                                    || error == strings::get("kosync.connection_refused")
                                    || error == strings::get("kosync.tls_error");
                            if (!rejected) {
                                done(strings::get("readwise.session_unconfirmed"));
                                return;
                            }
                            record.delivery["state"] = QStringLiteral("retry");
                            const auto failure = error.isEmpty()
                                    ? strings::get("readwise.session_rejected")
                                    : error;
                            readwiseSessionWork(
                                    [directory = profileDirectory(accountPath_), record] {
                                        return storage::saveReadwiseSessionDelivery(
                                                directory, record.id, record.delivery);
                                    },
                                    [done, failure](QString error) {
                                        done(error.isEmpty() ? failure : error);
                                    });
                        },
                        false);
            });
}
} // namespace kobalt::kosync

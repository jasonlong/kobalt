#include "sync/sync_coordinator.h"
#include "sync/kosync.h"
#include "storage/reader_storage.h"
#include "storage/reading_history.h"
#include "storage/profile_database.h"
#include "storage/readwise_sessions.h"
#include "check.h"
#include "kosync_reply.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrlQuery>

using namespace kobalt;

namespace {
class Network final : public QNetworkAccessManager
{
public:
    int writes = 0, status = 200, pages = 0;
    bool longLibrary = false, lateDuplicate = false, repeatedCursor = false;
    bool commit = true, duplicate = false, invalidSessionList = false, middleInitial = false;
    QJsonObject sent;
    QJsonArray sessions;

protected:
    QNetworkReply *createRequest(Operation operation, const QNetworkRequest &request,
                                 QIODevice *data) override
    {
        require(request.url().host() == "readwise.io"
                        && request.rawHeader("Authorization") == "Token fixture-token",
                "session requests keep credentials on Readwise");
        QJsonObject result;
        int responseStatus = 200;
        if (operation == PostOperation) {
            ++writes;
            sent = QJsonDocument::fromJson(data->readAll())
                           .object()
                           .value("items")
                           .toArray()
                           .first()
                           .toObject();
            if (commit) {
                auto stored = sent;
                stored["id"] = 123456;
                sessions.append(stored);
            }
            responseStatus = status;
            result["results"] = QJsonArray{ QJsonObject{
                    { "status", status == 200 ? "created" : "error" }, { "session_id", 123456 } } };
        } else if (request.url().path() == "/api/v3/list/") {
            result["nextPageCursor"] = QJsonValue();
            result["results"] = QJsonArray{ QJsonObject{ { "id", "01m889j5q86dzfyy97cw53x0md" },
                                                         { "category", "epub" },
                                                         { "title", "Public Access Afterworld" },
                                                         { "author", "Jane Schoenbrun" },
                                                         { "reading_progress", 0.12 } } };
        } else if (request.url().path() == "/books/api/v1/books") {
            QJsonObject book{ { "id", 9601165 },
                              { "title", "Public Access Afterworld" },
                              { "author", "Jane Schoenbrun" },
                              { "status", "currently_reading" } };
            if (middleInitial) {
                book["author"] = QStringLiteral("Jane Q. Schoenbrun");
                book["product"] = QJsonObject{ { "format", "ebook" } };
            }
            QJsonArray books{ book };
            if (duplicate) {
                book["id"] = 9601166;
                books.append(book);
            }
            if (middleInitial) {
                book["id"] = 9601167;
                book["product"] = QJsonObject{ { "format", "hardback" } };
                books.append(book);
            }
            result = { { "results", books }, { "next", QJsonValue() } };
            ++pages;
            if (longLibrary) {
                const auto cursor = QUrlQuery(request.url()).queryItemValue("cursor");
                require(cursor == (pages == 1 ? QString() : QString::number(pages)),
                        "book lookup follows the next page cursor");
                QJsonArray page;
                if (pages == 3)
                    page.append(book);
                if (pages == 12 && lateDuplicate) {
                    book["id"] = 9601166;
                    page.append(book);
                }
                if (pages == 1) {
                    book["title"] = "Removed";
                    book["status"] = "deleted";
                    page.append(book);
                }
                result["results"] = page;
                if (pages < 12)
                    result["next"] = QString("https://readwise.io/books/api/v1/books?cursor=%1")
                                             .arg(repeatedCursor ? 2 : pages + 1);
            }
        } else {
            require(request.url().path() == "/books/api/v1/sessions",
                    "only session metadata is requested");
            result = { { "results", sessions }, { "next", QJsonValue() } };
            if (invalidSessionList)
                result["next"] = QJsonObject{ { "unexpected", true } };
        }
        return new test::KosyncReply(request, QJsonDocument(result).toJson(), responseStatus,
                                     QNetworkReply::NoError, this);
    }
};

template <typename Start>
void finish(Start start)
{
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop,
                     [] { require(false, "session fixture timed out"); });
    bool complete = false;
    timer.start(3000);
    start([&] {
        complete = true;
        loop.quit();
    });
    if (!complete)
        loop.exec();
}
} // namespace

// Finished session delivery preserves active time and reconciles uncertain responses without duplicate posts.
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    for (const auto &scenario :
         { QString("uncertain-backlog"), QString("missing-epub"), QString("position-choice"),
           QString("backlog"), QString("late-duplicate"), QString("cursor-loop"), QString("close"),
           QString("success"), QString("lost-response"), QString("unconfirmed"), QString("retry"),
           QString("ambiguous"), QString("invalid-session-list"), QString("short"),
           QString("middle-initial"), QString("ambiguous-initial"), QString("different-initial"),
           QString("clock-drift"), QString("clock-jump") }) {
        QTemporaryDir directory;
        storage::Paths paths;
        paths.directory = directory.path();
        require(storage::writeJson(
                        paths.syncAccount(),
                        { { "schema", 3 },
                          { "server", "https://readwise.io" },
                          { "username", "Readwise" },
                          { "key", "Token fixture-token" },
                          { "readwise_books",
                            QJsonObject{ { QString(32, 'a'),
                                           QJsonObject{ { "id", "01m889j5q86dzfyy97cw53x0md" },
                                                        { "position", "/end" },
                                                        { "fraction", 0.12 } } } } },
                          { "device_id", "session-fixture" },
                          { "automatic", true } }),
                "save session account fixture");
        qint64 utc = scenario == "clock-drift" ? 1796050000281 : 1796050000000;
        const qint64 active = scenario == "short" ? 10000
                : scenario == "clock-drift"       ? 1472141
                                                  : 120000;
        const qint64 wall = scenario == "short" ? 10000
                : scenario == "clock-drift"     ? 1471896
                : scenario == "clock-jump"      ? 90000
                                                : 180000;
        const int expectedPaused = scenario == "short" || scenario.startsWith("clock-") ? 0 : 60;
        ReadingHistory history(directory.path(), "book", QByteArray(64, 'a'), "book.epub",
                               "Public Access Afterworld",
                               scenario == "different-initial" ? "Jane R. Schoenbrun"
                                                               : "Jane Schoenbrun",
                               [&] { return utc; });
        history.start(0, "/begin", 0.1);
        utc += wall;
        history.update(active, "/end", 0.12);
        history.stop(active, "/end", 0.12);
        require(history.save(), "save a completed session with observed timing and progress");
        Network network;
        network.lateDuplicate = scenario == "late-duplicate";
        network.repeatedCursor = scenario == "cursor-loop";
        network.longLibrary =
                network.lateDuplicate || network.repeatedCursor || scenario == "backlog";
        if (scenario == "backlog") {
            ReadingHistory removed(directory.path(), "other", QByteArray(64, 'b'), "other.epub",
                                   "Removed", "Jane Schoenbrun", [&] { return utc; });
            removed.start(0, "/begin", 0.2);
            utc += wall;
            removed.stop(active, "/end", 0.3);
            require(removed.save(), "save a newer session for a deleted book");
        }
        network.status = scenario == "lost-response" || scenario == "unconfirmed" ? 500
                : scenario == "retry"                                             ? 429
                                                                                  : 200;
        network.commit = scenario != "unconfirmed" && scenario != "retry";
        network.duplicate = scenario == "ambiguous" || scenario == "ambiguous-initial";
        network.invalidSessionList = scenario == "invalid-session-list";
        network.middleInitial = scenario.endsWith("initial");
        {
            kosync::Client client(paths.syncAccount(), nullptr, &network);
            client.setDefaultDeviceName("Kobo Libra Colour (Kobalt)");
            QString error;
            const auto sync = [&] {
                finish([&](auto done) {
                    client.syncReadwiseSessions([&, done](QString e) {
                        error = e;
                        done();
                    });
                });
            };
            if (scenario == "uncertain-backlog") {
                ReadingHistory newer(directory.path(), "newer", QByteArray(64, 'c'), "newer.epub",
                                     "Public Access Afterworld", "Jane Schoenbrun",
                                     [&] { return utc; });
                newer.start(0, "/begin", 0.2);
                utc += wall;
                newer.stop(active, "/end", 0.3);
                require(newer.save(), "queue a second session before losing confirmation");
                network.status = 500;
                network.commit = false;
                finish([&](auto done) {
                    client.syncReadwiseSessions(
                            [&, done](QString e) {
                                error = e;
                                done();
                            },
                            1);
                });
                require(!error.isEmpty() && network.writes == 1, "first attempt was unconfirmed");
                network.status = 200;
                network.commit = true;
                sync();
                require(!error.isEmpty() && network.writes == 2 && network.sessions.size() == 1
                                && network.sent.value("percent_at_start").toDouble() == 0.1,
                        "pending confirmation does not block older sessions or retry the uncertain POST");
                sync();
                require(network.writes == 2, "neither delivery is posted again");
            } else if (scenario == "close" || scenario == "missing-epub"
                       || scenario == "position-choice") {
                using Sync = kosync::SyncCoordinator;
                Sync::Context context;
                context.document = QByteArray(32, scenario == "close" ? 'a' : 'b');
                if (scenario == "position-choice")
                    context.metadata = { "test.epub", "Public Access Afterworld",
                                         "Jane Schoenbrun" };
                context.local.position = "/end";
                context.local.percentage = 0.12;
                context.readiness = Sync::Readiness::Waiting;
                Sync coordinator(client, {}, [&] { return context; }, {}, false);
                finish([&](auto done) { coordinator.flush(true, done); });
                if (scenario == "position-choice")
                    require(coordinator.pendingProgress(),
                            "session sync preserves the unresolved position");
                require(network.writes == 1 && !coordinator.finalPending(),
                        "closing a book delivers its saved session without another open");
            } else {
                sync();
            }
            if (scenario == "uncertain-backlog") {
                require(!error.isEmpty(), "uncertain delivery is still pending");
            } else if (scenario == "backlog") {
                require(!error.isEmpty() && network.pages == 12 && network.writes == 1
                                && network.sent.value("percent_at_start").toDouble() == 0.1
                                && client.readwiseSessionsSynced() == 1,
                        "one complete scan skips a deleted book and delivers the older session");
                storage::RecordWriter writer;
                require(writer.writeNow([&] {
                    storage::ReadwiseSessionRecord pending;
                    bool found = false;
                    return storage::nextReadwiseSession(directory.path(), &pending, &found) && found
                            && pending.title == "Removed" && pending.delivery.isEmpty();
                }),
                        "unmatched sessions remain available for a future sync");
            } else if (network.lateDuplicate || network.repeatedCursor) {
                require(!error.isEmpty() && network.writes == 0
                                && network.pages == (network.repeatedCursor ? 2 : 12),
                        "a late duplicate or a cursor loop prevents an unsafe upload");
            } else if (scenario == "invalid-session-list") {
                require(!error.isEmpty() && network.writes == 0,
                        "an incomplete session lookup cannot authorize a potentially duplicate upload");
            } else if (network.duplicate || scenario == "different-initial") {
                require(!error.isEmpty() && network.writes == 0,
                        "ambiguous editions and explicitly different authors do not receive session data");
            } else {
                require(network.writes == 1, "one completed session makes one POST");
                require(network.sent.value("paused_seconds").toInt() == expectedPaused
                                && network.sent.value("book_id").toInt() == 9601165
                                && network.sent.value("percent_at_start").toDouble() == 0.1
                                && network.sent.value("percent_at_end").toDouble() == 0.12
                                && network.sent.value("publish_to_feed").isBool()
                                && network.sent.value("publish_to_feed").toBool(),
                        "session duration subtracts pauses and publishes to the feed like native reading");
                if (scenario.startsWith("clock-")) {
                    const auto start = QDateTime::fromString(
                            network.sent.value("started_at").toString(), Qt::ISODate);
                    const auto end = QDateTime::fromString(
                            network.sent.value("ended_at").toString(), Qt::ISODate);
                    require(start.secsTo(end) == (scenario == "clock-drift" ? 1472 : 90),
                            "clock-adjusted sessions preserve their observed UTC boundaries");
                }
                require(network.sent.value("device").toObject().value("model").toString()
                                == "Libra (modded Kobalt)",
                        "the requested reader name is sent without Colour");
                if (network.status != 200)
                    require(!error.isEmpty(), "failed delivery does not claim success");
                else
                    require(error.isEmpty(),
                            "short sessions and unique ebook matches are delivered");
                if (scenario == "retry") {
                    storage::RecordWriter writer;
                    require(writer.writeNow([&] {
                        storage::ReadwiseSessionRecord record;
                        bool found = false;
                        if (!storage::nextReadwiseSession(directory.path(), &record, &found)
                            || !found)
                            return false;
                        auto request = record.delivery.value("request").toObject();
                        request["publish_to_feed"] = false;
                        record.delivery["request"] = request;
                        return storage::saveReadwiseSessionDelivery(directory.path(), record.id,
                                                                    record.delivery);
                    }),
                            "represent a rejected private request queued by the older fork");
                }
                network.status = 200;
                network.commit = true;
                sync();
                if (scenario == "retry")
                    require(error.isEmpty() && network.writes == 2 && network.sessions.size() == 1
                                    && network.sent.value("publish_to_feed").toBool(),
                            "a rejected legacy request retries with publication and no duplicate session");
                else if (scenario == "unconfirmed")
                    require(!error.isEmpty() && network.writes == 1,
                            "an uncertain delivery is not posted again when remote confirmation is absent");
                else
                    require(error.isEmpty() && network.writes == 1,
                            "confirmed or remotely recovered sessions are never posted twice");
            }
        }
        storage::closeProfile();
    }
    return 0;
}

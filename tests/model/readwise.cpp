#include "sync/kosync.h"
#include "sync/readwise.h"
#include "storage/reader_storage.h"
#include "support/strings.h"
#include "check.h"
#include "kosync_reply.h"
#include <QCoreApplication>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrlQuery>
#include <limits>

using namespace kobalt;

namespace {
const QString bookId = QStringLiteral("01m889j5q86dzfyy97cw53x0md");
const QByteArray digest(32, 'b');

class Network final : public QNetworkAccessManager
{
public:
    double progress = 0.12;
    bool missing = false, nullProgress = false, held = false;
    int status = 200, writes = 0;
    QJsonObject lastUpdate;
    QList<QNetworkRequest> requests;
    QHash<QString, QJsonObject> libraryPages;
    int libraryRequests = 0;
    QString rawSource = QStringLiteral(
            "https://readwise-assets.s3.amazonaws.com/private/book.epub?signature=fixture");

protected:
    QNetworkReply *createRequest(Operation operation, const QNetworkRequest &request,
                                 QIODevice *data) override
    {
        requests.append(request);
        require(request.url().scheme() == "https" && request.url().host() == "readwise.io",
                "Readwise credentials stay on the fixed HTTPS origin");
        require(request.rawHeader("Authorization") == "Token private-token"
                        && !request.hasRawHeader("x-auth-key"),
                "Readwise uses token authentication, not the KOSync password hash");
        QJsonObject result;
        if (operation == CustomOperation) {
            require(request.attribute(QNetworkRequest::CustomVerbAttribute).toByteArray()
                            == "PATCH",
                    "progress update uses PATCH");
            ++writes;
            lastUpdate = QJsonDocument::fromJson(data->readAll()).object();
            if (status == 200)
                progress = lastUpdate.value("reading_progress").toDouble();
            result["id"] = bookId;
        } else if (QUrlQuery(request.url()).hasQueryItem("category")) {
            ++libraryRequests;
            result = libraryPages.value(QUrlQuery(request.url()).queryItemValue("pageCursor"));
        } else {
            require(request.url().query().contains("withHtmlContent=false"),
                    "progress requests never download the book text");
            QJsonObject book{ { "id", bookId },
                              { "category", "epub" },
                              { "updated_at", "2099-01-01T00:00:00Z" },
                              { "reading_progress",
                                nullProgress ? QJsonValue() : QJsonValue(progress) } };
            if (QUrlQuery(request.url()).queryItemValue("withRawSourceUrl") == "true")
                book["raw_source_url"] = rawSource;
            result["results"] = missing ? QJsonArray() : QJsonArray{ book };
        }
        return new test::KosyncReply(request, QJsonDocument(result).toJson(), status,
                                     QNetworkReply::NoError, this, held);
    }
};

template <typename Start>
void finish(Start start)
{
    QEventLoop loop;
    QTimer deadline;
    bool completed = false;
    QObject::connect(&deadline, &QTimer::timeout, &loop,
                     [] { require(false, "Readwise fixture timed out"); });
    deadline.start(1000);
    start([&] {
        completed = true;
        loop.quit();
    });
    if (!completed)
        loop.exec();
}
} // namespace

// Direct Readwise sync preserves explicit links, remote changes and exact local acknowledgements.
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    require(readwise::bookId("https://read.readwise.io/read/" + bookId) == bookId,
            "accept a Reader book link");
    require(readwise::bookId("https://elsewhere.invalid/read/" + bookId).isEmpty(),
            "a pasted URL cannot choose a different API origin");
    require(readwise::bookId("https://read.readwise.io/new/read/" + bookId) == bookId,
            "accept the Reader link returned by the API");
    require(!readwise::validToken("secret\r\ninjected: header"), "reject header injection");
    double fraction = 0;
    require(readwise::fraction(readwise::position(0.166497461928934), &fraction)
                    && fraction == 0.166497461928934,
            "percentage locations retain fractional precision");
    for (const auto &value : { QString("readwise:nan"), QString("readwise:inf"),
                               QString("readwise:-0.1"), QString("readwise:1.01") })
        require(!readwise::fraction(value, &fraction), "reject invalid resume percentages");

    QTemporaryDir directory;
    const auto path = directory.path() + "/account.json";
    Network http;
    QString error;
    kosync::Progress remote;
    {
        kosync::Client client(path, nullptr, &http);
        client.setDocument(digest);
        finish([&](auto done) {
            client.login("https://readwise.io", bookId, "private-token", [&, done](QString e) {
                error = e;
                done();
            });
        });
        require(error.isEmpty() && client.signedIn() && client.readwise(),
                "link the selected book");
        require(storage::readJsonFile(path).object.value("schema").toInt() == 3,
                "token authentication has its own account schema");
        auto pull = [&] {
            finish([&](auto done) {
                client.pull(digest, [&, done](kosync::Progress p, QString e) {
                    remote = p;
                    error = e;
                    done();
                });
            });
        };
        pull();
        require(error.isEmpty() && remote.position == readwise::position(0.12)
                        && remote.deviceId != client.deviceId(),
                "a previously unacknowledged phone position asks the reader to choose");
        client.acceptedPosition("/exact/kobo/anchor");
        pull();
        require(error.isEmpty() && remote.position == "/exact/kobo/anchor"
                        && remote.deviceId == client.deviceId()
                        && remote.device == client.deviceName(),
                "accepting an approximate phone position retains the exact resulting Kobo anchor");
        kosync::Reconciler reconciliation;
        require(reconciliation.observe(remote, "/exact/kobo/anchor", client.deviceId())
                        == kosync::Reconciler::Action::Current,
                "reopening the phone without changing progress does not cause a false conflict");

        kosync::Progress local;
        local.position = "/next/kobo/page";
        local.percentage = 0.166497461928934;
        finish([&](auto done) {
            client.push(digest, local, { }, [&, done](QString e) {
                error = e;
                done();
            });
        });
        require(error.isEmpty() && http.writes == 1 && http.lastUpdate.size() == 1
                        && http.lastUpdate.value("reading_progress").toDouble() == local.percentage,
                "deliver full-precision progress immediately without editing other metadata");
        pull();
        require(remote.position == local.position && remote.deviceId == client.deviceId(),
                "a confirmed write echoes its precise Kobo anchor, not an invented remote passage");

        http.progress = 0.25;
        finish([&](auto done) {
            client.push(digest, local, { }, [&, done](QString e) {
                error = e;
                done();
            });
        });
        require(error == strings::get("readwise.changed") && http.writes == 1,
                "phone reading between pull and push is preserved and requires a new choice");
        pull();
        require(remote.position == readwise::position(0.25) && remote.deviceId == "readwise",
                "a genuine phone progress change remains available for percentage resume");
        http.status = 429;
        pull();
        require(!error.isEmpty() && http.writes == 1,
                "rate-limit failure does not claim completion or write stale local progress");
        http.status = 200;
        http.missing = true;
        pull();
        require(!error.isEmpty(),
                "missing or deleted linked books cannot silently become new books");
        http.missing = false;
        http.status = 401;
        pull();
        require(!error.isEmpty() && http.writes == 1,
                "revoked credentials cannot upload or acknowledge stale progress");
        http.status = 200;
        http.nullProgress = true;
        pull();
        require(error.isEmpty() && !remote.found,
                "a linked book without a remote position permits its first Kobo upload");
        finish([&](auto done) {
            client.push(digest, local, { }, [&, done](QString e) {
                error = e;
                done();
            });
        });
        require(error.isEmpty() && http.writes == 2,
                "the first progress write uses the same guarded PATCH path");
        http.nullProgress = false;
        http.held = true;
        bool cancelledCallback = false;
        client.pull(digest, [&](kosync::Progress, QString) { cancelledCallback = true; });
        require(client.busy(), "held Readwise request is cancellable");
        client.cancel();
        QCoreApplication::processEvents();
        require(!client.busy() && !cancelledCallback && http.writes == 2,
                "cancelling Readwise sync cannot run a late acknowledgement or upload");
        http.held = false;
        http.progress = local.percentage;
    }
    {
        kosync::Client reopened(path, nullptr, &http);
        reopened.setDocument(digest);
        require(reopened.signedIn() && reopened.readwiseBook() == bookId,
                "book links and token survive restarting Kobalt");
        finish([&](auto done) {
            reopened.pull(digest, [&, done](kosync::Progress p, QString e) {
                remote = p;
                error = e;
                done();
            });
        });
        require(error.isEmpty() && remote.position == "/next/kobo/page",
                "acknowledged positions survive restart without a repeated phone conflict");
        QUrl source;
        finish([&](auto done) {
            reopened.readwiseSource(bookId, [&, done](QUrl url, QString e) {
                source = url;
                error = e;
                done();
            });
        });
        require(error.isEmpty() && source.host() == "readwise-assets.s3.amazonaws.com",
                "library downloads resolve the original EPUB through the authenticated metadata endpoint");
        http.rawSource = "https://elsewhere.invalid/secret.epub";
        finish([&](auto done) {
            reopened.readwiseSource(bookId, [&, done](QUrl url, QString e) {
                source = url;
                error = e;
                done();
            });
        });
        require(!error.isEmpty() && source.isEmpty(),
                "unexpected download origins are not opened with a signed file link");
        finish([&](auto done) {
            reopened.pull(QByteArray(32, 'c'), [&, done](kosync::Progress, QString e) {
                error = e;
                done();
            });
        });
        require(error == strings::get("readwise.no_match"),
                "another Kobo book cannot upload progress to the first book's Readwise document");
    }
    const auto libraryBook = [&](const QString &id) {
        return QJsonObject{ { "id", id },
                            { "category", "epub" },
                            { "title", "Public Access Afterworld" },
                            { "author", "Jane Schoenbrun" },
                            { "reading_progress", 0.12 },
                            { "summary", QString(35000, 'x') } };
    };
    const auto first = libraryBook(bookId);
    const auto second = libraryBook("01m889j5q86dzfyy97cw53x0zz");
    const auto page = [](QJsonArray books, const QString &cursor = { }) {
        return QJsonObject{ { "results", books },
                            { "nextPageCursor",
                              cursor.isEmpty() ? QJsonValue() : QJsonValue(cursor) } };
    };
    for (const auto &scenario :
         { QString("unique"), QString("duplicate"), QString("broken-page"), QString("cycle") }) {
        QTemporaryDir profile;
        Network network;
        network.libraryPages[QString()] =
                page({ first }, scenario == "unique" ? QString() : "opaque&cursor=1");
        network.libraryPages["opaque&cursor=1"] = scenario == "broken-page"
                ? QJsonObject{ }
                : page({ second }, scenario == "cycle" ? "opaque&cursor=1" : QString());
        kosync::Client client(profile.path() + "/account.json", nullptr, &network);
        client.setDocument(digest);
        client.setBookMetadata({ { }, " Public access AFTERWORLD! ", "Jane Schoenbrun" });
        finish([&](auto done) {
            client.login("https://readwise.io", { }, "private-token", [&, done](QString e) {
                error = e;
                done();
            });
        });
        require(error.isEmpty() && client.signedIn() && client.readwiseBook().isEmpty(),
                "Readwise connects once without a per-book ID, accepting bounded library pages larger than a progress record");
        finish([&](auto done) {
            client.readwiseLibrary(
                    [&, done](QVector<readwise::Book>, QString e) {
                        error = e;
                        done();
                    },
                    true);
        });
        finish([&](auto done) {
            client.pull(digest, [&, done](kosync::Progress value, QString e) {
                remote = value;
                error = e;
                done();
            });
        });
        if (scenario == "unique") {
            require(error.isEmpty() && client.readwiseBook() == bookId && remote.found,
                    "a unique normalized title and author links automatically without uploading progress");
            const auto saved = storage::readJsonFile(profile.path() + "/account.json").object;
            require(saved.value("readwise_books")
                                    .toObject()
                                    .value(QString::fromLatin1(digest))
                                    .toObject()
                                    .value("id")
                                    .toString()
                            == bookId,
                    "automatically discovered links survive the next reader opening");
        } else {
            require(!error.isEmpty() && client.readwiseBook().isEmpty(),
                    "duplicates on later pages, broken pages and cursor cycles never select a partial match");
        }
        require(network.writes == 0,
                "library discovery alone never overwrites remote reading progress");
    }
    QVector<readwise::Book> candidates{ { bookId, 0, false, "A Book", "Jane Author" } };
    require(readwise::matchingBook(candidates, "a book", "jane author") == bookId,
            "matching ignores case and punctuation");
    require(readwise::matchingBook(candidates, "a book", { }).isEmpty()
                    && readwise::matchingBook(candidates, "a book", "Other Author").isEmpty(),
            "title-only and wrong-author matches require a user choice");
    return 0;
}

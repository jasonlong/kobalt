#pragma once
#include "kosync_position.h"
#include "kosync_progress.h"
#include "kosync_schedule.h"
#include "kosync_transport.h"
#include "readwise.h"
#include <QSet>
#include <QDateTime>
#include <functional>

namespace kobalt::storage {
struct ReadwiseSessionRecord;
}

namespace kobalt::kosync {
QUrl serverUrl(const QString &text);
QString loginError(const QString &server, const QString &username, const QString &password);
// Pauses automatic syncs for the whole process, so a performance run never
// reaches the network. The saved setting and manual syncs are unchanged.
void pauseAutomatic(bool paused);
bool automaticPaused();
// For the scenario player: clients created afterwards use this account
// instead of the saved one and never write it. An empty object restores the
// saved account. Call on the GUI thread.
void overrideAccount(const QJsonObject &account);
// The time between two automatic syncs while reading. A scenario account can
// shorten it with `interval_ms`, so a check does not wait 30 seconds for each
// sync; a saved account always uses its schedule.
int readingIntervalMilliseconds(const Schedule &schedule);

// One reader owns one client. Requests are bounded, cancellable and never redirect credentials.
class Client : public QObject
{
public:
    explicit Client(QString accountPath, QObject *parent = nullptr,
                    QNetworkAccessManager *network = nullptr, HostLookup *lookup = nullptr);
    ~Client() override;

    bool signedIn() const { return !key_.isEmpty(); }

    bool busy() const
    {
        return readwiseLinkPending_ || readwiseSessionPending_ || transport_.busy();
    }

    bool automatic() const { return automatic_; }

    QString server() const { return server_.toString(); }

    QString username() const { return username_; }

    bool readwise() const;
    using Done = std::function<void(QString error)>;

    void setDocument(const QByteArray &document)
    {
        if (activeDocument_ != document)
            readwiseFraction_ = -1;
        activeDocument_ = document;
    }

    QString readwiseBook() const;

    void setBookMetadata(const Metadata &metadata) { readwiseMetadata_ = metadata; }

    using ReadwiseLibrary = std::function<void(QVector<kobalt::readwise::Book>, QString)>;
    void readwiseLibrary(ReadwiseLibrary done, bool refresh = false);
    void readwiseSource(const QString &id, std::function<void(QUrl, QString)> done);
    void linkReadwiseBook(const QString &id, Done done);
    void syncReadwiseSessions(Done done, int limit = 3);

    int readwiseSessionsSynced() const { return readwiseSessionCount_; }

    // Remember the exact Kobo anchor reached after accepting a percentage-only position.
    void acceptedPosition(const QString &position);

    QString serverSystemLabel() const;

    QString deviceId() const { return deviceId_; }

    QString deviceName() const { return deviceName_.isEmpty() ? defaultDeviceName_ : deviceName_; }

    QString customDeviceName() const { return deviceName_; }

    QString defaultDeviceName() const { return defaultDeviceName_; }

    void setDefaultDeviceName(const QString &name);
    bool setDeviceName(const QString &name);

    bool filenameMatching() const { return filenameMatching_; }

    bool setFilenameMatching(bool enabled);

    // Off unless the user turns it on. Uploads then carry the book's metadata.
    bool sendMetadata() const { return sendMetadata_; }

    bool setSendMetadata(bool enabled);

    QString storageError() const { return storageError_; }

    using ServerDetected = std::function<void(const QString &label)>;
    void login(const QString &server, const QString &username, const QString &password, Done done,
               ServerDetected detected = {});
    void detectSavedServer(ServerDetected detected);
    bool setAutomatic(bool enabled);

    Schedule schedule() const { return schedule_; }

    bool setSchedule(const Schedule &schedule);

    bool manualExplanation() const { return manualExplanation_; }

    bool setManualExplanation(bool enabled);
    bool logout();

    QDateTime lastSync() const;

    bool recordSyncSuccess();
    // Sleep and closing checkpoint the informational timestamp without
    // rewriting credentials. Writes nothing when no sync succeeded since.
    bool persistSyncTime();
    // Queues the same write on the account writer thread and does not wait,
    // for a sync that ends while the reader sleeps. The time stays unconfirmed
    // until the next persistSyncTime(), which then only reads the file.
    void queueSyncTime();
    QJsonObject deferredAccount() const;
    void cancel();
    void pull(const QByteArray &document, std::function<void(Progress, QString)> done,
              bool retryTransient = true);
    void push(const QByteArray &document, const Progress &progress, const Metadata &metadata,
              Done done);

private:
    void loginReadwise(const QString &book, const QString &token, Done done);
    void pullReadwise(const QByteArray &document, std::function<void(Progress, QString)> done);
    void pushReadwise(const QByteArray &document, const Progress &progress, Done done);
    void rememberReadwise(const QByteArray &document, const QString &position, double fraction);
    void fetchReadwiseLibrary(const QByteArray &key, QVector<kobalt::readwise::Book> books,
                              QSet<QString> cursors, const QString &cursor, ReadwiseLibrary done);
    QJsonObject readwiseBooks_;
    Metadata readwiseMetadata_;
    bool readwiseLinkPending_ = false;
    bool readwiseSessionPending_ = false;
    int readwiseSessionCount_ = 0;
    quint64 readwiseEpoch_ = 0;
    void readwiseSessionWork(std::function<bool()> work, Done done);
    void readwiseSessionBatch(int remaining, Done done);
    void findReadwiseSessionBook(kobalt::storage::ReadwiseSessionRecord record,
                                 const QString &cursor, qint64 match, qint64 ebookMatch,
                                 QSet<QString> cursors, Done done);
    void checkReadwiseSession(kobalt::storage::ReadwiseSessionRecord record, Done done);
    void sendReadwiseSession(kobalt::storage::ReadwiseSessionRecord record, Done done);
    QByteArray activeDocument_;
    double readwiseFraction_ = -1;
    bool readwiseHasProgress_ = false;
    void queueServerSystem();
    void loginAt(const QUrl &server, const QString &system, const QString &username,
                 const QString &password, Done done);
    std::function<bool()> syncTimeWrite() const;
    bool save(const QUrl &server, const QString &username, const QByteArray &key, bool automatic,
              const QDateTime &lastSync, const QString &deviceName, bool filenameMatching,
              bool sendMetadata, bool manualExplanation, const Schedule &schedule,
              const QString &system);
    QString accountPath_, username_, deviceId_, storageError_, serverSystem_;
    QString deviceName_, defaultDeviceName_ = QStringLiteral("Kobalt");
    QUrl server_;
    QDateTime lastSync_;
    bool syncTimeDirty_ = false;
    QByteArray key_;
    bool automatic_ = true, writable_ = true;
    bool filenameMatching_ = false;
    bool sendMetadata_ = false;
    bool manualExplanation_ = true;
    Schedule schedule_;
    detail::Transport transport_;
};
} // namespace kobalt::kosync

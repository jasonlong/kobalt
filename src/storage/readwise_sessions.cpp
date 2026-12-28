#include "readwise_sessions.h"
#include "profile_database.h"
#include "support/main_thread.h"
#include <QJsonDocument>
#include <QSqlQuery>
#include <QSqlError>
#include <QVariant>
#include <cmath>

namespace kobalt::storage {
bool nextReadwiseSession(const QString &directory, ReadwiseSessionRecord *record, bool *found,
                         const QSet<QString> &skipped)
{
    mainthread::blocking("read Readwise session outbox");
    *found = false;
    return profileTransaction(directory, [record, found, &skipped](QSqlDatabase &db) {
        QSqlQuery query(db);
        query.setForwardOnly(true);
        if (!query.exec(
                    "SELECT r.id,CAST(r.title AS BLOB),CAST(r.author AS BLOB),r.started,r.observed,r.active_ms,"
                    "p.format,CAST(p.payload AS BLOB),d.format,CAST(d.payload AS BLOB) "
                    "FROM reading_sessions r JOIN profile_state p ON p.name='reading-percent:'||r.id "
                    "LEFT JOIN profile_state s ON s.name='readwise-session-sent:'||r.id "
                    "LEFT JOIN profile_state d ON d.name='readwise-session:'||r.id "
                    "WHERE r.status IN ('completed','interrupted') AND r.active_ms>=1000 AND s.name IS NULL "
                    "ORDER BY r.started DESC,r.id"))
            return false;
        while (query.next()) {
            if (skipped.contains(query.value(0).toString()))
                continue;
            const auto bytes = query.value(7).toByteArray();
            if (query.value(6).toInt() != 1 || bytes.size() > 16384)
                continue;
            const auto document = QJsonDocument::fromJson(bytes);
            const auto object = document.object();
            const auto first = object.value("start"), last = object.value("end");
            if (!first.isDouble() || !last.isDouble() || !std::isfinite(first.toDouble())
                || !std::isfinite(last.toDouble()) || first.toDouble() < 0 || first.toDouble() > 1
                || last.toDouble() < 0 || last.toDouble() > 1)
                continue;
            ReadwiseSessionRecord row;
            row.id = query.value(0).toString();
            row.title = QString::fromUtf8(query.value(1).toByteArray());
            row.author = QString::fromUtf8(query.value(2).toByteArray());
            row.started = query.value(3).toLongLong();
            row.ended = query.value(4).toLongLong();
            row.active = query.value(5).toLongLong();
            row.startFraction = first.toDouble();
            row.endFraction = last.toDouble();
            // Active reading uses a monotonic clock; UTC observations can
            // drift or be corrected independently. The request clamps pause
            // time to zero without discarding the recorded session.
            if (row.id.isEmpty() || row.title.isEmpty() || row.author.isEmpty() || row.started <= 0
                || row.ended <= row.started)
                continue;
            if (!query.value(8).isNull()) {
                const auto delivery = query.value(9).toByteArray();
                const auto parsed = delivery.size() <= 16384 ? QJsonDocument::fromJson(delivery)
                                                             : QJsonDocument();
                if (query.value(8).toInt() != 1 || !parsed.isObject())
                    continue;
                row.delivery = parsed.object();
            }
            *record = row;
            *found = true;
            return true;
        }
        return !query.lastError().isValid();
    });
}

bool saveReadwiseSessionDelivery(const QString &directory, const QString &id,
                                 const QJsonObject &delivery, bool confirmed)
{
    mainthread::blocking("write Readwise session delivery");
    if (id.isEmpty() || QJsonDocument(delivery).toJson(QJsonDocument::Compact).size() > 16384)
        return false;
    return profileTransaction(directory, [id, delivery, confirmed](QSqlDatabase &db) {
        const auto name = (confirmed ? QStringLiteral("readwise-session-sent:")
                                     : QStringLiteral("readwise-session:"))
                + id;
        QSqlQuery old(db);
        old.prepare("SELECT format,payload FROM profile_state WHERE name=?");
        old.addBindValue(name);
        if (!old.exec())
            return false;
        QJsonObject merged;
        if (old.next()) {
            const auto bytes = old.value(1).toByteArray();
            const auto document =
                    bytes.size() <= 16384 ? QJsonDocument::fromJson(bytes) : QJsonDocument();
            if (old.value(0).toInt() != 1 || !document.isObject())
                return false;
            merged = document.object();
        }
        for (auto it = delivery.begin(); it != delivery.end(); ++it)
            merged[it.key()] = it.value();
        const auto bytes = QJsonDocument(merged).toJson(QJsonDocument::Compact);
        if (bytes.size() > 16384)
            return false;
        QSqlQuery write(db);
        write.prepare(
                "INSERT OR REPLACE INTO profile_state(name,format,revision,payload) VALUES(?,1,0,CAST(? AS TEXT))");
        write.addBindValue(name);
        write.addBindValue(bytes);
        return write.exec();
    });
}
} // namespace kobalt::storage

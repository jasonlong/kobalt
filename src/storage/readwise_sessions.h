#pragma once
#include <QJsonObject>
#include <QSet>
#include <QString>

namespace kobalt::storage {
struct ReadwiseSessionRecord
{
    QString id, title, author;
    qint64 started = 0, ended = 0, active = 0;
    double startFraction = 0, endFraction = 0;
    QJsonObject delivery;
};

// Called only on the profile writer. Each delivery is a separate optional
// profile record, so an interrupted upload cannot alter local reading history.
bool nextReadwiseSession(const QString &directory, ReadwiseSessionRecord *record, bool *found,
                         const QSet<QString> &skipped = {});
bool saveReadwiseSessionDelivery(const QString &directory, const QString &id,
                                 const QJsonObject &delivery, bool confirmed = false);
} // namespace kobalt::storage

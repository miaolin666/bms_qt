#ifndef COMMANDLOGGER_H
#define COMMANDLOGGER_H

#include "canframedata.h"

#include <QObject>
#include <QVector>

struct LogRecord
{
    QString timestamp;
    QString direction;
    QString id;
    QString data;
    QString note;
};

class CommandLogger : public QObject
{
    Q_OBJECT

public:
    explicit CommandLogger(QObject *parent = nullptr);

    const QVector<LogRecord> &records() const;
    void logFrame(const QString &direction, const CanFrameData &frame, const QString &note = QString());
    void logText(const QString &note);
    void clear();
    bool exportCsv(const QString &fileName, QString *errorMessage = nullptr) const;

signals:
    void recordAdded(const LogRecord &record);

private:
    static QString frameIdText(const CanFrameData &frame);
    static QString dataText(const QByteArray &data);

    QVector<LogRecord> m_records;
};

#endif // COMMANDLOGGER_H

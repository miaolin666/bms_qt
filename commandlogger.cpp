#include "commandlogger.h"

#include <QDateTime>
#include <QFile>
#include <QStringList>
#include <QTextStream>
#include <QtGlobal>

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QStringConverter>
#endif

CommandLogger::CommandLogger(QObject *parent)
    : QObject(parent)
{
}

const QVector<LogRecord> &CommandLogger::records() const
{
    return m_records;
}

void CommandLogger::logFrame(const QString &direction, const CanFrameData &frame, const QString &note)
{
    LogRecord record;
    record.timestamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"));
    record.direction = direction;
    record.id = frameIdText(frame);
    record.data = dataText(frame.data.left(frame.dlc));
    record.note = note;
    m_records.append(record);
    emit recordAdded(record);
}

void CommandLogger::logText(const QString &note)
{
    LogRecord record;
    record.timestamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"));
    record.note = note;
    m_records.append(record);
    emit recordAdded(record);
}

void CommandLogger::clear()
{
    m_records.clear();
}

bool CommandLogger::exportCsv(const QString &fileName, QString *errorMessage) const
{
    QFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (errorMessage != nullptr)
            *errorMessage = file.errorString();
        return false;
    }

    QTextStream out(&file);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    out.setEncoding(QStringConverter::Utf8);
#else
    out.setCodec("UTF-8");
#endif
    out << "timestamp,direction,id,data,note\n";
    for (const LogRecord &record : m_records) {
        const QStringList columns = {
            record.timestamp,
            record.direction,
            record.id,
            record.data,
            record.note,
        };

        QStringList escaped;
        for (QString column : columns) {
            column.replace('"', "\"\"");
            escaped << QStringLiteral("\"%1\"").arg(column);
        }
        out << escaped.join(',') << '\n';
    }

    return true;
}

QString CommandLogger::frameIdText(const CanFrameData &frame)
{
    const int width = frame.extended ? 8 : 3;
    return QStringLiteral("0x%1").arg(frame.id, width, 16, QLatin1Char('0')).toUpper();
}

QString CommandLogger::dataText(const QByteArray &data)
{
    QStringList bytes;
    for (char value : data)
        bytes << QStringLiteral("%1").arg(static_cast<quint8>(value), 2, 16, QLatin1Char('0')).toUpper();
    return bytes.join(' ');
}

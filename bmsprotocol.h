#ifndef BMSPROTOCOL_H
#define BMSPROTOCOL_H

#include "bmsdatamodel.h"
#include "canframedata.h"

#include <QElapsedTimer>
#include <QMap>
#include <QObject>
#include <QTimer>

class CanTransport;
class CommandLogger;

class BmsProtocol : public QObject
{
    Q_OBJECT

public:
    explicit BmsProtocol(CanTransport *transport,
                         BmsDataModel *model,
                         CommandLogger *logger,
                         QObject *parent = nullptr);

    quint8 sendCommand(quint8 cmd,
                       quint8 d3 = 0,
                       quint8 d4 = 0,
                       quint8 d5 = 0,
                       quint8 d6 = 0);

    void startUpload();
    void stopUpload();
    void setDsg(bool on);
    void setChg(bool on);
    void writeParam1(quint16 value);
    void writeTempLimit(quint16 value);
    void readParams();
    void readSummary();
    void readCellPage(quint8 page);
    void readFaultWord();
    void clearFaultWord();
    void heartbeat(quint16 value = 1);
    void setUploadInterval(quint16 ms);

    static QString commandName(quint8 cmd);
    static QString resultName(quint8 result);
    static QString stateName(int state);
    static QString faultText(quint16 faultWord);

signals:
    void commandFinished(quint8 cmd, quint8 seq, quint8 result, const QString &message);
    void commandTimeout(quint8 cmd, quint8 seq);
    void protocolMessage(const QString &message);

private slots:
    void handleFrame(const CanFrameData &frame);
    void checkTimeouts();

private:
    struct PendingCommand
    {
        quint8 cmd = 0;
        quint8 seq = 0;
        QByteArray payload;
        int attempts = 0;
        QElapsedTimer timer;
    };

    struct CellPageCache
    {
        quint8 page = 0;
        quint8 seq = 0;
        QMap<int, int> cellVoltageMv;
    };

    static quint16 u16(quint8 high, quint8 low);
    static qint16 s16(quint8 high, quint8 low);
    static quint8 byteAt(const QByteArray &data, int index);

    void sendPending(PendingCommand *pending);
    void parsePeriodicFrame(const CanFrameData &frame);
    void parseCommandResponse(const CanFrameData &frame);
    void applyCommandData(quint8 cmd, const QByteArray &data);
    void applyMosBytes(const QByteArray &data);
    void finishPending(quint8 cmd, quint8 seq, quint8 result, const QByteArray &data);

    CanTransport *m_transport = nullptr;
    BmsDataModel *m_model = nullptr;
    CommandLogger *m_logger = nullptr;
    QTimer m_retryTimer;
    QMap<quint16, PendingCommand> m_pending;
    QMap<quint8, CellPageCache> m_cellPagesBySeq;
    quint8 m_nextSeq = 1;
};

#endif // BMSPROTOCOL_H

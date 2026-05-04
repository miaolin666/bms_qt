#ifndef CANTRANSPORT_H
#define CANTRANSPORT_H

#include "canframedata.h"

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QSerialPort>
#include <QSerialPortInfo>
#include <QStringList>
#include <QTimer>

#ifdef Q_OS_WIN
#include <windows.h>
#include <winusb.h>
#endif

#ifdef HAS_QT_SERIALBUS
#include <QCanBusDevice>
#endif

class CanTransport : public QObject
{
    Q_OBJECT

public:
    explicit CanTransport(QObject *parent = nullptr);

    enum class Backend
    {
        CanBus,
        SlcanSerial,
        CandleLight
    };

    struct InterfaceInfo
    {
        Backend backend = Backend::SlcanSerial;
        QString plugin;
        QString name;
        QString description;
        QString displayName;
    };

    static QList<InterfaceInfo> availableCanInterfaces();
    static QList<InterfaceInfo> availableSlcanPorts();
    static QList<InterfaceInfo> availableCandleLightDevices();
    static QStringList availableCanPlugins();

    bool openCanBus(const QString &plugin, const QString &interfaceName, int bitrate = 500000);
    bool openSlcanPort(const QString &portName, int serialBaudRate = 2000000);
    bool openCandleLight(const QString &devicePath, int bitrate = 500000);
    void closePort();
    bool isOpen() const;
    QString currentInterfaceName() const;
    QString lastErrorString() const;

    bool sendFrame(const CanFrameData &frame);

signals:
    void frameReceived(const CanFrameData &frame);
    void logMessage(const QString &message);
    void connectionStateChanged(bool connected);

private slots:
    void handleReadyRead();
    void handleSerialError(QSerialPort::SerialPortError error);
    void handleCanFramesReceived();
    void handleCanError();
    void pollCandleLight();

private:
    void setError(const QString &message);
    void writeLine(const QByteArray &line);
    void parseBuffer();
    static QByteArray toSlcanFrame(const CanFrameData &frame);
    static bool parseSlcanLine(const QByteArray &line, CanFrameData *frame);
    bool sendCandleFrame(const CanFrameData &frame);

    Backend m_backend = Backend::SlcanSerial;
    QSerialPort m_serial;
    QByteArray m_buffer;
    QTimer m_candlePollTimer;
    QString m_lastErrorString;
#ifdef HAS_QT_SERIALBUS
    QCanBusDevice *m_canDevice = nullptr;
#endif
#ifdef Q_OS_WIN
    HANDLE m_candleFile = INVALID_HANDLE_VALUE;
    WINUSB_INTERFACE_HANDLE m_candleHandle = nullptr;
    UCHAR m_candleInPipe = 0;
    UCHAR m_candleOutPipe = 0;
    quint32 m_candleEchoId = 1;
#endif
};

#endif // CANTRANSPORT_H

#include "cantransport.h"

#ifdef HAS_QT_SERIALBUS
#include <QCanBus>
#include <QCanBusDeviceInfo>
#include <QCanBusFrame>
#endif

#include <QVariant>

#ifdef Q_OS_WIN
#include <setupapi.h>
#include <usbiodef.h>
#endif

namespace {

int hexValue(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    return -1;
}

bool readHex(const QByteArray &text, int start, int count, quint32 *value)
{
    if (start < 0 || start + count > text.size())
        return false;

    quint32 result = 0;
    for (int i = 0; i < count; ++i) {
        const int v = hexValue(text.at(start + i));
        if (v < 0)
            return false;
        result = (result << 4) | static_cast<quint32>(v);
    }

    *value = result;
    return true;
}

QByteArray hexByte(quint8 value)
{
    return QByteArray::number(value, 16).rightJustified(2, '0').toUpper();
}

void putLe32(QByteArray *data, int offset, quint32 value)
{
    (*data)[offset + 0] = char(value & 0xFF);
    (*data)[offset + 1] = char((value >> 8) & 0xFF);
    (*data)[offset + 2] = char((value >> 16) & 0xFF);
    (*data)[offset + 3] = char((value >> 24) & 0xFF);
}

quint32 getLe32(const QByteArray &data, int offset)
{
    return quint32(quint8(data.at(offset + 0)))
           | (quint32(quint8(data.at(offset + 1))) << 8)
           | (quint32(quint8(data.at(offset + 2))) << 16)
           | (quint32(quint8(data.at(offset + 3))) << 24);
}

#ifdef HAS_QT_SERIALBUS
CanFrameData fromCanBusFrame(const QCanBusFrame &frame)
{
    CanFrameData data;
    data.id = static_cast<quint32>(frame.frameId());
    data.extended = frame.hasExtendedFrameFormat();
    data.rtr = frame.frameType() == QCanBusFrame::RemoteRequestFrame;
    data.data = frame.payload();
    data.dlc = static_cast<quint8>(data.data.size());
    return data;
}

QCanBusFrame toCanBusFrame(const CanFrameData &frame)
{
    QCanBusFrame canFrame(frame.id, frame.data.left(frame.dlc));
    canFrame.setExtendedFrameFormat(frame.extended);
    canFrame.setFrameType(frame.rtr ? QCanBusFrame::RemoteRequestFrame : QCanBusFrame::DataFrame);
    return canFrame;
}
#endif

#ifdef Q_OS_WIN
constexpr quint16 CandleVid = 0x1D50;
constexpr quint16 CandlePid = 0x606F;
const GUID CandleLightInterfaceGuid = {
    0xc15b4308,
    0x04d3,
    0x11e6,
    {0xb3, 0xea, 0x60, 0x57, 0x18, 0x9e, 0x64, 0x43},
};
constexpr UCHAR UsbRequestHostFormat = 0;
constexpr UCHAR UsbRequestBitTiming = 1;
constexpr UCHAR UsbRequestMode = 2;
constexpr ULONG PipeTimeoutMs = 10;
constexpr quint32 CanEffFlag = 0x80000000U;
constexpr quint32 CanRtrFlag = 0x40000000U;
constexpr quint32 CanErrFlag = 0x20000000U;
constexpr quint32 CandleNoEchoId = 0xFFFFFFFFU;

bool controlOut(WINUSB_INTERFACE_HANDLE handle, UCHAR request, const QByteArray &payload)
{
    WINUSB_SETUP_PACKET packet;
    packet.RequestType = 0x41; // Host-to-device, vendor, interface.
    packet.Request = request;
    packet.Value = 0;
    packet.Index = 0;
    packet.Length = USHORT(payload.size());

    ULONG transferred = 0;
    return WinUsb_ControlTransfer(handle,
                                  packet,
                                  reinterpret_cast<PUCHAR>(const_cast<char *>(payload.constData())),
                                  ULONG(payload.size()),
                                  &transferred,
                                  nullptr);
}

bool setupCandleBitrate(WINUSB_INTERFACE_HANDLE handle, int bitrate)
{
    Q_UNUSED(bitrate);

    QByteArray hostFormat(4, char(0));
    putLe32(&hostFormat, 0, 0x0000BEEFU);
    controlOut(handle, UsbRequestHostFormat, hostFormat);

    // 48 MHz clock, 500 kbit/s, sample point 87.5%: brp=6, tseg1=13, tseg2=2.
    QByteArray timing(20, char(0));
    putLe32(&timing, 0, 6);  // prop_seg
    putLe32(&timing, 4, 7);  // phase_seg1
    putLe32(&timing, 8, 2);  // phase_seg2
    putLe32(&timing, 12, 1); // sjw
    putLe32(&timing, 16, 6); // brp
    if (!controlOut(handle, UsbRequestBitTiming, timing))
        return false;

    QByteArray mode(8, char(0));
    putLe32(&mode, 0, 1); // GS_CAN_MODE_START
    putLe32(&mode, 4, 0);
    return controlOut(handle, UsbRequestMode, mode);
}

QString winErrorText(DWORD errorCode)
{
    LPWSTR buffer = nullptr;
    const DWORD size = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER
                                          | FORMAT_MESSAGE_FROM_SYSTEM
                                          | FORMAT_MESSAGE_IGNORE_INSERTS,
                                      nullptr,
                                      errorCode,
                                      0,
                                      reinterpret_cast<LPWSTR>(&buffer),
                                      0,
                                      nullptr);
    QString text = size > 0 && buffer != nullptr
                       ? QString::fromWCharArray(buffer).trimmed()
                       : QStringLiteral("Windows error %1").arg(errorCode);
    if (buffer != nullptr)
        LocalFree(buffer);
    return QStringLiteral("%1 (%2)").arg(text).arg(errorCode);
}
#endif

} // namespace

CanTransport::CanTransport(QObject *parent)
    : QObject(parent)
{
    connect(&m_serial, &QSerialPort::readyRead, this, &CanTransport::handleReadyRead);
    connect(&m_serial,
            QOverload<QSerialPort::SerialPortError>::of(&QSerialPort::errorOccurred),
            this,
            &CanTransport::handleSerialError);
    m_candlePollTimer.setInterval(2);
    connect(&m_candlePollTimer, &QTimer::timeout, this, &CanTransport::pollCandleLight);
}

QList<CanTransport::InterfaceInfo> CanTransport::availableCanInterfaces()
{
    QList<InterfaceInfo> interfaces;
#ifdef HAS_QT_SERIALBUS
    QString error;
    const QStringList plugins = QCanBus::instance()->plugins();
    for (const QString &plugin : plugins) {
        const auto devices = QCanBus::instance()->availableDevices(plugin, &error);
        if (!error.isEmpty()) {
            error.clear();
            continue;
        }

        for (const QCanBusDeviceInfo &device : devices) {
            InterfaceInfo info;
            info.backend = Backend::CanBus;
            info.plugin = plugin;
            info.name = device.name();
            info.description = device.description();
            info.displayName = info.description.isEmpty()
                                   ? QStringLiteral("%1:%2").arg(plugin, info.name)
                                   : QStringLiteral("%1:%2 (%3)").arg(plugin, info.name, info.description);
            interfaces.append(info);
        }
    }
#endif
    return interfaces;
}

QList<CanTransport::InterfaceInfo> CanTransport::availableSlcanPorts()
{
    QList<InterfaceInfo> ports;
    const auto serialPorts = QSerialPortInfo::availablePorts();
    for (const QSerialPortInfo &info : serialPorts) {
        InterfaceInfo port;
        port.backend = Backend::SlcanSerial;
        port.plugin = QStringLiteral("slcan");
        port.name = info.portName();
        port.description = info.description();
        port.displayName = port.description.isEmpty()
                               ? port.name
                               : QStringLiteral("%1 (%2)").arg(port.name, port.description);
        ports.append(port);
    }
    return ports;
}

QList<CanTransport::InterfaceInfo> CanTransport::availableCandleLightDevices()
{
    QList<InterfaceInfo> devices;
#ifdef Q_OS_WIN
    HDEVINFO deviceInfo = SetupDiGetClassDevs(&CandleLightInterfaceGuid,
                                              nullptr,
                                              nullptr,
                                              DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (deviceInfo == INVALID_HANDLE_VALUE)
        return devices;

    SP_DEVICE_INTERFACE_DATA interfaceData;
    interfaceData.cbSize = sizeof(SP_DEVICE_INTERFACE_DATA);

    for (DWORD index = 0; SetupDiEnumDeviceInterfaces(deviceInfo,
                                                      nullptr,
                                                      &CandleLightInterfaceGuid,
                                                      index,
                                                      &interfaceData);
         ++index) {
        DWORD requiredSize = 0;
        SetupDiGetDeviceInterfaceDetail(deviceInfo, &interfaceData, nullptr, 0, &requiredSize, nullptr);
        if (requiredSize == 0)
            continue;

        QByteArray storage(int(requiredSize), char(0));
        auto *detail = reinterpret_cast<PSP_DEVICE_INTERFACE_DETAIL_DATA>(storage.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA);
        if (!SetupDiGetDeviceInterfaceDetail(deviceInfo,
                                             &interfaceData,
                                             detail,
                                             requiredSize,
                                             nullptr,
                                             nullptr)) {
            continue;
        }

        const QString path = QString::fromWCharArray(detail->DevicePath);
        const QString lower = path.toLower();
        if (!lower.contains(QStringLiteral("vid_1d50")) || !lower.contains(QStringLiteral("pid_606f"))) {
            if (!lower.contains(QStringLiteral("1d50")) || !lower.contains(QStringLiteral("606f")))
                continue;
        }

        if (!lower.contains(QStringLiteral("c15b4308-04d3-11e6-b3ea-6057189e6443")))
            continue;

        InterfaceInfo info;
        info.backend = Backend::CandleLight;
        info.plugin = QStringLiteral("candlelight");
        info.name = path;
        info.description = QStringLiteral("CANable CandleLight");
        info.displayName = QStringLiteral("candle0 (CANable CandleLight)");
        if (devices.size() > 0)
            info.displayName = QStringLiteral("candle%1 (CANable CandleLight)").arg(devices.size());
        devices.append(info);
    }

    SetupDiDestroyDeviceInfoList(deviceInfo);
#endif
    return devices;
}

QStringList CanTransport::availableCanPlugins()
{
#ifdef HAS_QT_SERIALBUS
    return QCanBus::instance()->plugins();
#else
    return QStringList();
#endif
}

bool CanTransport::openCanBus(const QString &plugin, const QString &interfaceName, int bitrate)
{
#ifdef HAS_QT_SERIALBUS
    closePort();

    QString error;
    m_canDevice = QCanBus::instance()->createDevice(plugin, interfaceName, &error);
    if (m_canDevice == nullptr) {
        setError(QStringLiteral("CAN 接口打开失败: %1").arg(error));
        return false;
    }

    m_canDevice->setConfigurationParameter(QCanBusDevice::BitRateKey, QVariant(bitrate));
    m_canDevice->setConfigurationParameter(QCanBusDevice::ReceiveOwnKey, QVariant(false));

    connect(m_canDevice, &QCanBusDevice::framesReceived, this, &CanTransport::handleCanFramesReceived);
    connect(m_canDevice, &QCanBusDevice::errorOccurred, this, &CanTransport::handleCanError);

    if (!m_canDevice->connectDevice()) {
        setError(QStringLiteral("CAN 接口连接失败: %1").arg(m_canDevice->errorString()));
        delete m_canDevice;
        m_canDevice = nullptr;
        return false;
    }

    m_backend = Backend::CanBus;
    emit logMessage(QStringLiteral("已连接 CAN 接口 %1:%2，CAN 速率 %3").arg(plugin, interfaceName).arg(bitrate));
    emit connectionStateChanged(true);
    return true;
#else
    Q_UNUSED(plugin);
    Q_UNUSED(interfaceName);
    Q_UNUSED(bitrate);
    setError(QStringLiteral("当前 Qt 套件未安装 QtSerialBus，无法直接连接 CAN 接口"));
    return false;
#endif
}

bool CanTransport::openSlcanPort(const QString &portName, int serialBaudRate)
{
    closePort();

    m_serial.setPortName(portName);
    m_serial.setBaudRate(serialBaudRate);
    m_serial.setDataBits(QSerialPort::Data8);
    m_serial.setParity(QSerialPort::NoParity);
    m_serial.setStopBits(QSerialPort::OneStop);
    m_serial.setFlowControl(QSerialPort::NoFlowControl);

    if (!m_serial.open(QIODevice::ReadWrite)) {
        setError(QStringLiteral("SLCAN 串口打开失败: %1").arg(m_serial.errorString()));
        return false;
    }

    m_backend = Backend::SlcanSerial;
    m_buffer.clear();
    writeLine(QByteArray());
    writeLine("C");
    writeLine("S6"); // 500 kbps in SLCAN firmware.
    writeLine("O");

    emit logMessage(QStringLiteral("已连接 SLCAN %1，CAN 速率 500kbps").arg(portName));
    emit connectionStateChanged(true);
    return true;
}

bool CanTransport::openCandleLight(const QString &devicePath, int bitrate)
{
#ifdef Q_OS_WIN
    closePort();

    m_candleFile = CreateFileW(reinterpret_cast<LPCWSTR>(devicePath.utf16()),
                               GENERIC_WRITE | GENERIC_READ,
                               FILE_SHARE_WRITE | FILE_SHARE_READ,
                               nullptr,
                               OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED,
                               nullptr);
    if (m_candleFile == INVALID_HANDLE_VALUE) {
        setError(QStringLiteral("CANable 打开失败: %1").arg(winErrorText(GetLastError())));
        return false;
    }

    if (!WinUsb_Initialize(m_candleFile, &m_candleHandle)) {
        setError(QStringLiteral("WinUSB 初始化失败: %1").arg(winErrorText(GetLastError())));
        CloseHandle(m_candleFile);
        m_candleFile = INVALID_HANDLE_VALUE;
        return false;
    }

    USB_INTERFACE_DESCRIPTOR descriptor;
    if (!WinUsb_QueryInterfaceSettings(m_candleHandle, 0, &descriptor)) {
        setError(QStringLiteral("CANable 端点查询失败: %1").arg(winErrorText(GetLastError())));
        closePort();
        return false;
    }

    for (UCHAR i = 0; i < descriptor.bNumEndpoints; ++i) {
        WINUSB_PIPE_INFORMATION pipe;
        if (!WinUsb_QueryPipe(m_candleHandle, 0, i, &pipe))
            continue;
        if (pipe.PipeType != UsbdPipeTypeBulk)
            continue;
        if (USB_ENDPOINT_DIRECTION_IN(pipe.PipeId))
            m_candleInPipe = pipe.PipeId;
        else
            m_candleOutPipe = pipe.PipeId;
        WinUsb_SetPipePolicy(m_candleHandle,
                             pipe.PipeId,
                             PIPE_TRANSFER_TIMEOUT,
                             sizeof(ULONG),
                             const_cast<PULONG>(&PipeTimeoutMs));
    }

    if (m_candleInPipe == 0 || m_candleOutPipe == 0) {
        setError(QStringLiteral("CANable 未找到 bulk in/out 端点"));
        closePort();
        return false;
    }

    if (!setupCandleBitrate(m_candleHandle, bitrate)) {
        setError(QStringLiteral("CANable 500kbps 配置失败: %1").arg(winErrorText(GetLastError())));
        closePort();
        return false;
    }

    m_backend = Backend::CandleLight;
    m_candlePollTimer.start();
    emit logMessage(QStringLiteral("已连接 CANable CandleLight，CAN 速率 %1").arg(bitrate));
    emit connectionStateChanged(true);
    return true;
#else
    Q_UNUSED(devicePath);
    Q_UNUSED(bitrate);
    setError(QStringLiteral("当前平台未实现 CANable CandleLight 后端"));
    return false;
#endif
}

void CanTransport::closePort()
{
    bool wasOpen = false;
    m_candlePollTimer.stop();

#ifdef HAS_QT_SERIALBUS
    if (m_canDevice != nullptr) {
        wasOpen = true;
        m_canDevice->disconnectDevice();
        m_canDevice->deleteLater();
        m_canDevice = nullptr;
    }
#endif

    if (m_serial.isOpen()) {
        wasOpen = true;
        writeLine("C");
        m_serial.close();
    }

#ifdef Q_OS_WIN
    if (m_candleHandle != nullptr) {
        wasOpen = true;
        QByteArray mode(8, char(0));
        putLe32(&mode, 0, 0); // GS_CAN_MODE_RESET
        putLe32(&mode, 4, 0);
        controlOut(m_candleHandle, UsbRequestMode, mode);
        WinUsb_Free(m_candleHandle);
        m_candleHandle = nullptr;
    }

    if (m_candleFile != INVALID_HANDLE_VALUE) {
        CloseHandle(m_candleFile);
        m_candleFile = INVALID_HANDLE_VALUE;
    }
    m_candleInPipe = 0;
    m_candleOutPipe = 0;
#endif

    if (wasOpen) {
        emit logMessage(QStringLiteral("已断开 CAN 设备"));
        emit connectionStateChanged(false);
    }
}

bool CanTransport::isOpen() const
{
#ifdef HAS_QT_SERIALBUS
    if (m_canDevice != nullptr)
        return m_canDevice->state() == QCanBusDevice::ConnectedState;
#endif
#ifdef Q_OS_WIN
    if (m_candleHandle != nullptr)
        return true;
#endif
    return m_serial.isOpen();
}

QString CanTransport::currentInterfaceName() const
{
#ifdef HAS_QT_SERIALBUS
    if (m_canDevice != nullptr)
        return m_canDevice->deviceInfo().name();
#endif
#ifdef Q_OS_WIN
    if (m_candleHandle != nullptr)
        return QStringLiteral("CANable CandleLight");
#endif
    return m_serial.portName();
}

QString CanTransport::lastErrorString() const
{
    return m_lastErrorString;
}

bool CanTransport::sendFrame(const CanFrameData &frame)
{
    if (!isOpen()) {
        setError(QStringLiteral("发送失败: CAN 设备未连接"));
        return false;
    }

    if (m_backend == Backend::CanBus) {
#ifdef HAS_QT_SERIALBUS
        if (m_canDevice == nullptr)
            return false;
        if (!m_canDevice->writeFrame(toCanBusFrame(frame))) {
            setError(QStringLiteral("CAN 发送失败: %1").arg(m_canDevice->errorString()));
            return false;
        }
        return true;
#else
        return false;
#endif
    }

    if (m_backend == Backend::CandleLight)
        return sendCandleFrame(frame);

    const QByteArray line = toSlcanFrame(frame);
    if (line.isEmpty()) {
        setError(QStringLiteral("发送失败: CAN 帧格式无效"));
        return false;
    }

    writeLine(line);
    return true;
}

void CanTransport::handleReadyRead()
{
    m_buffer.append(m_serial.readAll());
    parseBuffer();
}

void CanTransport::handleSerialError(QSerialPort::SerialPortError error)
{
    if (error == QSerialPort::NoError || error == QSerialPort::TimeoutError)
        return;

    emit logMessage(QStringLiteral("串口错误: %1").arg(m_serial.errorString()));
    if (m_serial.isOpen()) {
        m_serial.close();
        emit connectionStateChanged(false);
    }
}

void CanTransport::handleCanFramesReceived()
{
#ifdef HAS_QT_SERIALBUS
    if (m_canDevice == nullptr)
        return;

    while (m_canDevice->framesAvailable() > 0)
        emit frameReceived(fromCanBusFrame(m_canDevice->readFrame()));
#endif
}

void CanTransport::handleCanError()
{
#ifdef HAS_QT_SERIALBUS
    if (m_canDevice == nullptr)
        return;

    if (m_canDevice->error() == QCanBusDevice::NoError)
        return;

    emit logMessage(QStringLiteral("CAN 错误: %1").arg(m_canDevice->errorString()));
#endif
}

void CanTransport::pollCandleLight()
{
#ifdef Q_OS_WIN
    if (m_candleHandle == nullptr || m_candleInPipe == 0)
        return;

    while (true) {
        QByteArray payload(20, char(0));
        ULONG transferred = 0;
        const BOOL ok = WinUsb_ReadPipe(m_candleHandle,
                                        m_candleInPipe,
                                        reinterpret_cast<PUCHAR>(payload.data()),
                                        ULONG(payload.size()),
                                        &transferred,
                                        nullptr);
        if (!ok || transferred < 12)
            break;

        payload.resize(int(transferred));
        const quint32 echoId = getLe32(payload, 0);
        if (echoId != CandleNoEchoId)
            continue;

        quint32 canId = getLe32(payload, 4);
        const quint8 dlc = quint8(payload.at(8));
        if (canId & CanErrFlag)
            continue;

        CanFrameData frame;
        frame.extended = (canId & CanEffFlag) != 0;
        frame.rtr = (canId & CanRtrFlag) != 0;
        frame.id = canId & (frame.extended ? 0x1FFFFFFFU : 0x7FFU);
        frame.dlc = qMin<quint8>(dlc, 8);
        frame.data = payload.mid(12, frame.dlc);
        emit frameReceived(frame);
    }
#endif
}

void CanTransport::writeLine(const QByteArray &line)
{
    m_serial.write(line);
    m_serial.write("\r");
}

void CanTransport::setError(const QString &message)
{
    m_lastErrorString = message;
    emit logMessage(message);
}

void CanTransport::parseBuffer()
{
    int end = m_buffer.indexOf('\r');
    while (end >= 0) {
        const QByteArray line = m_buffer.left(end).trimmed();
        m_buffer.remove(0, end + 1);

        CanFrameData frame;
        if (!line.isEmpty() && parseSlcanLine(line, &frame))
            emit frameReceived(frame);

        end = m_buffer.indexOf('\r');
    }
}

QByteArray CanTransport::toSlcanFrame(const CanFrameData &frame)
{
    if (frame.dlc > 8 || frame.data.size() < frame.dlc)
        return QByteArray();

    QByteArray line;
    if (frame.extended) {
        line.append(frame.rtr ? 'R' : 'T');
        line.append(QByteArray::number(frame.id & 0x1FFFFFFFU, 16).rightJustified(8, '0').toUpper());
    } else {
        line.append(frame.rtr ? 'r' : 't');
        line.append(QByteArray::number(frame.id & 0x7FFU, 16).rightJustified(3, '0').toUpper());
    }

    line.append(QByteArray::number(frame.dlc, 16).toUpper());
    if (!frame.rtr) {
        for (int i = 0; i < frame.dlc; ++i)
            line.append(hexByte(static_cast<quint8>(frame.data.at(i))));
    }

    return line;
}

bool CanTransport::parseSlcanLine(const QByteArray &line, CanFrameData *frame)
{
    if (line.isEmpty() || frame == nullptr)
        return false;

    const char type = line.at(0);
    const bool extended = type == 'T' || type == 'R';
    const bool standard = type == 't' || type == 'r';
    const bool rtr = type == 'R' || type == 'r';
    if (!extended && !standard)
        return false;

    const int idDigits = extended ? 8 : 3;
    quint32 id = 0;
    quint32 dlc = 0;
    if (!readHex(line, 1, idDigits, &id))
        return false;
    if (!readHex(line, 1 + idDigits, 1, &dlc) || dlc > 8)
        return false;

    const int dataStart = 2 + idDigits;
    if (!rtr && line.size() < dataStart + static_cast<int>(dlc) * 2)
        return false;

    QByteArray data;
    for (quint32 i = 0; !rtr && i < dlc; ++i) {
        quint32 byte = 0;
        if (!readHex(line, dataStart + static_cast<int>(i) * 2, 2, &byte))
            return false;
        data.append(static_cast<char>(byte & 0xFF));
    }

    frame->id = id;
    frame->extended = extended;
    frame->rtr = rtr;
    frame->dlc = static_cast<quint8>(dlc);
    frame->data = data;
    return true;
}

bool CanTransport::sendCandleFrame(const CanFrameData &frame)
{
#ifdef Q_OS_WIN
    if (m_candleHandle == nullptr || m_candleOutPipe == 0)
        return false;
    if (frame.dlc > 8 || frame.data.size() < frame.dlc)
        return false;

    quint32 canId = frame.id & (frame.extended ? 0x1FFFFFFFU : 0x7FFU);
    if (frame.extended)
        canId |= CanEffFlag;
    if (frame.rtr)
        canId |= CanRtrFlag;

    QByteArray payload(20, char(0));
    quint32 echoId = m_candleEchoId++;
    if (echoId == CandleNoEchoId)
        echoId = m_candleEchoId++;
    putLe32(&payload, 0, echoId);
    putLe32(&payload, 4, canId);
    payload[8] = char(frame.dlc);
    payload[9] = char(0);  // channel
    payload[10] = char(0); // flags
    payload[11] = char(0);
    for (int i = 0; i < frame.dlc; ++i)
        payload[12 + i] = frame.data.at(i);

    ULONG transferred = 0;
    const BOOL ok = WinUsb_WritePipe(m_candleHandle,
                                     m_candleOutPipe,
                                     reinterpret_cast<PUCHAR>(payload.data()),
                                     ULONG(payload.size()),
                                     &transferred,
                                     nullptr);
    if (!ok) {
        setError(QStringLiteral("CANable 发送失败: %1").arg(winErrorText(GetLastError())));
        return false;
    }
    return transferred == ULONG(payload.size());
#else
    Q_UNUSED(frame);
    return false;
#endif
}

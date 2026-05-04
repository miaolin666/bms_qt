#include "bmsprotocol.h"

#include "cantransport.h"
#include "commandlogger.h"

#include <QStringList>

BmsProtocol::BmsProtocol(CanTransport *transport,
                         BmsDataModel *model,
                         CommandLogger *logger,
                         QObject *parent)
    : QObject(parent)
    , m_transport(transport)
    , m_model(model)
    , m_logger(logger)
{
    if (m_transport != nullptr)
        connect(m_transport, &CanTransport::frameReceived, this, &BmsProtocol::handleFrame);

    m_retryTimer.setInterval(50);
    connect(&m_retryTimer, &QTimer::timeout, this, &BmsProtocol::checkTimeouts);
    m_retryTimer.start();
}

quint8 BmsProtocol::sendCommand(quint8 cmd, quint8 d3, quint8 d4, quint8 d5, quint8 d6)
{
    if (m_transport == nullptr || !m_transport->isOpen()) {
        emit protocolMessage(QStringLiteral("CAN 未连接，无法发送 %1").arg(commandName(cmd)));
        return 0;
    }

    quint8 seq = m_nextSeq++;
    if (m_nextSeq == 0)
        m_nextSeq = 1;

    PendingCommand pending;
    pending.cmd = cmd;
    pending.seq = seq;
    pending.payload = QByteArray(8, char(0));
    pending.payload[0] = char(0x01);
    pending.payload[1] = char(cmd);
    pending.payload[2] = char(0x55);
    pending.payload[3] = char(d3);
    pending.payload[4] = char(d4);
    pending.payload[5] = char(d5);
    pending.payload[6] = char(d6);
    pending.payload[7] = char(seq);
    pending.attempts = 1;
    pending.timer.start();

    m_pending.insert((quint16(cmd) << 8) | seq, pending);

    CanFrameData frame;
    frame.id = 0x0100;
    frame.extended = true;
    frame.dlc = 8;
    frame.data = pending.payload;
    if (m_transport->sendFrame(frame)) {
        if (m_logger != nullptr)
            m_logger->logFrame(QStringLiteral("TX"), frame, commandName(cmd));
        emit protocolMessage(QStringLiteral("发送 %1 SEQ=%2").arg(commandName(cmd)).arg(seq));
    } else {
        m_pending.remove((quint16(cmd) << 8) | seq);
    }

    return seq;
}

void BmsProtocol::startUpload()
{
    sendCommand(0x02);
}

void BmsProtocol::stopUpload()
{
    sendCommand(0x03);
}

void BmsProtocol::setDsg(bool on)
{
    sendCommand(on ? 0x04 : 0x05);
}

void BmsProtocol::setChg(bool on)
{
    sendCommand(on ? 0x06 : 0x07);
}

void BmsProtocol::writeParam1(quint16 value)
{
    sendCommand(0x12, quint8(value >> 8), quint8(value & 0xFF));
}

void BmsProtocol::writeTempLimit(quint16 value)
{
    sendCommand(0x13, quint8(value >> 8), quint8(value & 0xFF));
}

void BmsProtocol::readParams()
{
    sendCommand(0x14);
}

void BmsProtocol::readSummary()
{
    sendCommand(0x15);
}

void BmsProtocol::readCellPage(quint8 page)
{
    sendCommand(0x16, page);
}

void BmsProtocol::readFaultWord()
{
    sendCommand(0x17);
}

void BmsProtocol::clearFaultWord()
{
    sendCommand(0x18, 0xA5, 0x5A);
}

void BmsProtocol::heartbeat(quint16 value)
{
    sendCommand(0x19, quint8(value >> 8), quint8(value & 0xFF));
}

void BmsProtocol::setUploadInterval(quint16 ms)
{
    if (ms < 100)
        ms = 100;
    if (ms > 5000)
        ms = 5000;
    sendCommand(0x1A, quint8(ms >> 8), quint8(ms & 0xFF));
}

QString BmsProtocol::commandName(quint8 cmd)
{
    switch (cmd) {
    case 0x02: return QStringLiteral("开始上传");
    case 0x03: return QStringLiteral("停止上传");
    case 0x04: return QStringLiteral("打开放电");
    case 0x05: return QStringLiteral("关闭放电");
    case 0x06: return QStringLiteral("打开充电");
    case 0x07: return QStringLiteral("关闭充电");
    case 0x12: return QStringLiteral("写参数1");
    case 0x13: return QStringLiteral("写温度上限");
    case 0x14: return QStringLiteral("读参数");
    case 0x15: return QStringLiteral("读汇总");
    case 0x16: return QStringLiteral("读单体分页");
    case 0x17: return QStringLiteral("读故障字");
    case 0x18: return QStringLiteral("清除故障");
    case 0x19: return QStringLiteral("心跳");
    case 0x1A: return QStringLiteral("设置上传间隔");
    default: return QStringLiteral("未知命令 0x%1").arg(cmd, 2, 16, QLatin1Char('0')).toUpper();
    }
}

QString BmsProtocol::resultName(quint8 result)
{
    switch (result) {
    case 0x00: return QStringLiteral("成功");
    case 0x01: return QStringLiteral("未知命令");
    case 0x02: return QStringLiteral("帧格式错误");
    case 0x03: return QStringLiteral("参数错误");
    case 0x05: return QStringLiteral("故障拒绝");
    default: return QStringLiteral("结果 0x%1").arg(result, 2, 16, QLatin1Char('0')).toUpper();
    }
}

QString BmsProtocol::stateName(int state)
{
    switch (state) {
    case 0x01: return QStringLiteral("待机");
    case 0x04: return QStringLiteral("故障");
    default: return QStringLiteral("状态 %1").arg(state);
    }
}

QString BmsProtocol::faultText(quint16 faultWord)
{
    QStringList bits;
    if (faultWord & 0x0001)
        bits << QStringLiteral("单体过压");
    if (faultWord & 0x0002)
        bits << QStringLiteral("单体欠压");
    if (faultWord & 0x0004)
        bits << QStringLiteral("过流");
    if (faultWord & 0x0008)
        bits << QStringLiteral("过温");
    if (bits.isEmpty())
        return QStringLiteral("无故障");
    return bits.join(QStringLiteral(" / "));
}

void BmsProtocol::handleFrame(const CanFrameData &frame)
{
    if (m_logger != nullptr)
        m_logger->logFrame(QStringLiteral("RX"), frame);

    if (frame.dlc != 8 || frame.data.size() < 8)
        return;

    const quint8 d0 = byteAt(frame.data, 0);
    const quint8 d1 = byteAt(frame.data, 1);
    if (d0 != 0xAA)
        return;

    if (frame.id >= 0x0001 && frame.id <= 0x0007) {
        parsePeriodicFrame(frame);
        return;
    }

    if (frame.id == 0x0101) {
        parseCommandResponse(frame);
        return;
    }

    if (frame.id == 0x0102) {
        emit protocolMessage(QStringLiteral("收到故障告警帧"));
        return;
    }

    Q_UNUSED(d1);
}

void BmsProtocol::checkTimeouts()
{
    const auto keys = m_pending.keys();
    for (quint16 key : keys) {
        auto it = m_pending.find(key);
        if (it == m_pending.end())
            continue;

        PendingCommand &pending = it.value();
        if (pending.timer.elapsed() < 300)
            continue;

        if (pending.attempts >= 3) {
            emit commandTimeout(pending.cmd, pending.seq);
            emit protocolMessage(QStringLiteral("%1 超时").arg(commandName(pending.cmd)));
            m_pending.erase(it);
            continue;
        }

        ++pending.attempts;
        pending.timer.restart();
        CanFrameData frame;
        frame.id = 0x0100;
        frame.extended = true;
        frame.dlc = 8;
        frame.data = pending.payload;
        if (m_transport != nullptr && m_transport->sendFrame(frame)) {
            if (m_logger != nullptr)
                m_logger->logFrame(QStringLiteral("TX"), frame, QStringLiteral("重发"));
            emit protocolMessage(QStringLiteral("重发 %1 SEQ=%2").arg(commandName(pending.cmd)).arg(pending.seq));
        }
    }
}

quint16 BmsProtocol::u16(quint8 high, quint8 low)
{
    return (quint16(high) << 8) | quint16(low);
}

qint16 BmsProtocol::s16(quint8 high, quint8 low)
{
    return qint16((quint16(high) << 8) | quint16(low));
}

quint8 BmsProtocol::byteAt(const QByteArray &data, int index)
{
    return index >= 0 && index < data.size() ? quint8(data.at(index)) : 0;
}

void BmsProtocol::parsePeriodicFrame(const CanFrameData &frame)
{
    const QByteArray &d = frame.data;
    switch (frame.id) {
    case 0x0001:
    case 0x0002:
    case 0x0003:
    case 0x0004:
    case 0x0005: {
        const int base = (frame.id - 0x0001) * 3 + 1;
        m_model->setCellVoltage(base + 0, u16(byteAt(d, 2), byteAt(d, 3)));
        m_model->setCellVoltage(base + 1, u16(byteAt(d, 4), byteAt(d, 5)));
        m_model->setCellVoltage(base + 2, u16(byteAt(d, 6), byteAt(d, 7)));
        break;
    }
    case 0x0006:
        m_model->setPackVoltage(u16(byteAt(d, 2), byteAt(d, 3)));
        m_model->setSoc(byteAt(d, 4));
        m_model->setCurrent(s16(byteAt(d, 5), byteAt(d, 6)));
        break;
    case 0x0007:
        m_model->setTemperature(qint8(byteAt(d, 2)));
        m_model->setMosState(byteAt(d, 3) != 0, byteAt(d, 4) != 0, byteAt(d, 5), u16(byteAt(d, 6), byteAt(d, 7)));
        break;
    default:
        break;
    }
}

void BmsProtocol::parseCommandResponse(const CanFrameData &frame)
{
    const QByteArray &d = frame.data;
    const quint8 cmd = byteAt(d, 1);
    const quint8 result = byteAt(d, 2);
    const quint8 seq = byteAt(d, 7);
    const quint16 key = (quint16(cmd) << 8) | seq;

    if (cmd == 0x16 && result == 0x00) {
        const quint8 cell = byteAt(d, 3);
        const quint16 mv = u16(byteAt(d, 4), byteAt(d, 5));
        CellPageCache &cache = m_cellPagesBySeq[seq];
        const auto pendingIt = m_pending.constFind(key);
        cache.page = pendingIt == m_pending.constEnd() ? 0 : byteAt(pendingIt.value().payload, 3);
        cache.seq = seq;
        cache.cellVoltageMv.insert(cell, mv);
        m_model->setCellVoltage(cell, mv);
        if (cache.cellVoltageMv.size() >= 3) {
            m_cellPagesBySeq.remove(seq);
            m_pending.remove(key);
            emit commandFinished(cmd, seq, result, QStringLiteral("单体分页接收完成"));
        }
        return;
    }

    applyCommandData(cmd, d);
    finishPending(cmd, seq, result, d);
}

void BmsProtocol::applyCommandData(quint8 cmd, const QByteArray &data)
{
    switch (cmd) {
    case 0x04:
    case 0x05:
    case 0x06:
    case 0x07:
        applyMosBytes(data);
        break;
    case 0x12:
        m_model->setParam1(u16(byteAt(data, 3), byteAt(data, 4)));
        m_model->setTempLimit(u16(byteAt(data, 5), byteAt(data, 6)));
        break;
    case 0x13:
        m_model->setParam1(u16(byteAt(data, 3), byteAt(data, 4)));
        m_model->setTempLimit(u16(byteAt(data, 5), byteAt(data, 6)));
        break;
    case 0x14:
        m_model->setParam1(u16(byteAt(data, 3), byteAt(data, 4)));
        m_model->setTempLimit(u16(byteAt(data, 5), byteAt(data, 6)));
        break;
    case 0x15:
        m_model->setPackVoltage(u16(byteAt(data, 3), byteAt(data, 4)));
        m_model->setSummarySoc(byteAt(data, 5));
        m_model->setMosState(m_model->snapshot().dsgOn,
                             m_model->snapshot().chgOn,
                             byteAt(data, 6),
                             m_model->snapshot().faultWord);
        break;
    case 0x17:
    case 0x18:
        m_model->setFaultWord(u16(byteAt(data, 3), byteAt(data, 4)));
        break;
    case 0x19:
        m_model->setHeartbeat(u16(byteAt(data, 3), byteAt(data, 4)));
        break;
    case 0x1A:
        m_model->setUploadInterval(u16(byteAt(data, 3), byteAt(data, 4)));
        break;
    default:
        break;
    }
}

void BmsProtocol::applyMosBytes(const QByteArray &data)
{
    const bool dsg = byteAt(data, 3) != 0;
    const bool chg = byteAt(data, 4) != 0;
    const int state = byteAt(data, 5);
    const quint16 fault = u16(0, byteAt(data, 6));
    m_model->setMosState(dsg, chg, state, fault);
}

void BmsProtocol::finishPending(quint8 cmd, quint8 seq, quint8 result, const QByteArray &data)
{
    Q_UNUSED(data);
    const quint16 key = (quint16(cmd) << 8) | seq;
    const auto it = m_pending.find(key);
    if (it != m_pending.end())
        m_pending.erase(it);

    const QString message = QStringLiteral("%1 -> %2").arg(commandName(cmd), resultName(result));
    emit commandFinished(cmd, seq, result, message);
    emit protocolMessage(message);
}

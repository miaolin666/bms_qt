#include "bmsdatamodel.h"

BmsDataModel::BmsDataModel(QObject *parent)
    : QObject(parent)
{
    m_snapshot.cellVoltageMv.resize(15);
}

const BmsSnapshot &BmsDataModel::snapshot() const
{
    return m_snapshot;
}

void BmsDataModel::setCellVoltage(int index1Based, int mv)
{
    if (index1Based < 1 || index1Based > m_snapshot.cellVoltageMv.size())
        return;
    m_snapshot.cellVoltageMv[index1Based - 1] = mv;
    m_snapshot.hasCellVoltage = true;
    emitChanged();
}

void BmsDataModel::setPackVoltage(int mv)
{
    m_snapshot.packVoltageMv = mv;
    m_snapshot.hasPackVoltage = true;
    emitChanged();
}

void BmsDataModel::setCurrent(int ma)
{
    m_snapshot.currentMa = ma;
    m_snapshot.hasCurrent = true;
    emitChanged();
}

void BmsDataModel::setSoc(int soc)
{
    m_snapshot.socPercent = soc;
    m_snapshot.hasSoc = true;
    emitChanged();
}

void BmsDataModel::setSummarySoc(int soc)
{
    m_snapshot.summarySocPercent = soc;
    m_snapshot.hasSummarySoc = true;
    emitChanged();
}

void BmsDataModel::setTemperature(int c)
{
    m_snapshot.temperatureC = c;
    m_snapshot.hasTemperature = true;
    emitChanged();
}

void BmsDataModel::setMosState(bool dsgOn, bool chgOn, int state, quint16 faultWord)
{
    m_snapshot.dsgOn = dsgOn;
    m_snapshot.chgOn = chgOn;
    m_snapshot.state = state;
    m_snapshot.faultWord = faultWord;
    m_snapshot.hasMosState = true;
    m_snapshot.hasFaultWord = true;
    emitChanged();
}

void BmsDataModel::setFaultWord(quint16 faultWord)
{
    m_snapshot.faultWord = faultWord;
    m_snapshot.hasFaultWord = true;
    emitChanged();
}

void BmsDataModel::setParam1(quint16 value)
{
    m_snapshot.param1 = value;
    m_snapshot.hasParam1 = true;
    emitChanged();
}

void BmsDataModel::setTempLimit(quint16 value)
{
    m_snapshot.tempLimit = value;
    m_snapshot.hasTempLimit = true;
    emitChanged();
}

void BmsDataModel::setHeartbeat(quint16 value)
{
    m_snapshot.heartbeat = value;
    m_snapshot.hasHeartbeat = true;
    emitChanged();
}

void BmsDataModel::setUploadInterval(quint16 value)
{
    m_snapshot.uploadIntervalMs = value;
    m_snapshot.hasUploadInterval = true;
    emitChanged();
}

void BmsDataModel::clear()
{
    m_snapshot = BmsSnapshot{};
    m_snapshot.cellVoltageMv.resize(15);
    emitChanged();
}

void BmsDataModel::emitChanged()
{
    emit snapshotChanged(m_snapshot);
}

#ifndef BMSDATAMODEL_H
#define BMSDATAMODEL_H

#include <QObject>
#include <QVector>

struct BmsSnapshot
{
    QVector<int> cellVoltageMv;
    int packVoltageMv = 0;
    int currentMa = 0;
    int socPercent = 0;
    int summarySocPercent = 0;
    int temperatureC = 0;
    bool dsgOn = false;
    bool chgOn = false;
    int state = 0;
    quint16 faultWord = 0;
    quint16 param1 = 0;
    quint16 tempLimit = 0;
    quint16 heartbeat = 0;
    quint16 uploadIntervalMs = 0;
    bool hasCellVoltage = false;
    bool hasPackVoltage = false;
    bool hasCurrent = false;
    bool hasSoc = false;
    bool hasSummarySoc = false;
    bool hasTemperature = false;
    bool hasMosState = false;
    bool hasFaultWord = false;
    bool hasParam1 = false;
    bool hasTempLimit = false;
    bool hasHeartbeat = false;
    bool hasUploadInterval = false;
};

class BmsDataModel : public QObject
{
    Q_OBJECT

public:
    explicit BmsDataModel(QObject *parent = nullptr);

    const BmsSnapshot &snapshot() const;

    void setCellVoltage(int index1Based, int mv);
    void setPackVoltage(int mv);
    void setCurrent(int ma);
    void setSoc(int soc);
    void setSummarySoc(int soc);
    void setTemperature(int c);
    void setMosState(bool dsgOn, bool chgOn, int state, quint16 faultWord);
    void setFaultWord(quint16 faultWord);
    void setParam1(quint16 value);
    void setTempLimit(quint16 value);
    void setHeartbeat(quint16 value);
    void setUploadInterval(quint16 value);
    void clear();

signals:
    void snapshotChanged(const BmsSnapshot &snapshot);

private:
    void emitChanged();

    BmsSnapshot m_snapshot;
};

#endif // BMSDATAMODEL_H

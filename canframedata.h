#ifndef CANFRAMEDATA_H
#define CANFRAMEDATA_H

#include <QByteArray>
#include <QtGlobal>

struct CanFrameData
{
    quint32 id = 0;
    bool extended = true;
    bool rtr = false;
    quint8 dlc = 0;
    QByteArray data;
};

#endif // CANFRAMEDATA_H

#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "bmsdatamodel.h"
#include "commandlogger.h"

#include <QList>
#include <QMainWindow>
#include <QStringList>
#include <QVector>

class BmsProtocol;
class CanTransport;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTableWidgetItem;
class QTabWidget;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

private slots:
    void refreshPorts();
    void updateConnectionMode();
    void connectDevice();
    void disconnectDevice();
    void updateConnectionState(bool connected);
    void updateSnapshot(const BmsSnapshot &snapshot);
    void appendLogRecord(const LogRecord &record);
    void exportLog();
    void sendManualFrame();
    void startCanDebug();
    void resetCanDebug();
    void clearDebugLists();
    void appendHomeFeedback(const QString &message);

private:
    QWidget *buildConnectionBar();
    QWidget *buildRealtimeTab();
    QWidget *buildHomeCommandPanel(QWidget *parent);
    QWidget *buildManualFramePanel(QWidget *parent);
    QWidget *buildRawFramePanel(QWidget *parent);
    QWidget *buildControlTab();
    QWidget *buildParamTab();
    QWidget *buildFaultTab();
    QWidget *buildLogTab();

    bool buildManualFrame(CanFrameData *frame, QString *errorMessage) const;
    void setCommandButtonsEnabled(bool enabled);
    void updateFaultList(quint16 faultWord);
    QString onOffText(bool value) const;
    QString mvText(int mv) const;
    QString maText(int ma) const;

    BmsDataModel *m_model = nullptr;
    CommandLogger *m_logger = nullptr;
    CanTransport *m_transport = nullptr;
    BmsProtocol *m_protocol = nullptr;

    QComboBox *m_portCombo = nullptr;
    QComboBox *m_backendCombo = nullptr;
    QComboBox *m_canPluginCombo = nullptr;
    QComboBox *m_serialBaudCombo = nullptr;
    QLabel *m_portLabel = nullptr;
    QLabel *m_canPluginLabel = nullptr;
    QLabel *m_serialBaudLabel = nullptr;
    QPushButton *m_refreshButton = nullptr;
    QPushButton *m_connectButton = nullptr;
    QPushButton *m_disconnectButton = nullptr;
    QLabel *m_statusLabel = nullptr;

    QTableWidget *m_cellTable = nullptr;
    QVector<QTableWidgetItem *> m_cellVoltageItems;
    QLabel *m_packVoltageLabel = nullptr;
    QLabel *m_currentLabel = nullptr;
    QLabel *m_socLabel = nullptr;
    QLabel *m_summarySocLabel = nullptr;
    QLabel *m_temperatureLabel = nullptr;
    QLabel *m_dsgLabel = nullptr;
    QLabel *m_chgLabel = nullptr;
    QLabel *m_stateLabel = nullptr;
    QLabel *m_faultLabel = nullptr;
    QLabel *m_heartbeatLabel = nullptr;
    QLabel *m_uploadIntervalLabel = nullptr;
    QLabel *m_param1Label = nullptr;
    QLabel *m_tempLimitLabel = nullptr;

    QSpinBox *m_uploadIntervalSpin = nullptr;
    QSpinBox *m_param1Spin = nullptr;
    QSpinBox *m_tempLimitSpin = nullptr;
    QList<QPushButton *> m_commandButtons;
    QStringList m_faultNames;

    QListWidget *m_faultList = nullptr;
    QLineEdit *m_manualIdEdit = nullptr;
    QComboBox *m_manualFormatCombo = nullptr;
    QLineEdit *m_manualDataEdit = nullptr;
    QTableWidget *m_homeFrameTable = nullptr;
    QPlainTextEdit *m_homeFeedbackEdit = nullptr;
    QTableWidget *m_logTable = nullptr;
};

#endif // MAINWINDOW_H

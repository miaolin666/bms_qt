#include "mainwindow.h"

#include "bmsprotocol.h"
#include "cantransport.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QDateTime>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QTableWidget>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <QStatusBar>

#include <utility>

namespace {

QTableWidgetItem *makeCellItem(const QString &text)
{
    auto *item = new QTableWidgetItem(text);
    item->setTextAlignment(Qt::AlignCenter);
    return item;
}

bool parseHexBytes(const QString &text, QByteArray *bytes, QString *errorMessage)
{
    bytes->clear();
    QString normalized = text.trimmed();
    if (normalized.isEmpty())
        return true;

    normalized.replace(',', ' ');
    normalized.replace(';', ' ');

    QStringList tokens = normalized.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    if (tokens.size() == 1) {
        QString compact = tokens.first();
        if (compact.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive))
            compact.remove(0, 2);
        if (compact.size() > 2 && compact.size() % 2 == 0) {
            tokens.clear();
            for (int i = 0; i < compact.size(); i += 2)
                tokens << compact.mid(i, 2);
        }
    }

    if (tokens.size() > 8) {
        if (errorMessage != nullptr)
            *errorMessage = QStringLiteral("数据最多 8 字节");
        return false;
    }

    for (QString token : tokens) {
        if (token.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive))
            token.remove(0, 2);
        bool ok = false;
        const uint value = token.toUInt(&ok, 16);
        if (!ok || value > 0xFF) {
            if (errorMessage != nullptr)
                *errorMessage = QStringLiteral("数据字节格式错误：%1").arg(token);
            return false;
        }
        bytes->append(char(value));
    }

    return true;
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_model(new BmsDataModel(this))
    , m_logger(new CommandLogger(this))
    , m_transport(new CanTransport(this))
    , m_protocol(new BmsProtocol(m_transport, m_model, m_logger, this))
{
    setWindowTitle(QStringLiteral("BMS-48Pro 上位机"));
    resize(1320, 860);

    auto *central = new QWidget(this);
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(8);
    root->addWidget(buildConnectionBar());

    auto *tabs = new QTabWidget(central);
    tabs->addTab(buildRealtimeTab(), QStringLiteral("实时数据"));
    tabs->addTab(buildParamTab(), QStringLiteral("参数"));
    tabs->addTab(buildFaultTab(), QStringLiteral("故障"));
    tabs->addTab(buildLogTab(), QStringLiteral("日志"));
    root->addWidget(tabs, 1);
    setCentralWidget(central);

    statusBar()->showMessage(QStringLiteral("未连接"));

    connect(m_transport, &CanTransport::connectionStateChanged, this, &MainWindow::updateConnectionState);
    connect(m_transport, &CanTransport::logMessage, m_logger, &CommandLogger::logText);
    connect(m_transport, &CanTransport::logMessage, this, &MainWindow::appendHomeFeedback);
    connect(m_protocol, &BmsProtocol::protocolMessage, m_logger, &CommandLogger::logText);
    connect(m_protocol, &BmsProtocol::protocolMessage, this, &MainWindow::appendHomeFeedback);
    connect(m_protocol, &BmsProtocol::commandFinished, this, [this](quint8 cmd, quint8 seq, quint8 result, const QString &message) {
        Q_UNUSED(cmd);
        appendHomeFeedback(QStringLiteral("反馈：%1 SEQ=%2 RESULT=0x%3")
                               .arg(message)
                               .arg(seq)
                               .arg(result, 2, 16, QLatin1Char('0'))
                               .toUpper());
    });
    connect(m_protocol, &BmsProtocol::commandTimeout, this, [this](quint8 cmd, quint8 seq) {
        appendHomeFeedback(QStringLiteral("超时：%1 SEQ=%2").arg(BmsProtocol::commandName(cmd)).arg(seq));
    });
    connect(m_logger, &CommandLogger::recordAdded, this, &MainWindow::appendLogRecord);
    connect(m_model, &BmsDataModel::snapshotChanged, this, &MainWindow::updateSnapshot);

    updateConnectionMode();
    updateConnectionState(false);
    updateSnapshot(m_model->snapshot());
}

MainWindow::~MainWindow() = default;

QWidget *MainWindow::buildConnectionBar()
{
    auto *group = new QGroupBox(QStringLiteral("CAN 连接"), this);
    auto *layout = new QHBoxLayout(group);

    m_backendCombo = new QComboBox(group);
    m_backendCombo->addItem(QStringLiteral("CANable CandleLight"), QVariant::fromValue(int(CanTransport::Backend::CandleLight)));
    m_backendCombo->addItem(QStringLiteral("CAN 接口"), QVariant::fromValue(int(CanTransport::Backend::CanBus)));
    m_backendCombo->addItem(QStringLiteral("SLCAN 串口"), QVariant::fromValue(int(CanTransport::Backend::SlcanSerial)));

    m_canPluginLabel = new QLabel(QStringLiteral("插件"), group);
    m_canPluginCombo = new QComboBox(group);
    m_portCombo = new QComboBox(group);
    m_portLabel = new QLabel(QStringLiteral("接口"), group);
    m_serialBaudCombo = new QComboBox(group);
    m_serialBaudCombo->addItem(QStringLiteral("2000000"), 2000000);
    m_serialBaudCombo->addItem(QStringLiteral("1000000"), 1000000);
    m_serialBaudCombo->addItem(QStringLiteral("500000"), 500000);
    m_serialBaudCombo->addItem(QStringLiteral("115200"), 115200);
    m_serialBaudCombo->setCurrentIndex(0);

    m_refreshButton = new QPushButton(QStringLiteral("刷新端口"), group);
    m_connectButton = new QPushButton(QStringLiteral("连接"), group);
    m_disconnectButton = new QPushButton(QStringLiteral("断开"), group);
    m_statusLabel = new QLabel(QStringLiteral("未连接"), group);

    m_serialBaudLabel = new QLabel(QStringLiteral("串口波特率"), group);

    layout->addWidget(new QLabel(QStringLiteral("模式"), group));
    layout->addWidget(m_backendCombo);
    layout->addWidget(m_canPluginLabel);
    layout->addWidget(m_canPluginCombo);
    layout->addWidget(m_portLabel);
    layout->addWidget(m_portCombo, 1);
    layout->addWidget(m_serialBaudLabel);
    layout->addWidget(m_serialBaudCombo);
    layout->addWidget(m_refreshButton);
    layout->addWidget(m_connectButton);
    layout->addWidget(m_disconnectButton);
    layout->addWidget(m_statusLabel, 1);

    connect(m_refreshButton, &QPushButton::clicked, this, &MainWindow::refreshPorts);
    connect(m_backendCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::updateConnectionMode);
    connect(m_canPluginCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::refreshPorts);
    connect(m_connectButton, &QPushButton::clicked, this, &MainWindow::connectDevice);
    connect(m_disconnectButton, &QPushButton::clicked, this, &MainWindow::disconnectDevice);

    return group;
}

QWidget *MainWindow::buildRealtimeTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QHBoxLayout(page);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(10);

    auto *left = new QGroupBox(QStringLiteral("单体电压"), page);
    auto *leftLayout = new QVBoxLayout(left);
    m_cellTable = new QTableWidget(15, 2, left);
    m_cellTable->setHorizontalHeaderLabels({QStringLiteral("电芯"), QStringLiteral("电压 (mV)")});
    m_cellTable->horizontalHeader()->setStretchLastSection(true);
    m_cellTable->verticalHeader()->setVisible(false);
    m_cellTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_cellTable->setSelectionMode(QAbstractItemView::NoSelection);
    m_cellTable->setAlternatingRowColors(true);
    m_cellTable->setMinimumWidth(320);
    m_cellTable->setMinimumHeight(360);

    for (int i = 0; i < 15; ++i) {
        m_cellTable->setItem(i, 0, makeCellItem(QStringLiteral("Cell %1").arg(i + 1)));
        auto *valueItem = makeCellItem(QStringLiteral("-"));
        m_cellTable->setItem(i, 1, valueItem);
        m_cellVoltageItems.append(valueItem);
    }
    leftLayout->addWidget(m_cellTable, 2);
    leftLayout->addWidget(buildRawFramePanel(page), 1);

    auto *right = new QGroupBox(QStringLiteral("汇总信息"), page);
    auto *form = new QFormLayout(right);
    right->setMinimumHeight(210);

    m_packVoltageLabel = new QLabel(QStringLiteral("-"), right);
    m_currentLabel = new QLabel(QStringLiteral("-"), right);
    m_socLabel = new QLabel(QStringLiteral("-"), right);
    m_summarySocLabel = new QLabel(QStringLiteral("-"), right);
    m_temperatureLabel = new QLabel(QStringLiteral("-"), right);
    m_dsgLabel = new QLabel(QStringLiteral("-"), right);
    m_chgLabel = new QLabel(QStringLiteral("-"), right);
    m_stateLabel = new QLabel(QStringLiteral("-"), right);
    m_faultLabel = new QLabel(QStringLiteral("-"), right);
    m_heartbeatLabel = new QLabel(QStringLiteral("-"), right);
    m_uploadIntervalLabel = new QLabel(QStringLiteral("-"), right);
    m_param1Label = new QLabel(QStringLiteral("-"), right);
    m_tempLimitLabel = new QLabel(QStringLiteral("-"), right);

    form->addRow(QStringLiteral("总电压(周期0x06)"), m_packVoltageLabel);
    form->addRow(QStringLiteral("电流(周期0x06)"), m_currentLabel);
    form->addRow(QStringLiteral("SOC(周期0x06)"), m_socLabel);
    form->addRow(QStringLiteral("SOC(读汇总0x15)"), m_summarySocLabel);
    form->addRow(QStringLiteral("温度(周期0x07)"), m_temperatureLabel);
    form->addRow(QStringLiteral("DSG 放电MOS"), m_dsgLabel);
    form->addRow(QStringLiteral("CHG 充电MOS"), m_chgLabel);
    form->addRow(QStringLiteral("BMS 状态"), m_stateLabel);
    form->addRow(QStringLiteral("故障字"), m_faultLabel);
    form->addRow(QStringLiteral("心跳(命令0x19)"), m_heartbeatLabel);
    form->addRow(QStringLiteral("上传间隔(命令0x1A)"), m_uploadIntervalLabel);
    form->addRow(QStringLiteral("参数1(命令0x14)"), m_param1Label);
    form->addRow(QStringLiteral("温度上限(命令0x14)"), m_tempLimitLabel);

    auto *rightPanel = new QWidget(page);
    auto *rightLayout = new QVBoxLayout(rightPanel);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(10);
    rightLayout->addWidget(right);
    rightLayout->addWidget(buildHomeCommandPanel(page));
    rightLayout->addWidget(buildManualFramePanel(page));

    auto *feedbackGroup = new QGroupBox(QStringLiteral("首页反馈"), page);
    auto *feedbackLayout = new QVBoxLayout(feedbackGroup);
    m_homeFeedbackEdit = new QPlainTextEdit(feedbackGroup);
    m_homeFeedbackEdit->setReadOnly(true);
    m_homeFeedbackEdit->setMaximumBlockCount(300);
    m_homeFeedbackEdit->setMinimumHeight(90);
    m_homeFeedbackEdit->setPlaceholderText(QStringLiteral("连接、发送、命令响应和超时信息会显示在这里。"));
    feedbackLayout->addWidget(m_homeFeedbackEdit);
    rightLayout->addWidget(feedbackGroup);
    rightLayout->addStretch(1);

    auto *rightScroll = new QScrollArea(page);
    rightScroll->setWidgetResizable(true);
    rightScroll->setFrameShape(QFrame::NoFrame);
    rightScroll->setWidget(rightPanel);

    layout->addWidget(left, 3);
    layout->addWidget(rightScroll, 2);
    return page;
}

QWidget *MainWindow::buildHomeCommandPanel(QWidget *parent)
{
    auto *group = new QGroupBox(QStringLiteral("首页控制 / 调试"), parent);
    auto *layout = new QVBoxLayout(group);
    group->setMinimumHeight(260);

    auto *debugRow = new QHBoxLayout();
    auto *startCanButton = new QPushButton(QStringLiteral("启动 CAN"), group);
    auto *resetCanButton = new QPushButton(QStringLiteral("复位 CAN"), group);
    auto *clearListButton = new QPushButton(QStringLiteral("清空列表"), group);
    for (QPushButton *button : {startCanButton, resetCanButton, clearListButton})
        button->setMinimumHeight(28);
    debugRow->addWidget(startCanButton);
    debugRow->addWidget(resetCanButton);
    debugRow->addWidget(clearListButton);
    connect(startCanButton, &QPushButton::clicked, this, &MainWindow::startCanDebug);
    connect(resetCanButton, &QPushButton::clicked, this, &MainWindow::resetCanDebug);
    connect(clearListButton, &QPushButton::clicked, this, &MainWindow::clearDebugLists);

    auto *grid = new QGridLayout();
    auto addButton = [&](const QString &text, int row, int col, auto slot) {
        auto *button = new QPushButton(text, group);
        button->setMinimumHeight(26);
        grid->addWidget(button, row, col);
        connect(button, &QPushButton::clicked, this, slot);
        m_commandButtons.append(button);
    };

    addButton(QStringLiteral("开始上传"), 0, 0, [this] { m_protocol->startUpload(); });
    addButton(QStringLiteral("停止上传"), 0, 1, [this] { m_protocol->stopUpload(); });
    addButton(QStringLiteral("打开放电"), 1, 0, [this] { m_protocol->setDsg(true); });
    addButton(QStringLiteral("关闭放电"), 1, 1, [this] { m_protocol->setDsg(false); });
    addButton(QStringLiteral("打开充电"), 2, 0, [this] { m_protocol->setChg(true); });
    addButton(QStringLiteral("关闭充电"), 2, 1, [this] { m_protocol->setChg(false); });
    addButton(QStringLiteral("读汇总"), 3, 0, [this] { m_protocol->readSummary(); });
    addButton(QStringLiteral("读单体 0"), 3, 1, [this] { m_protocol->readCellPage(0); });
    addButton(QStringLiteral("读单体 1"), 4, 0, [this] { m_protocol->readCellPage(1); });
    addButton(QStringLiteral("读单体 2"), 4, 1, [this] { m_protocol->readCellPage(2); });
    addButton(QStringLiteral("读故障"), 5, 0, [this] { m_protocol->readFaultWord(); });
    addButton(QStringLiteral("清故障"), 5, 1, [this] { m_protocol->clearFaultWord(); });
    addButton(QStringLiteral("心跳"), 6, 0, [this] { m_protocol->heartbeat(); });

    auto *intervalButton = new QPushButton(QStringLiteral("设置间隔"), group);
    intervalButton->setMinimumHeight(26);
    if (m_uploadIntervalSpin == nullptr) {
        m_uploadIntervalSpin = new QSpinBox(group);
        m_uploadIntervalSpin->setRange(100, 5000);
        m_uploadIntervalSpin->setSingleStep(100);
        m_uploadIntervalSpin->setValue(1000);
        m_uploadIntervalSpin->setMinimumHeight(26);
    }
    connect(intervalButton, &QPushButton::clicked, this, [this] {
        m_protocol->setUploadInterval(static_cast<quint16>(m_uploadIntervalSpin->value()));
    });
    m_commandButtons.append(intervalButton);
    grid->addWidget(new QLabel(QStringLiteral("上传间隔(ms)"), group), 6, 1);
    grid->addWidget(m_uploadIntervalSpin, 7, 0);
    grid->addWidget(intervalButton, 7, 1);

    layout->addLayout(debugRow);
    layout->addLayout(grid);
    return group;
}

QWidget *MainWindow::buildManualFramePanel(QWidget *parent)
{
    auto *group = new QGroupBox(QStringLiteral("手动发送 CAN 帧"), parent);
    auto *form = new QFormLayout(group);
    group->setMinimumHeight(185);

    m_manualIdEdit = new QLineEdit(QStringLiteral("0x100"), group);
    m_manualIdEdit->setPlaceholderText(QStringLiteral("如 0x100 或 123"));
    m_manualFormatCombo = new QComboBox(group);
    m_manualFormatCombo->addItem(QStringLiteral("扩展帧 29-bit"), true);
    m_manualFormatCombo->addItem(QStringLiteral("标准帧 11-bit"), false);
    m_manualDataEdit = new QLineEdit(QStringLiteral("01 02 55 00 00 00 00 01"), group);
    m_manualDataEdit->setPlaceholderText(QStringLiteral("最多 8 字节，如 01 02 55 00 00 00 00 01"));
    auto *sendButton = new QPushButton(QStringLiteral("发送"), group);
    for (QWidget *widget : {static_cast<QWidget *>(m_manualIdEdit),
                            static_cast<QWidget *>(m_manualFormatCombo),
                            static_cast<QWidget *>(m_manualDataEdit),
                            static_cast<QWidget *>(sendButton)})
        widget->setMinimumHeight(26);
    connect(sendButton, &QPushButton::clicked, this, &MainWindow::sendManualFrame);

    form->addRow(QStringLiteral("帧 ID"), m_manualIdEdit);
    form->addRow(QStringLiteral("帧格式"), m_manualFormatCombo);
    form->addRow(QStringLiteral("数据"), m_manualDataEdit);
    form->addRow(sendButton);
    return group;
}

QWidget *MainWindow::buildRawFramePanel(QWidget *parent)
{
    auto *group = new QGroupBox(QStringLiteral("原始 CAN 帧"), parent);
    auto *layout = new QVBoxLayout(group);
    group->setMinimumHeight(210);
    m_homeFrameTable = new QTableWidget(0, 5, group);
    m_homeFrameTable->setHorizontalHeaderLabels({QStringLiteral("时间"),
                                                 QStringLiteral("方向"),
                                                 QStringLiteral("ID"),
                                                 QStringLiteral("数据"),
                                                 QStringLiteral("说明")});
    m_homeFrameTable->horizontalHeader()->setStretchLastSection(true);
    m_homeFrameTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_homeFrameTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_homeFrameTable->setAlternatingRowColors(true);
    m_homeFrameTable->setMinimumHeight(160);
    layout->addWidget(m_homeFrameTable);
    return group;
}

QWidget *MainWindow::buildControlTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);

    auto *cmdGroup = new QGroupBox(QStringLiteral("命令控制"), page);
    auto *grid = new QGridLayout(cmdGroup);

    auto addButton = [&](const QString &text, int row, int col, auto slot) {
        auto *button = new QPushButton(text, cmdGroup);
        grid->addWidget(button, row, col);
        connect(button, &QPushButton::clicked, this, slot);
        m_commandButtons.append(button);
    };

    addButton(QStringLiteral("开始上传"), 0, 0, [this] { m_protocol->startUpload(); });
    addButton(QStringLiteral("停止上传"), 0, 1, [this] { m_protocol->stopUpload(); });
    addButton(QStringLiteral("打开放电"), 1, 0, [this] { m_protocol->setDsg(true); });
    addButton(QStringLiteral("关闭放电"), 1, 1, [this] { m_protocol->setDsg(false); });
    addButton(QStringLiteral("打开充电"), 2, 0, [this] { m_protocol->setChg(true); });
    addButton(QStringLiteral("关闭充电"), 2, 1, [this] { m_protocol->setChg(false); });
    addButton(QStringLiteral("读汇总"), 3, 0, [this] { m_protocol->readSummary(); });
    addButton(QStringLiteral("读单体页 0"), 3, 1, [this] { m_protocol->readCellPage(0); });
    addButton(QStringLiteral("读单体页 1"), 4, 0, [this] { m_protocol->readCellPage(1); });
    addButton(QStringLiteral("读单体页 2"), 4, 1, [this] { m_protocol->readCellPage(2); });
    addButton(QStringLiteral("读故障字"), 5, 0, [this] { m_protocol->readFaultWord(); });
    addButton(QStringLiteral("清除故障"), 5, 1, [this] { m_protocol->clearFaultWord(); });
    addButton(QStringLiteral("心跳"), 6, 0, [this] { m_protocol->heartbeat(); });

    auto *intervalLabel = new QLabel(QStringLiteral("上传间隔 (ms)"), cmdGroup);
    m_uploadIntervalSpin = new QSpinBox(cmdGroup);
    m_uploadIntervalSpin->setRange(100, 5000);
    m_uploadIntervalSpin->setSingleStep(100);
    m_uploadIntervalSpin->setValue(1000);
    auto *intervalButton = new QPushButton(QStringLiteral("设置"), cmdGroup);
    connect(intervalButton, &QPushButton::clicked, this, [this] {
        m_protocol->setUploadInterval(static_cast<quint16>(m_uploadIntervalSpin->value()));
    });
    m_commandButtons.append(intervalButton);

    grid->addWidget(intervalLabel, 7, 0);
    grid->addWidget(m_uploadIntervalSpin, 7, 1);
    grid->addWidget(intervalButton, 7, 2);

    layout->addWidget(cmdGroup);
    layout->addStretch(1);
    return page;
}

QWidget *MainWindow::buildParamTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);

    auto *group = new QGroupBox(QStringLiteral("参数读写"), page);
    auto *form = new QFormLayout(group);

    m_param1Spin = new QSpinBox(group);
    m_param1Spin->setRange(0, 65535);
    m_param1Spin->setDisplayIntegerBase(16);
    m_param1Spin->setPrefix(QStringLiteral("0x"));
    m_param1Spin->setValue(0x1234);

    m_tempLimitSpin = new QSpinBox(group);
    m_tempLimitSpin->setRange(0, 65535);
    m_tempLimitSpin->setDisplayIntegerBase(16);
    m_tempLimitSpin->setPrefix(QStringLiteral("0x"));
    m_tempLimitSpin->setValue(60);

    auto *writeParamButton = new QPushButton(QStringLiteral("写参数 1"), group);
    auto *writeTempButton = new QPushButton(QStringLiteral("写温度上限"), group);
    auto *readParamButton = new QPushButton(QStringLiteral("读参数"), group);

    connect(writeParamButton, &QPushButton::clicked, this, [this] {
        m_protocol->writeParam1(static_cast<quint16>(m_param1Spin->value()));
    });
    connect(writeTempButton, &QPushButton::clicked, this, [this] {
        m_protocol->writeTempLimit(static_cast<quint16>(m_tempLimitSpin->value()));
    });
    connect(readParamButton, &QPushButton::clicked, this, [this] { m_protocol->readParams(); });
    m_commandButtons.append(writeParamButton);
    m_commandButtons.append(writeTempButton);
    m_commandButtons.append(readParamButton);

    form->addRow(QStringLiteral("参数 1"), m_param1Spin);
    form->addRow(QStringLiteral("温度上限"), m_tempLimitSpin);
    form->addRow(writeParamButton);
    form->addRow(writeTempButton);
    form->addRow(readParamButton);

    layout->addWidget(group);
    layout->addStretch(1);
    return page;
}

QWidget *MainWindow::buildFaultTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QHBoxLayout(page);

    auto *left = new QGroupBox(QStringLiteral("故障查询"), page);
    auto *leftLayout = new QVBoxLayout(left);
    auto *readButton = new QPushButton(QStringLiteral("查询故障字"), left);
    auto *clearButton = new QPushButton(QStringLiteral("清除故障字"), left);
    m_faultList = new QListWidget(left);
    m_faultNames = {QStringLiteral("单体过压"),
                    QStringLiteral("单体欠压"),
                    QStringLiteral("过流"),
                    QStringLiteral("过温")};
    for (const QString &name : std::as_const(m_faultNames))
        m_faultList->addItem(name);
    leftLayout->addWidget(readButton);
    leftLayout->addWidget(clearButton);
    leftLayout->addWidget(m_faultList, 1);

    connect(readButton, &QPushButton::clicked, this, [this] { m_protocol->readFaultWord(); });
    connect(clearButton, &QPushButton::clicked, this, [this] { m_protocol->clearFaultWord(); });
    m_commandButtons.append(readButton);
    m_commandButtons.append(clearButton);

    auto *right = new QGroupBox(QStringLiteral("当前故障说明"), page);
    auto *rightLayout = new QVBoxLayout(right);
    auto *desc = new QLabel(QStringLiteral("按位显示当前故障字"), right);
    desc->setWordWrap(true);
    rightLayout->addWidget(desc);
    rightLayout->addStretch(1);

    layout->addWidget(left, 1);
    layout->addWidget(right, 1);
    return page;
}

QWidget *MainWindow::buildLogTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);

    m_logTable = new QTableWidget(0, 5, page);
    m_logTable->setHorizontalHeaderLabels({QStringLiteral("时间"),
                                           QStringLiteral("方向"),
                                           QStringLiteral("ID"),
                                           QStringLiteral("数据"),
                                           QStringLiteral("说明")});
    m_logTable->horizontalHeader()->setStretchLastSection(true);
    m_logTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_logTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_logTable->setAlternatingRowColors(true);

    auto *bar = new QHBoxLayout();
    auto *exportButton = new QPushButton(QStringLiteral("导出 CSV"), page);
    auto *clearButton = new QPushButton(QStringLiteral("清空"), page);
    connect(exportButton, &QPushButton::clicked, this, &MainWindow::exportLog);
    connect(clearButton, &QPushButton::clicked, this, &MainWindow::clearDebugLists);
    bar->addWidget(exportButton);
    bar->addWidget(clearButton);
    bar->addStretch(1);

    layout->addLayout(bar);
    layout->addWidget(m_logTable, 1);
    return page;
}

void MainWindow::refreshPorts()
{
    m_portCombo->clear();

    const auto backend = static_cast<CanTransport::Backend>(m_backendCombo->currentData().toInt());
    if (backend == CanTransport::Backend::CandleLight) {
        const auto devices = CanTransport::availableCandleLightDevices();
        for (const auto &device : devices)
            m_portCombo->addItem(device.displayName, device.name);
        if (m_portCombo->count() == 0)
            m_portCombo->addItem(QStringLiteral("未发现 CANable CandleLight 设备"), QString());
        return;
    }

    if (backend == CanTransport::Backend::CanBus) {
        if (m_canPluginCombo->count() == 0) {
            m_portCombo->addItem(QStringLiteral("未检测到 Qt CANBus 插件，请重新 qmake 或检查插件路径"), QString());
            return;
        }

        const QString selectedPlugin = m_canPluginCombo->currentData().toString();
        const auto interfaces = CanTransport::availableCanInterfaces();
        for (const auto &iface : interfaces) {
            if (iface.plugin == selectedPlugin)
                m_portCombo->addItem(iface.displayName, iface.name);
        }

        if (m_portCombo->count() == 0)
            m_portCombo->addItem(QStringLiteral("未发现 CAN 接口"), QString());
        return;
    }

    const auto ports = CanTransport::availableSlcanPorts();
    for (const auto &port : ports)
        m_portCombo->addItem(port.displayName, port.name);

    if (m_portCombo->count() == 0)
        m_portCombo->addItem(QStringLiteral("未发现 SLCAN 串口"), QString());
}

void MainWindow::updateConnectionMode()
{
    const auto backend = static_cast<CanTransport::Backend>(m_backendCombo->currentData().toInt());
    const bool canBusMode = backend == CanTransport::Backend::CanBus;
    const bool candleMode = backend == CanTransport::Backend::CandleLight;

    m_canPluginLabel->setVisible(canBusMode);
    m_canPluginCombo->setVisible(canBusMode);
    m_serialBaudLabel->setVisible(!canBusMode && !candleMode);
    m_serialBaudCombo->setVisible(!canBusMode && !candleMode);
    if (candleMode)
        m_portLabel->setText(QStringLiteral("设备"));
    else
        m_portLabel->setText(canBusMode ? QStringLiteral("CAN接口") : QStringLiteral("串口"));

    if (canBusMode) {
        const QString currentPlugin = m_canPluginCombo->currentData().toString();
        m_canPluginCombo->clear();
        const QStringList plugins = CanTransport::availableCanPlugins();
        for (const QString &plugin : plugins)
            m_canPluginCombo->addItem(plugin, plugin);
        const int index = m_canPluginCombo->findData(currentPlugin);
        if (index >= 0)
            m_canPluginCombo->setCurrentIndex(index);
        if (m_canPluginCombo->count() == 0)
            m_logger->logText(QStringLiteral("未检测到 Qt CANBus 插件，请重新 qmake 或检查插件路径"));
    }

    refreshPorts();
}

void MainWindow::connectDevice()
{
    const QString interfaceName = m_portCombo->currentData().toString();
    if (interfaceName.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("提示"), QStringLiteral("请选择 CAN 接口"));
        return;
    }

    const auto backend = static_cast<CanTransport::Backend>(m_backendCombo->currentData().toInt());
    if (backend == CanTransport::Backend::CandleLight) {
        if (!m_transport->openCandleLight(interfaceName, 500000)) {
            QMessageBox::warning(this,
                                 QStringLiteral("连接失败"),
                                 QStringLiteral("无法打开 CANable CandleLight\n\n%1")
                                     .arg(m_transport->lastErrorString()));
        }
        return;
    }

    if (backend == CanTransport::Backend::CanBus) {
        const QString plugin = m_canPluginCombo->currentData().toString();
        if (!m_transport->openCanBus(plugin, interfaceName, 500000)) {
            QMessageBox::warning(this,
                                 QStringLiteral("连接失败"),
                                 QStringLiteral("无法打开 CAN 接口\n\n%1").arg(m_transport->lastErrorString()));
        }
        return;
    }

    const int baudRate = m_serialBaudCombo->currentData().toInt();
    if (!m_transport->openSlcanPort(interfaceName, baudRate)) {
        QMessageBox::warning(this,
                             QStringLiteral("连接失败"),
                             QStringLiteral("无法打开 SLCAN 串口\n\n%1").arg(m_transport->lastErrorString()));
    }
}

void MainWindow::disconnectDevice()
{
    m_transport->closePort();
}

void MainWindow::updateConnectionState(bool connected)
{
    m_statusLabel->setText(connected ? QStringLiteral("已连接") : QStringLiteral("未连接"));
    setCommandButtonsEnabled(connected);
    m_disconnectButton->setEnabled(connected);
    m_connectButton->setEnabled(!connected);
    statusBar()->showMessage(connected ? QStringLiteral("CAN 已连接") : QStringLiteral("CAN 已断开"));
}

void MainWindow::updateSnapshot(const BmsSnapshot &snapshot)
{
    for (int i = 0; i < m_cellVoltageItems.size() && i < snapshot.cellVoltageMv.size(); ++i)
        m_cellVoltageItems[i]->setText(snapshot.cellVoltageMv.at(i) > 0 ? mvText(snapshot.cellVoltageMv.at(i))
                                                                        : QStringLiteral("未收到"));

    m_packVoltageLabel->setText(snapshot.hasPackVoltage ? mvText(snapshot.packVoltageMv) : QStringLiteral("未收到周期帧"));
    m_currentLabel->setText(snapshot.hasCurrent ? maText(snapshot.currentMa) : QStringLiteral("未收到周期帧"));
    m_socLabel->setText(snapshot.hasSoc ? QStringLiteral("%1 %").arg(snapshot.socPercent) : QStringLiteral("未收到周期帧"));
    m_summarySocLabel->setText(snapshot.hasSummarySoc ? QStringLiteral("%1 %").arg(snapshot.summarySocPercent)
                                                      : QStringLiteral("未读取"));
    m_temperatureLabel->setText(QStringLiteral("%1 °C").arg(snapshot.temperatureC));
    if (!snapshot.hasTemperature)
        m_temperatureLabel->setText(QStringLiteral("未收到周期帧"));
    m_dsgLabel->setText(snapshot.hasMosState ? onOffText(snapshot.dsgOn) : QStringLiteral("未收到MOS状态"));
    m_chgLabel->setText(snapshot.hasMosState ? onOffText(snapshot.chgOn) : QStringLiteral("未收到MOS状态"));
    m_stateLabel->setText(snapshot.hasMosState ? BmsProtocol::stateName(snapshot.state) : QStringLiteral("未收到状态"));
    m_faultLabel->setText(QStringLiteral("0x%1 %2")
                              .arg(snapshot.faultWord, 4, 16, QLatin1Char('0'))
                              .toUpper()
                              .arg(BmsProtocol::faultText(snapshot.faultWord)));
    if (!snapshot.hasFaultWord)
        m_faultLabel->setText(QStringLiteral("未读取"));
    m_heartbeatLabel->setText(snapshot.hasHeartbeat ? QString::number(snapshot.heartbeat) : QStringLiteral("未回显"));
    m_uploadIntervalLabel->setText(snapshot.hasUploadInterval ? QStringLiteral("%1 ms").arg(snapshot.uploadIntervalMs)
                                                              : QStringLiteral("未回显"));
    m_param1Label->setText(snapshot.hasParam1 ? QStringLiteral("0x%1")
                                                    .arg(snapshot.param1, 4, 16, QLatin1Char('0'))
                                                    .toUpper()
                                              : QStringLiteral("未读取"));
    m_tempLimitLabel->setText(snapshot.hasTempLimit ? QStringLiteral("0x%1 (%2 °C)")
                                                          .arg(snapshot.tempLimit, 4, 16, QLatin1Char('0'))
                                                          .arg(snapshot.tempLimit)
                                                          .toUpper()
                                                    : QStringLiteral("未读取"));

    updateFaultList(snapshot.faultWord);
}

void MainWindow::appendLogRecord(const LogRecord &record)
{
    if (m_logTable != nullptr) {
        const int row = m_logTable->rowCount();
        m_logTable->insertRow(row);
        m_logTable->setItem(row, 0, new QTableWidgetItem(record.timestamp));
        m_logTable->setItem(row, 1, new QTableWidgetItem(record.direction));
        m_logTable->setItem(row, 2, new QTableWidgetItem(record.id));
        m_logTable->setItem(row, 3, new QTableWidgetItem(record.data));
        m_logTable->setItem(row, 4, new QTableWidgetItem(record.note));
        m_logTable->scrollToBottom();
    }

    if (m_homeFrameTable != nullptr && !record.id.isEmpty()) {
        const int row = m_homeFrameTable->rowCount();
        m_homeFrameTable->insertRow(row);
        m_homeFrameTable->setItem(row, 0, new QTableWidgetItem(record.timestamp));
        m_homeFrameTable->setItem(row, 1, new QTableWidgetItem(record.direction));
        m_homeFrameTable->setItem(row, 2, new QTableWidgetItem(record.id));
        m_homeFrameTable->setItem(row, 3, new QTableWidgetItem(record.data));
        m_homeFrameTable->setItem(row, 4, new QTableWidgetItem(record.note));
        m_homeFrameTable->scrollToBottom();
    }
}

void MainWindow::exportLog()
{
    const QString fileName = QFileDialog::getSaveFileName(this,
                                                          QStringLiteral("导出日志"),
                                                          QStringLiteral("bms_log.csv"),
                                                          QStringLiteral("CSV Files (*.csv)"));
    if (fileName.isEmpty())
        return;

    QString error;
    if (!m_logger->exportCsv(fileName, &error))
        QMessageBox::warning(this, QStringLiteral("导出失败"), error);
}

void MainWindow::sendManualFrame()
{
    CanFrameData frame;
    QString error;
    if (!buildManualFrame(&frame, &error)) {
        QMessageBox::warning(this, QStringLiteral("手动发送失败"), error);
        appendHomeFeedback(QStringLiteral("手动发送失败：%1").arg(error));
        return;
    }

    if (m_transport == nullptr || !m_transport->isOpen()) {
        QMessageBox::warning(this, QStringLiteral("手动发送失败"), QStringLiteral("CAN 未连接"));
        appendHomeFeedback(QStringLiteral("手动发送失败：CAN 未连接"));
        return;
    }

    if (!m_transport->sendFrame(frame)) {
        appendHomeFeedback(QStringLiteral("手动发送失败：%1").arg(m_transport->lastErrorString()));
        return;
    }

    m_logger->logFrame(QStringLiteral("TX"), frame, QStringLiteral("手动发送"));
    appendHomeFeedback(QStringLiteral("手动发送成功：ID=0x%1 DLC=%2")
                           .arg(frame.id, frame.extended ? 8 : 3, 16, QLatin1Char('0'))
                           .arg(frame.dlc)
                           .toUpper());
}

void MainWindow::startCanDebug()
{
    if (m_transport == nullptr)
        return;

    if (!m_transport->isOpen()) {
        appendHomeFeedback(QStringLiteral("启动 CAN：当前未连接，先尝试打开所选设备"));
        connectDevice();
    }

    if (!m_transport->isOpen()) {
        appendHomeFeedback(QStringLiteral("启动 CAN 失败：CAN 仍未连接"));
        return;
    }

    appendHomeFeedback(QStringLiteral("启动 CAN：发送开始上传和心跳"));
    m_protocol->startUpload();
    m_protocol->heartbeat();
}

void MainWindow::resetCanDebug()
{
    appendHomeFeedback(QStringLiteral("复位 CAN：关闭当前连接并重新打开"));
    if (m_transport != nullptr)
        m_transport->closePort();
    m_model->clear();
    connectDevice();

    if (m_transport != nullptr && m_transport->isOpen())
        appendHomeFeedback(QStringLiteral("复位 CAN：重新连接成功"));
    else
        appendHomeFeedback(QStringLiteral("复位 CAN：重新连接失败"));
}

void MainWindow::clearDebugLists()
{
    if (m_logTable != nullptr)
        m_logTable->setRowCount(0);
    if (m_homeFrameTable != nullptr)
        m_homeFrameTable->setRowCount(0);
    if (m_homeFeedbackEdit != nullptr)
        m_homeFeedbackEdit->clear();
    if (m_logger != nullptr)
        m_logger->clear();
}

void MainWindow::appendHomeFeedback(const QString &message)
{
    if (m_homeFeedbackEdit == nullptr || message.isEmpty())
        return;
    const QString time = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
    m_homeFeedbackEdit->appendPlainText(QStringLiteral("[%1] %2").arg(time, message));
}

bool MainWindow::buildManualFrame(CanFrameData *frame, QString *errorMessage) const
{
    if (frame == nullptr)
        return false;

    bool ok = false;
    const quint32 id = m_manualIdEdit->text().trimmed().toUInt(&ok, 0);
    if (!ok) {
        if (errorMessage != nullptr)
            *errorMessage = QStringLiteral("帧 ID 格式错误");
        return false;
    }

    const bool extended = m_manualFormatCombo->currentData().toBool();
    if ((!extended && id > 0x7FF) || (extended && id > 0x1FFFFFFF)) {
        if (errorMessage != nullptr)
            *errorMessage = extended ? QStringLiteral("扩展帧 ID 不能超过 0x1FFFFFFF")
                                     : QStringLiteral("标准帧 ID 不能超过 0x7FF");
        return false;
    }

    QByteArray data;
    if (!parseHexBytes(m_manualDataEdit->text(), &data, errorMessage))
        return false;

    frame->id = id;
    frame->extended = extended;
    frame->rtr = false;
    frame->dlc = static_cast<quint8>(data.size());
    frame->data = data;
    return true;
}

void MainWindow::setCommandButtonsEnabled(bool enabled)
{
    for (QPushButton *button : std::as_const(m_commandButtons))
        button->setEnabled(enabled);
}

void MainWindow::updateFaultList(quint16 faultWord)
{
    for (int i = 0; i < m_faultList->count(); ++i) {
        auto *item = m_faultList->item(i);
        const bool active = (faultWord >> i) & 0x1;
        const QString name = i < m_faultNames.size() ? m_faultNames.at(i) : item->text();
        item->setText(QStringLiteral("%1  [%2]").arg(name, active ? QStringLiteral("ON") : QStringLiteral("OFF")));
    }
}

QString MainWindow::onOffText(bool value) const
{
    return value ? QStringLiteral("ON") : QStringLiteral("OFF");
}

QString MainWindow::mvText(int mv) const
{
    return mv > 0 ? QStringLiteral("%1 mV").arg(mv) : QStringLiteral("-");
}

QString MainWindow::maText(int ma) const
{
    return QStringLiteral("%1 mA").arg(ma);
}

#ifndef WIDGET_H
#define WIDGET_H

#include "framparser.h"
#include "datastore.h"

#include <QWidget>
#include <QSerialPortInfo>
#include <QSerialPort>
#include <QString>
#include <QTimer>
#include <QPointer>

QT_BEGIN_NAMESPACE
namespace Ui {
class Widget;
}
QT_END_NAMESPACE

class QThread;
class ModbusMaster;
class CurveDialog;
class HistoryDialog;

class Widget : public QWidget
{
    Q_OBJECT

public:
    explicit Widget(QWidget *parent = nullptr);
    ~Widget() override;
public:


signals:
    // 主线程 → 子线程：必须走信号。
    // 直接调用 m_master->openPort() 只是普通函数调用，仍然在主线程执行。
    void requestOpen(const QString &portName, int baudRate,
                     int dataBits, int stopBits, int parity);
    void requestClose();
    void requestStartPolling();
    void requestStopPolling();
    void requestWrite(const QByteArray &data);

private slots:
    void on_openBt_clicked();
    void on_closeBt_clicked();
    void on_sendBt_clicked();
    void on_clearBt_clicked();
    void on_refreshBt_clicked();
    void on_pollBt_clicked();
    void flashed();

    // 子线程 → 主线程的回调（Qt 自动排队到主线程执行）
    void onPortOpened(const QString &portName);
    void onPortClosed();
    void onPortError(const QString &text);
    void onRawBytes(const QByteArray &chunk);
    void onReading(int reg0, int reg1);
    void onDeviceException(int code, const QString &text);
    void onStats(quint64 ok, quint64 exceptions, quint64 timeouts);
    void onPollingChanged(bool on);


    void on_curveBt_clicked();

    void on_historyBt_clicked();

private:
    Ui::Widget    *ui;

    QThread      *m_commThread = nullptr;
    ModbusMaster *m_master     = nullptr;

    // QSerialPort   *serial;


    quint64 m_rsBytes  = 0;         // 收到总字节
    quint64 m_rxchunks = 0;         // readyRead 被触发次数（看"碎片化"程度）
    quint64 m_rxFrames   = 0;         // 实际刷屏次数（W2 会换成真正的协议帧计数）
    quint64 m_txBytes  = 0;
    // quint64 m_txFrames  = 0;

    quint64 m_statOk = 0;
    quint64 m_statExc = 0;
    quint64 m_statTimeout = 0;

    QByteArray m_buffer;            // readyRead 攒下来的原始字节 显示缓冲（只在主线程用）
    QTimer        *m_flashTimer;   //显示界面50ms刷新一次
    QTimer    *m_heartbeat  = nullptr;
    qint64     m_lastBeat   = 0;
    qint64     m_maxGap     = 0;

    // QTimer *m_pollTimer = nullptr;
    bool    m_polling   = false;    // 只在"要不要继续发"这一个问题上用
    bool    m_portOpen = false;

    QPointer<CurveDialog> m_curveDlg;   // 窗口关掉后自动变 nullptr

    QTimer *m_chartTimer = nullptr;
    double  m_lastTemp   = 0.0;
    double  m_lastHumi   = 0.0;
    bool    m_hasSample  = false;

    DataStore m_store;

    QTimer *m_dbFlushTimer=nullptr;

    QPointer<HistoryDialog> m_historyDlg;

private:
    void updateSerial();            // 刷新串口列表
    void updateCounters();          // 刷新 statLabel
    void appendLog(const QString &text);
    void initConbos();              // 填下拉框（文本 + userData 枚举值）
    void setConnectedUi(bool on);   // 连接状态 → 控件可用性（W5 状态灯的雏形）

    // 纯函数、不碰 UI：将来写单元测试直接调这两个
    static QString toHexString(const QByteArray &data);
    static bool parseHex(const QString &text,QByteArray &out,QString &err);

    void sendPending();
    void stopPolling();
    void startPolling();


    //测试crc校验
    bool runCrcSelfTest();
    bool runModbusParseSelfTest();
    bool runFrameParserSelfTest();
};
#endif // WIDGET_H

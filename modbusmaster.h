#ifndef MODBUSMASTER_H
#define MODBUSMASTER_H

#include <QObject>
#include <QByteArray>
#include <QSerialPort>
#include "framparser.h"

class QTimer;

// Modbus RTU 主站。跑在独立线程里，负责串口、切帧、解析、轮询状态机。
// 它不认识任何界面控件，只通过信号把结果交给界面。
class ModbusMaster : public QObject
{
    Q_OBJECT

public:
    explicit ModbusMaster(QObject *parent = nullptr);
    ~ModbusMaster() override;

public slots:
    // 必须由本线程调用：在这里创建"线程亲和"的对象（串口、定时器）
    void init();

    void openPort(const QString &portName, int baudRate,
                  int dataBits, int stopBits, int parity);
    void closePort();
    void startPolling();
    void stopPolling();
    void writeRaw(const QByteArray &data);      // 手动发送

signals:
    void portOpened(const QString &portName);
    void portClosed();
    void portError(const QString &text);
    void logMessage(const QString &text);
    void rawBytes(const QByteArray &chunk);     // 原始字节，给界面显示
    void readingReady(int reg0, int reg1);      // 读到的寄存器；不足时传 -1
    void deviceException(int code, const QString &text);
    void statsChanged(quint64 ok, quint64 exceptions, quint64 timeouts);
    void pollingChanged(bool on);
    // void bytesSent(qint64 n);

private slots:
    void onReadyRead();
    void onSerialError(QSerialPort::SerialPortError e);
    void onPollTick();
    void onResponseTimeout();
    void onFrameTimeout();

private:
    void beginRound();
    void sendPending();
    void onFrameReceived(const QByteArray &frame);

    QSerialPort *m_serial   = nullptr;
    FramParser  m_parser;

    QTimer *m_pollTimer     = nullptr;
    QTimer *m_responseTimer = nullptr;
    QTimer *m_frameTimeout  = nullptr;

    enum class LinkState { Idle, Waiting };
    LinkState m_state = LinkState::Idle;

    bool       m_polling = false;
    int        m_attempt = 0;
    quint32    m_seq     = 0;
    QByteArray m_pendingReq;

    quint64 m_okCount        = 0;
    quint64 m_exceptionCount = 0;
    quint64 m_timeoutCount   = 0;
};

#endif // MODBUSMASTER_H
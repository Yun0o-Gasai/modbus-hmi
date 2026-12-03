#ifndef WIDGET_H
#define WIDGET_H

#include "framparser.h"

#include <QWidget>
#include <QSerialPortInfo>
#include <QSerialPort>
#include <QString>
#include <QTimer>

QT_BEGIN_NAMESPACE
namespace Ui {
class Widget;
}
QT_END_NAMESPACE

class Widget : public QWidget
{
    Q_OBJECT

public:
    explicit Widget(QWidget *parent = nullptr);
    ~Widget() override;
public:




private slots:
    void on_openBt_clicked();
    void on_closeBt_clicked();
    void on_sendBt_clicked();
    void on_clearBt_clicked();

    void readData();
    void flashed();

    void on_refreshBt_clicked();

    void onFrameReceived(const QByteArray &frame);   // 收到一整帧
    void onFrameTimeout();                           // 帧超时清残留

private:
    Ui::Widget    *ui;
    QSerialPort   *serial;
    QTimer        *m_flashTimer;    // 接收刷新节流

    quint64 m_rsBytes  = 0;         // 收到总字节
    quint64 m_rxchunks = 0;         // readyRead 被触发次数（看"碎片化"程度）
    quint64 m_frames   = 0;         // 实际刷屏次数（W2 会换成真正的协议帧计数）
    quint64 m_txBytes  = 0;
    quint64 m_txFrames  = 0;

    QByteArray m_buffer;            // readyRead 攒下来的原始字节

    FramParser m_parser;            // 协议路：切帧（与 m_buffer 显示路完全独立）
    QTimer     *m_frameTimeout = nullptr;

    bool runFrameParserSelfTest();





private:
    void updateSerial();            // 刷新串口列表
    void updateCounters();          // 刷新 statLabel

    void appendLog(const QString &text);
    void initConbos();              // 填下拉框（文本 + userData 枚举值）
    void setConnectedUi(bool on);   // 连接状态 → 控件可用性（W5 状态灯的雏形）

    // 纯函数、不碰 UI：将来写单元测试直接调这两个
    static QString toHexString(const QByteArray &data);
    static bool parseHex(const QString &text,QByteArray &out,QString &err);


    //测试crc校验
    bool runCrcSelfTest();
    bool runModbusParseSelfTest();
    //QByteArray buildReadHoldingFrame(quint8 slaveAddr, quint16 startAddr, quint16 regCount);
};
#endif // WIDGET_H

#include "modbusmaster.h"
#include "crc16.h"
#include "modbus.h"

#include <QTimer>
#include <QStringList>

namespace {

constexpr int kSlaveAddr      = 0x01;
constexpr int kStartAddr      = 0x0000;
constexpr int kRegCount       = 2;
constexpr int kMaxAttempts    = 3;
// constexpr int kPollIntervalMs = 1000;
constexpr int kRespTimeoutMs  = 300;
constexpr int kFrameTimeoutMs = 100;

constexpr int kPollIntervalMs = 100;   // 10Hz
// constexpr int kRespTimeoutMs  = 80;    // 300 → 80（超时×重试必须 < 周期）
// constexpr int kMaxAttempts    = 2;     // 3 → 2
constexpr bool kLogEveryFrame = true;   // 高频采集 false

// 把字节序列格式化成 "01 03 04 AA BB"，只用于日志
QString hex(const QByteArray &d)
{
    return QString::fromLatin1(d.toHex(' ').toUpper());
}

// 配置/协议层面的错误：重试一万次也是同样答案，属于"不可恢复"
bool isFatalException(quint8 code)
{
    return code == 0x01     // 非法功能码：设备不支持
           || code == 0x02     // 非法数据地址：点表配错
           || code == 0x03;    // 非法数据值：写值超范围
}

} // namespace

ModbusMaster::ModbusMaster(QObject *parent)
    : QObject(parent)
{
}

ModbusMaster::~ModbusMaster() = default;

// ============================================================
// init()：在子线程里创建串口和定时器
//
// 为什么不能写在构造函数里？
//   QObject 有"线程亲和性"——在哪个线程 new，它就属于哪个线程。
//   如果构造函数在主线程执行，m_serial 就属于主线程，moveToThread 搬不走它，
//   串口读写又会回到主线程，这次改造就白做了。
//   init() 由 QThread::started 触发，那时已经在子线程里了。
// ============================================================
void ModbusMaster::init()
{
    Q_ASSERT(!m_serial);

    m_serial = new QSerialPort(this);
    connect(m_serial, &QSerialPort::readyRead,
            this, &ModbusMaster::onReadyRead);
    connect(m_serial, &QSerialPort::errorOccurred,
            this, &ModbusMaster::onSerialError);

    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(kPollIntervalMs);
    connect(m_pollTimer, &QTimer::timeout,
            this, &ModbusMaster::onPollTick);

    m_responseTimer = new QTimer(this);
    m_responseTimer->setSingleShot(true);
    m_responseTimer->setInterval(kRespTimeoutMs);
    connect(m_responseTimer, &QTimer::timeout,
            this, &ModbusMaster::onResponseTimeout);

    m_frameTimeout = new QTimer(this);
    m_frameTimeout->setSingleShot(true);
    m_frameTimeout->setInterval(kFrameTimeoutMs);
    connect(m_frameTimeout, &QTimer::timeout,
            this, &ModbusMaster::onFrameTimeout);

    emit logMessage(QStringLiteral("通信线程已启动"));
}

// ============================================================
// 串口操作
// ============================================================
void ModbusMaster::openPort(const QString &portName, int baudRate,
                            int dataBits, int stopBits, int parity)
{
    if (!m_serial)
        return;

    if (m_serial->isOpen())
        closePort();

    m_serial->setPortName(portName);
    m_serial->setBaudRate(baudRate);
    m_serial->setDataBits(static_cast<QSerialPort::DataBits>(dataBits));
    m_serial->setStopBits(static_cast<QSerialPort::StopBits>(stopBits));
    m_serial->setParity(static_cast<QSerialPort::Parity>(parity));
    m_serial->setFlowControl(QSerialPort::NoFlowControl);

    if (!m_serial->open(QIODevice::ReadWrite)) {
        emit portError(m_serial->errorString());
        return;
    }

    emit portOpened(portName);
}

void ModbusMaster::closePort()
{
    if (!m_serial)
        return;

    stopPolling();

    if (m_serial->isOpen()) {
        m_serial->close();
        emit portClosed();
    }
}

void ModbusMaster::writeRaw(const QByteArray &data)
{
    if (!m_serial || !m_serial->isOpen() || data.isEmpty())
        return;

    m_serial->write(data);
}

void ModbusMaster::onSerialError(QSerialPort::SerialPortError e)
{
    if (e == QSerialPort::NoError)
        return;

    emit logMessage(QStringLiteral("串口错误[%1]：%2")
                        .arg(static_cast<int>(e))
                        .arg(m_serial->errorString()));

    // 只有 ResourceError 才代表真掉线（USB 被拔）
    if (e == QSerialPort::ResourceError) {
        stopPolling();
        m_serial->close();
        emit portClosed();
    }
}

// ============================================================
// 收数据：字节流 → 完整帧
// ============================================================
void ModbusMaster::onReadyRead()
{
    const QByteArray chunk = m_serial->readAll();
    if (chunk.isEmpty())
        return;

    emit rawBytes(chunk);                    // 给界面显示

    const QVector<QByteArray> frames = m_parser.feed(chunk);
    for (const QByteArray &f : frames)
        onFrameReceived(f);

    // 有残留就启动帧超时，凑不出帧就丢掉
    if (m_parser.pendingBytes() > 0)
        m_frameTimeout->start();
    else
        m_frameTimeout->stop();
}

void ModbusMaster::onFrameTimeout()
{
    if (m_parser.pendingBytes() == 0)
        return;

    emit logMessage(QStringLiteral("帧超时：丢弃 %1 字节残留 [%2]")
                        .arg(m_parser.pendingBytes())
                        .arg(hex(m_parser.pendingData())));

    m_parser.reset();
}

// ============================================================
// 处理一整帧
// ============================================================
void ModbusMaster::onFrameReceived(const QByteArray &frame)
{
    // ---- 第一关：是发给这台设备的吗 ----
    const quint8 addr = static_cast<quint8>(frame.at(0));
    if (addr != kSlaveAddr) {
        emit logMessage(QStringLiteral("收到 %1 号设备的帧，忽略：%2")
                            .arg(addr).arg(hex(frame)));
        return;
    }

    // ---- 第二关：结构解析 ----
    const ModbusResult r = parseHoldingResponse(frame, static_cast<quint8>(kSlaveAddr));

    // CRC 已由解析器保证，但字节数等结构可能不符
    if (!r.ok && r.exceptionCode == 0) {
        emit logMessage(QStringLiteral("丢弃结构非法的帧：%1").arg(r.error));
        return;
    }

    // ---- 到这里：这是一次有效应答 ----
    if (!m_polling || m_state != LinkState::Waiting) {
        emit logMessage(QStringLiteral("收到应答但无待处理请求，忽略：%1").arg(hex(frame)));
        return;
    }

    m_responseTimer->stop();          // 结束等待
    m_state = LinkState::Idle;

    if (r.ok) {
        ++m_okCount;

        QStringList vals;
        for (quint16 v : r.values)
            vals << QString::number(v);
    if (kLogEveryFrame)
        emit logMessage(QStringLiteral("#%1 成功 [%2] → 值 {%3}")
                            .arg(m_seq)
                            .arg(hex(frame))
                            .arg(vals.join(QStringLiteral(", "))));

        const int reg0 = r.values.size() > 0 ? static_cast<int>(r.values.at(0)) : -1;
        const int reg1 = r.values.size() > 1 ? static_cast<int>(r.values.at(1)) : -1;
        emit readingReady(reg0, reg1);
    } else {
        ++m_exceptionCount;
        emit deviceException(r.exceptionCode, r.error);

        if (isFatalException(r.exceptionCode)) {
            // 不可恢复：问题在配置里，继续轮询只会刷日志、占总线
            emit logMessage(QStringLiteral("异常码 0x%1 属于配置错误，重试无意义，停止轮询")
                                .arg(QString::number(r.exceptionCode, 16).toUpper()
                                         .rightJustified(2, QLatin1Char('0'))));
            stopPolling();
            // stopPolling() 内部会 emit logMessage 和 statsChanged
        }
        // 0x04 / 0x06 等可恢复的：只记一笔，下一轮照常
    }

    emit statsChanged(m_okCount, m_exceptionCount, m_timeoutCount);
}

// ============================================================
// 轮询状态机
// ============================================================
void ModbusMaster::startPolling()
{
    if (!m_serial || !m_serial->isOpen()) {
        emit logMessage(QStringLiteral("无法开始轮询：串口未打开"));
        return;
    }
    if (m_polling)
        return;

    m_polling = true;
    m_okCount = 0;
    m_exceptionCount = 0;
    m_timeoutCount = 0;
    m_seq = 0;

    emit statsChanged(0, 0, 0);
    emit logMessage(QStringLiteral("开始轮询"));

    onPollTick();               // 立刻发第一帧
    m_pollTimer->start();

    emit pollingChanged(true);
}

void ModbusMaster::stopPolling()
{
    if (!m_polling)
        return;

    m_polling = false;
    m_pollTimer->stop();
    m_responseTimer->stop();    // 别让"在飞的超时"继续
    m_state = LinkState::Idle;

    m_parser.reset();
    if (m_serial)
        m_serial->clear(QSerialPort::AllDirections);

    emit logMessage(QStringLiteral("已停止轮询：成功 %1，异常 %2，超时 %3")
                        .arg(m_okCount).arg(m_exceptionCount).arg(m_timeoutCount));
    emit statsChanged(m_okCount, m_exceptionCount, m_timeoutCount);

    emit pollingChanged(false);
}

void ModbusMaster::onPollTick()
{
    if (!m_polling || !m_serial || !m_serial->isOpen())
        return;

    if (m_state == LinkState::Waiting) {
        emit logMessage(QStringLiteral("#%1 上一轮还在等，本次跳过").arg(m_seq));
        return;
    }

    beginRound();
}

void ModbusMaster::beginRound()
{
    ++m_seq;
    m_attempt = 0;

    m_pendingReq = buildReadHoldingFrame(static_cast<quint8>(kSlaveAddr),
                                         static_cast<quint16>(kStartAddr),
                                         static_cast<quint16>(kRegCount));

    sendPending();
}

void ModbusMaster::sendPending()
{
    if (!m_polling || !m_serial || !m_serial->isOpen())
        return;
    if (m_state == LinkState::Waiting)
        return;

    ++m_attempt;

    // 发送前清掉接收侧：防止上一轮的迟到响应撞进新的等待窗口
    m_parser.reset();
    m_serial->clear(QSerialPort::AllDirections);
    m_serial->write(m_pendingReq);

    m_state = LinkState::Waiting;
    m_responseTimer->start();

    if (kLogEveryFrame)
    emit logMessage(QStringLiteral("#%1 尝试 %2/%3 发送 %4")
                        .arg(m_seq)
                        .arg(m_attempt).arg(kMaxAttempts)
                        .arg(hex(m_pendingReq)));
}

void ModbusMaster::onResponseTimeout()
{
    if (!m_polling || m_state != LinkState::Waiting)
        return;

    m_state = LinkState::Idle;

    if (m_attempt < kMaxAttempts) {
        emit logMessage(QStringLiteral("#%1 第 %2 次超时，重发")
                            .arg(m_seq).arg(m_attempt));
        sendPending();
    } else {
        ++m_timeoutCount;
        emit logMessage(QStringLiteral("#%1 连续 %2 次无响应，本轮放弃")
                            .arg(m_seq).arg(kMaxAttempts));
        emit statsChanged(m_okCount, m_exceptionCount, m_timeoutCount);
    }
}
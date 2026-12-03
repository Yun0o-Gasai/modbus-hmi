#include "widget.h"
#include "ui_widget.h"


#include "crc16.h"
#include "modbus.h"
#include <QDebug>

#include <QComboBox>
#include <QTime>
#include <QTextCursor>

namespace {

constexpr int kMaxRxBlocks     = 5000;   // 接收区最多保留多少行
constexpr int kMaxLogBlocks    = 2000;   // 日志区最多保留多少行
constexpr int kFlushIntervalMs = 50;     // readyRead 合并刷新的间隔
constexpr int kMaxDisplayBytes = 8192;   // 单批超过这个字节数只显示前面一段

// 从 QComboBox 的 userData 取枚举值。搭配 addItem(text, value) 使用：
// 显示文本随便改，取值永远正确，不会因为 .ui 里改了个字就静默走错分支。
template <typename E>
E comboEnum(const QComboBox *cb)
{
    return static_cast<E>(cb->currentData().toInt());
}


// 单个十六进制字符 → 0..15，非法返回 -1。
// 自己写而不是用 std::isxdigit：后者要求参数能放进 unsigned char，
// 中文/全角字符会越界，属于未定义行为。
int hexValue(QChar c)
{
    const ushort u = c.unicode();
    if (u >= '0' && u <= '9') return u - '0';
    if (u >= 'a' && u <= 'f') return u - 'a' + 10;
    if (u >= 'A' && u <= 'F') return u - 'A' + 10;
    return -1;
}

// 统一「往文本框追加一行」的语义：
//   1) 先 moveCursor(End)：清掉用户的选区，否则插入会替换掉选中的内容；
//   2) QPlainTextEdit::moveCursor 内部会 ensureCursorVisible，视图自动跟到底；
//   3) 换行显式补上，避免所有记录挤成一行。
void appendLine(QPlainTextEdit *edit, const QString &line)
{
    edit->moveCursor(QTextCursor::End);
    edit->insertPlainText(line + QLatin1Char('\n'));
}

} // namespace



Widget::Widget(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::Widget)
{
    ui->setupUi(this);

    initConbos();

    serial       = new QSerialPort(this);
    m_flashTimer = new QTimer(this);
    m_flashTimer->setSingleShot(true);
    m_flashTimer->setInterval(kFlushIntervalMs);

    ui->recvEdit->setMaximumBlockCount(kMaxRxBlocks);
    ui->recvEdit->setUndoRedoEnabled(false);
    ui->logEdit->setMaximumBlockCount(kMaxLogBlocks);
    ui->logEdit->setUndoRedoEnabled(false);

    m_frameTimeout = new QTimer(this);
    m_frameTimeout->setSingleShot(true);
    m_frameTimeout->setInterval(100);      // 100ms 没新字节 → 判定帧不完整
    connect(m_frameTimeout, &QTimer::timeout, this, &Widget::onFrameTimeout);

    updateSerial();
    updateCounters();

    //runCrcSelfTest();
    //runModbusParseSelfTest();
    runFrameParserSelfTest();

    connect(m_flashTimer,&QTimer::timeout,this,&Widget::flashed);
    connect(serial,&QSerialPort::readyRead,this,&Widget::readData);
    qDebug() << "connect result:" <<connect(serial,&QSerialPort::readyRead,this,&Widget::readData);
    connect(serial,&QSerialPort::errorOccurred,this,[this](QSerialPort::SerialPortError e){
        if(e==QSerialPort::NoError){
            return;
        }
        ui->recvEdit->insertPlainText(QStringLiteral("串口异常:%1").arg(serial->errorString()));
        if(e==QSerialPort::ResourceError){
            serial->close();
            setConnectedUi(false);
            ui->recvEdit->insertPlainText(QStringLiteral("设备已断开，等待从新打开"));
        }

    });
    setConnectedUi(false);
}

Widget::~Widget()
{
    delete ui;
}






/*
 * 给每个Cb设置第二个参数，userData（真实枚举值），
 * 这样 on_openBt_clicked 里再也不用与文本这种字符串比较。
 */
void Widget::initConbos()
{
    struct Item {const char *text;int value;};
    const Item bauds[]={
        {"9600",   QSerialPort::Baud9600},   {"19200",  QSerialPort::Baud19200},
        {"38400",  QSerialPort::Baud38400},  {"57600",  QSerialPort::Baud57600},
        {"115200", QSerialPort::Baud115200},
    };
    for(const auto &b:bauds){
        ui->baundrateCb->addItem(QString::fromLatin1(b.text),b.value);
    }
    const Item bits[] = {{"5", QSerialPort::Data5}, {"6", QSerialPort::Data6},
     {"7", QSerialPort::Data7}, {"8", QSerialPort::Data8}};
    for (const auto &b : bits)
        ui->dataCb->addItem(QString::fromLatin1(b.text), b.value);
    const Item stops[] = {{"1", QSerialPort::OneStop},
      {"1.5", QSerialPort::OneAndHalfStop},
      {"2", QSerialPort::TwoStop}};
    for (const auto &s : stops)
        ui->stopCb->addItem(QString::fromLatin1(s.text), s.value);

    const Item parities[] = {{"none", QSerialPort::NoParity},
        {"odd",  QSerialPort::OddParity},
        {"even", QSerialPort::EvenParity}};
    for (const auto &p : parities)
        ui->checkCb->addItem(QString::fromLatin1(p.text), p.value);
}

/*
 * 进行操作时，改变按钮状态，lable颜色，
 */
void Widget::setConnectedUi(bool on)
{
    ui->openBt->setEnabled(!on);

    ui->closeBt->setEnabled(on);

    ui->seialCb->setEnabled(!on);
    ui->baundrateCb->setEnabled(!on);
    ui->dataCb->setEnabled(!on);
    ui->stopCb->setEnabled(!on);
    ui->checkCb->setEnabled(!on);

    ui->sendBt->setEnabled(on);

    // 状态灯的位置：W5 把这里换成彩色圆点（未连接/在线/故障）
    ui->statLable->setStyleSheet(on ? QStringLiteral("color:#1a7f37")
                                    : QStringLiteral("color:#888"));
}


/*
 *在lable显示收发状况
 */
void Widget::updateCounters()
{
    ui->statLable->setText(
        QStringLiteral("RX %1 B / %2 批 / %3 次刷新   |   TX %4 B / %5 帧")
            .arg(m_rsBytes).arg(m_rxchunks).arg(m_frames)
            .arg(m_txBytes).arg(m_txFrames));
}

/*
 * 日志显示进行了什么操作
 */
void Widget::appendLog(const QString &text)
{
    // ui->logEdit->insertPlainText(text);
    const QString ts = QTime::currentTime().toString(QStringLiteral("MM-dd HH:mm:ss"));
    appendLine(ui->logEdit, QStringLiteral("[%1] %2").arg(ts, text));
}

/*
 * seialeCb的显示
 */
void Widget::updateSerial()
{
    const QString keep = ui->seialCb->currentText();

    ui->seialCb->clear();
    const auto infos = QSerialPortInfo::availablePorts();
    for (const QSerialPortInfo &info : infos) {
        // userData 放描述，方便区分插了两个 CH340 的情况（设备管理器里都叫 COM3/COM4）
        const QString desc = info.description().isEmpty()
                                 ? info.portName()
                                 : info.portName() + QStringLiteral(" - ") + info.description();
        ui->seialCb->addItem(info.portName(), desc);
        ui->seialCb->setItemData(ui->seialCb->count() - 1, desc, Qt::ToolTipRole);
    }

    if (ui->seialCb->count() == 0) {
        appendLog(QStringLiteral("未检测到串口，检查 USB 转串口驱动或点\"刷新\""));
        return;
    }

    // 刷新后尽量保留用户原来的选择，不要跳回第一项
    const int idx = ui->seialCb->findText(keep);
    if (idx >= 0)
        ui->seialCb->setCurrentIndex(idx);

    appendLog(QStringLiteral("发现 %1 个串口").arg(infos.size()));
}

/*
 * 串口发数据的速度可能非常快（比如 115200 波特率下，一秒钟几千上万字节），
 * 如果每次 readyRead 触发都去操作 UI，界面直接卡死，
 * 把当前底层串口缓冲区里的数据一次性全部读出来，存入 chunk，交由flash处理显示部分
 * 记录接收的总字节数（m_rsBytes）和接收的块数（m_rxchunks）。
 */
void Widget::readData()
{
   // qDebug() << "===== 进入接收函数 =====";
    const QByteArray chunk = serial->readAll();
    if(chunk.isEmpty()){
        return;
    }
    m_rsBytes+=chunk.size();
    m_rxchunks++;
    m_buffer.append(chunk);
    if(!m_flashTimer->isActive()){
        m_flashTimer->start();
    }
    updateCounters();
    // —— 路 B：协议层。与上面的显示缓冲完全独立 ——
    const QVector<QByteArray> frames = m_parser.feed(chunk);
    for (const QByteArray &f : frames)
        onFrameReceived(f);

    if (m_parser.pendingBytes() > 0)
        m_frameTimeout->start();   // 有残留就（重）启帧超时计时
    else
        m_frameTimeout->stop();
}

/*
 * 按照选项设置，打开串口
 */
void Widget::on_openBt_clicked()
{
    if (ui->seialCb->count() == 0) {
        appendLog(QStringLiteral("没有可选串口"));
        return;
    }
    //serial->isOpen();

    serial->setPortName(ui->seialCb->currentText());
    serial->setBaudRate(comboEnum<QSerialPort::BaudRate>(ui->baundrateCb));
    serial->setDataBits(comboEnum<QSerialPort::DataBits>(ui->dataCb));
    serial->setStopBits(comboEnum<QSerialPort::StopBits>(ui->stopCb));
    serial->setParity  (comboEnum<QSerialPort::Parity>  (ui->checkCb));
    serial->setFlowControl(QSerialPort::NoFlowControl);
    // 参数必须在 open() 之前设好；open 之后再改波特率对本连接无效
    if (!serial->open(QIODevice::ReadWrite)) {
        appendLog(QStringLiteral("打开 %1 失败：%2")
                      .arg(serial->portName(), serial->errorString()));
        return;   // 失败只写日志，不弹模态框（每次打开都弹窗，调试时会崩溃）
    }
    setConnectedUi(true);
    appendLog(QStringLiteral("已打开 %1：%2 %3%4 stop%5")
                  .arg(serial->portName())
                  .arg(ui->baundrateCb->currentText())
                  .arg(ui->dataCb->currentText())
                  .arg(ui->checkCb->currentText().left(1))   // N / O / E
                  .arg(ui->stopCb->currentText()));
}


/*
 * 关闭串口
 */
void Widget::on_closeBt_clicked()
{
    if(serial->isOpen()){
        ui->recvEdit->insertPlainText("设备已关闭\n");
        serial->close();
    }
    setConnectedUi(false);
}

/*
 * 发送消息，记录发送字节数，帧数
 */
void Widget::on_sendBt_clicked()
{
    if(!serial->isOpen()){
        // QMessageBox::warning(this,"错误","串口未打开");
        appendLog(QStringLiteral("发送失败：串口未打开"));
        return;
    }
    const QString raw = ui->sendEdit->text();
    if (raw.isEmpty()) {
        appendLog(QStringLiteral("发送内容为空"));
        return;
    }
    QByteArray payload;
    if (ui->hexSendCk->isChecked()) {
        QString err;
        if (!parseHex(raw, payload, err)) {
            appendLog(QStringLiteral("HEX 解析失败：%1").arg(err));
            return;      // 解析失败一个字节都不发，绝不发半截数据
        }
    } else {
        payload = raw.toUtf8();
        // 文本模式提醒：QPlainTextEdit 敲的换行是 '\n'，多数工业协议要 "\r\n"。
        // W2 做 Modbus 时全是 HEX 发送，这里不用纠结，留个注释备查。
    }

    const qint64 written = serial->write(payload);   // 返回实际进入发送缓冲的字节数
    if (written < 0) {
        appendLog(QStringLiteral("写入失败：%1").arg(serial->errorString()));
        return;
    }
    if (written != payload.size())
        appendLog(QStringLiteral("只写入了 %1/%2 字节（发送缓冲满？）").arg(written).arg(payload.size()));

    m_txBytes  += static_cast<quint64>(written);
    m_txFrames += 1;
    updateCounters();

    appendLog(QStringLiteral("TX %1 B | %2").arg(written).arg(toHexString(payload)));
}

/*
 * 定时器到时，处理存入buff的信息
 */
void Widget::flashed()
{
    if(m_buffer.isEmpty()){
        return;
    }
    QByteArray data;
    data.swap(m_buffer);
    m_frames++;
    ui->recvEdit->moveCursor(QTextCursor::End);
    ui->recvEdit->insertPlainText(toHexString(data) + QLatin1Char('\n'));
}

// 收到一整帧：交给协议层解析
void Widget::onFrameReceived(const QByteArray &frame)
{
    const ModbusResult r = parseHoldingResponse(frame, 0x01);   // 0x01 = 目标从站地址

    if (r.ok) {
        QStringList vals;
        for (quint16 v : r.values)
            vals << QString::number(v);
        appendLog(QStringLiteral("RX 帧 %1 → 值 {%2}")
                      .arg(toHexString(frame).trimmed(), vals.join(QStringLiteral(", "))));
    } else {
        appendLog(QStringLiteral("RX 帧 %1 → 拒绝：%2")
                      .arg(toHexString(frame).trimmed(), r.error));
    }
}

// 缓冲里有残帧，且长时间没有新字节 → 这帧不会来了，清掉
void Widget::onFrameTimeout()
{
    if (m_parser.pendingBytes() == 0)
        return;
    appendLog(QStringLiteral("帧超时：丢弃 %1 字节残留 [%2]")
                  .arg(m_parser.pendingBytes())
                  .arg(toHexString(m_parser.pendingData()).trimmed()));
    m_parser.reset();
}

/*
 * 清空收发栏
 */
void Widget::on_clearBt_clicked()
{
    ui->recvEdit->clear();
    ui->sendEdit->clear();
}

/*
 * 刷新串口
 */
void Widget::on_refreshBt_clicked()
{
    updateSerial();
}

//---------------------------------------------------纯函数------------------

/*
 *
 * 将数据格式化显示
 */
QString Widget::toHexString(const QByteArray &data)
{
    static const char kHex[]="0123456789ABCDEF";
    QString s;
    s.reserve(data.size()*3);
    for(int i=0;i<data.size();i++){
        // 必须转 quint8！char 在 MSVC 下是有符号的，0x80 以上右移会补 1，
        // 算出来的索引直接越界
        const quint8 b=static_cast<quint8>(data.at(i));
        s.append(QLatin1Char(kHex[b>>4]));
        s.append(QLatin1Char(kHex[b&0x0F]));
        s.append(QLatin1Char(' '));
    }
    return s;
}


/*
 *发送数据
 *
 *传入输入框文本，过滤分隔符‘0x’前缀，收集0-15的半字节，
 *报错指出"第几个字符错了"，
 *过滤后无内容可发或有效字符为奇数，在err中填写提醒，
 *最后，两两合并成字节。
 */
bool Widget::parseHex(const QString &text, QByteArray &out, QString &err)
{

    out.clear();
    err.clear();

    // 第一遍：过滤分隔符、'0x' 前缀，收集 0..15 的半字节
    QByteArray nibbles;
    nibbles.reserve(text.size());

    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);

        if (c.isSpace() || c == QLatin1Char(','))
            continue;// 空格 / 换行 / 制表 /               逗号都当分隔符

        if (c == QLatin1Char('0') && i + 1 < text.size()
            && (text.at(i + 1) == QLatin1Char('x') || text.at(i + 1) == QLatin1Char('X'))) {
            ++i;                               // 跳过 'x'，兼容 "0x01 0x03"
            continue;
        }

        const int v = hexValue(c);
        if (v < 0) {
            // 报错必须指出"第几个字符错了"，只说"格式错误"用户根本没法改
            err = QStringLiteral("第 %1 个字符 '%2' 不是十六进制").arg(i + 1).arg(c);
            return false;
        }
        nibbles.append(static_cast<char>(v));
    }

    if (nibbles.isEmpty()) {
        err = QStringLiteral("没有可发送的十六进制内容");
        return false;
    }
    if (nibbles.size() % 2 != 0) {
        err = QStringLiteral("有效字符数 %1 为奇数，十六进制必须两两成对").arg(nibbles.size());
        return false;
    }

    // 第二遍：两两合并成字节
    out.reserve(nibbles.size() / 2);
    for (qsizetype i = 0; i < nibbles.size(); i += 2) {
        const int hi = static_cast<quint8>(nibbles.at(i));
        const int lo = static_cast<quint8>(nibbles.at(i + 1));
        out.append(static_cast<char>((hi << 4) | lo));
    }
    return true;

}
//----------------------------------------------------------------测试----------------------------
// 用已知正确的测试向量验证 CRC 实现。返回 true = 全部通过。
// 这是"自检开关"的雏形（计划书 W6 要的东西），以后每次改动协议层都先跑它。
bool Widget::runCrcSelfTest()
{
    struct Case { QByteArray frame; quint16 expect; const char *name; };
    const Case cases[] = {
                           {QByteArray::fromHex("010300000001"), 0x0A84, "01 03 00 00 00 01"},
                           {QByteArray::fromHex("010300000002"), 0x0BC4, "01 03 00 00 00 02"},
                           {QByteArray::fromHex("010600010003"), 0x0B98, "01 06 00 01 00 03"},
                           {QByteArray::fromHex("00"),           0x40BF, "00"},
                           {QByteArray::fromHex("FF"),           0x00FF, "FF"},
                           };

    auto hex4 = [](quint16 v) {
        return QStringLiteral("0x%1")
        .arg(QString::number(v, 16).toUpper().rightJustified(4, QLatin1Char('0')));
    };//16进制，位数不够高位补零

    bool allOk = true;
    for (const Case &c : cases) {
        const quint16 got = crc16Modbus(
            reinterpret_cast<const quint8 *>(c.frame.constData()),
            static_cast<int>(c.frame.size()));

        if (got == c.expect) {
            qDebug().noquote() << "[CRC] 通过" << c.name << "->" << hex4(got);
        } else {
            allOk = false;
            qDebug().noquote() << "[CRC] 失败" << c.name
                               << "期望" << hex4(c.expect) << "实际" << hex4(got);
        }
    }

    // 组帧也要一起验：01 03 00 00 00 01 的完整帧必须是 01 03 00 00 00 01 84 0A
    const QByteArray frame = buildReadHoldingFrame(0x01, 0x0000, 1);
    const QByteArray expectFrame = QByteArray::fromHex("010300000001840A");
    if (frame == expectFrame) {
        qDebug().noquote() << "[CRC] 组帧通过 ->" << frame.toHex(' ').toUpper();
    } else {
        allOk = false;
        qDebug().noquote() << "[CRC] 组帧失败 期望" << expectFrame.toHex(' ').toUpper()
                           << "实际" << frame.toHex(' ').toUpper();
    }

    return allOk;
}

// 组一个"读保持寄存器(03)"请求帧
// QByteArray Widget::buildReadHoldingFrame(quint8 slaveAddr, quint16 startAddr, quint16 regCount)
// {
//     QByteArray f;
//     f.reserve(8);

//     f.append(static_cast<char>(slaveAddr));   // 从站地址
//     f.append(static_cast<char>(0x03));        // 功能码：读保持寄存器

//     // 协议里的数据字段一律"大端"：高字节在前
//     f.append(static_cast<char>((startAddr >> 8) & 0xFF));
//     f.append(static_cast<char>(startAddr & 0xFF));
//     f.append(static_cast<char>((regCount >> 8) & 0xFF));
//     f.append(static_cast<char>(regCount & 0xFF));

//     const quint16 crc = crc16Modbus(
//         reinterpret_cast<const quint8 *>(f.constData()), static_cast<int>(f.size()));


//     // 小端
//     f.append(static_cast<char>(crc & 0xFF));          // 低字节
//     f.append(static_cast<char>((crc >> 8) & 0xFF));   // 高字节

//     return f;
// }

bool Widget::runModbusParseSelfTest()
{
    // "通过"的意思不是"这帧是好帧"，而是"解析器的行为符合预期"：
    // 好帧 → 接受并取对数值；坏帧 → 被正确拦下。坏帧被接受才是真正的失败。
    struct Case { const char *hex; bool expectOk; const char *desc; };
    const Case cases[] = {
                           {"010304000A0064DBDA", true,  "正常响应 2 个寄存器 {10, 100}"},
                           {"01030200FA3807",     true,  "正常响应 1 个寄存器 {250}"},
                           {"018302C0F1",         false, "异常响应：非法数据地址(0x02)"},
                           {"01830180F0",         false, "异常响应：非法功能码(0x01)"},
                           {"010306000A0064A21A", false, "字节数撒谎：说 6 实际 4"},
                           {"010304000B0064DBDA", false, "数据被篡改 1 个 bit，CRC 应失败"},
                           };

    bool allOk = true;

    for (const Case &c : cases) {
        const QByteArray frame = QByteArray::fromHex(QByteArray(c.hex));
        const ModbusResult r = parseHoldingResponse(frame, 0x01);

        if (r.ok == c.expectOk) {
            QString extra;
            if (r.ok) {
                QStringList vals;
                for (quint16 v : r.values)
                    vals << QString::number(v);
                extra = QStringLiteral("   值 = {%1}").arg(vals.join(QStringLiteral(", ")));
            } else if (r.exceptionCode != 0) {
                extra = QStringLiteral("   异常码 = 0x%1")
                            .arg(QString::number(r.exceptionCode, 16).toUpper().rightJustified(2, QLatin1Char('0')));
            } else {
                extra = QStringLiteral("   已拦下: %1").arg(r.error);
            }
            qDebug().noquote() << "[MODBUS] 通过" << c.desc << extra;
        } else {
            allOk = false;
            qDebug().noquote() << "[MODBUS] 失败" << c.desc
                               << "期望 ok =" << c.expectOk << "实际 ok =" << r.ok
                               << "原因:" << r.error;
        }
    }

    // 额外核对数值：CRC 过了不代表数值拼对了（大端/小端拼错是最隐蔽的 bug，
    // 校验和长度全都对，只有数值是错的，靠肉眼根本看不出来）
    const ModbusResult r1 = parseHoldingResponse(QByteArray::fromHex("010304000A0064DBDA"), 0x01);
    if (r1.values.size() != 2 || r1.values.at(0) != 10 || r1.values.at(1) != 100) {
        allOk = false;
        qDebug().noquote() << "[MODBUS] 失败 数值拼接错误，期望 {10, 100}";
    }

    return allOk;
}


// 四项自检：证明半包/粘包/垃圾字节都能正确处理
bool Widget::runFrameParserSelfTest()
{
    const QByteArray f1 = QByteArray::fromHex("010304000A0064DBDA");  // 正常响应
    const QByteArray f2 = QByteArray::fromHex("018302C0F1");          // 异常响应
    bool allOk = true;

    // 1) 逐字节喂：最恶劣的半包
    {
        FramParser p;
        QVector<QByteArray> got;
        for (char c : f1)
            got += p.feed(QByteArray(1, c));
        const bool pass = (got.size() == 1 && got.at(0) == f1 && p.pendingBytes() == 0);
        qDebug().noquote() << "[PARSER] 逐字节喂 1 帧:" << (pass ? "通过" : "失败");
        allOk = allOk && pass;
    }
    // 2) 粘包：两帧一起给
    {
        FramParser p;
        const auto got = p.feed(f1 + f2);
        const bool pass = (got.size() == 2 && got.at(0) == f1 && got.at(1) == f2);
        qDebug().noquote() << "[PARSER] 粘包 2 帧:" << (pass ? "通过" : "失败");
        allOk = allOk && pass;
    }
    // 3) 前面有垃圾字节，要能自己找到帧头
    {
        FramParser p;
        const auto got = p.feed(QByteArray::fromHex("FF00AA") + f1);
        const bool pass = (got.size() == 1 && got.at(0) == f1);
        qDebug().noquote() << "[PARSER] 垃圾前缀后找帧:" << (pass ? "通过" : "失败");
        allOk = allOk && pass;
    }
    // 4) 只给半个帧：不许吐帧，残留字节要留着
    {
        FramParser p;
        const auto got = p.feed(f1.left(5));
        const bool pass = (got.isEmpty() && p.pendingBytes() == 5);
        qDebug().noquote() << "[PARSER] 半包不吐帧:" << (pass ? "通过" : "失败")
                           << " 残留 =" << p.pendingBytes();
        allOk = allOk && pass;
    }
    return allOk;
}
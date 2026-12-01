#include "widget.h"
#include "ui_widget.h"

template <typename E>
static E currentEnum(const QComboBox *cb)
{
    return static_cast<E>(cb->currentData().toInt());
}

Widget::Widget(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::Widget)
{
    ui->setupUi(this);
    ui->recvEdit->setMaximumBlockCount(5000);
    ui->recvEdit->setUndoRedoEnabled(false);
    updateSerial();
    updateCounters();
    serial = new QSerialPort(this);
    m_flashTimer = new QTimer(this);
    connect(m_flashTimer,&QTimer::timeout,this,&Widget::flashed);
    connect(serial,&QSerialPort::readyRead,this,&Widget::readData);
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

QString Widget::toHexString(const QByteArray &data)
{
    static const char kHex[]="0123456789ABCDEF";
    QString s;
    s.reserve(data.size()*3);
    for(int i=0;i<data.size();i++){
        const quint8 b=static_cast<quint8>(data.at(i));
        s.append(QLatin1Char(kHex[b>>4]));
        s.append(QLatin1Char(kHex[b&0x0F]));
        s.append(QLatin1Char(' '));
    }
    return s;

}

bool Widget::parseHex(const QString &text, QByteArray &out, QString &err)
{
    out.clear();
    static const QRegularExpression junk(QStringLiteral("[\\s,]"));
    QString t = text;
    t.remove(junk);
    t.remove(QStringLiteral("0x"),Qt::CaseInsensitive);
    if(t.isEmpty()){
        err = QStringLiteral("内容为空"); return false;
    }
    if(t.size()%2!=0){
        err = QStringLiteral("字符数为奇数，无法两两配对"); return false;
    }
    for(int i=0;i<t.size();i+=2){
        bool ok=false;
        const int v = t.mid(i,2).toInt(&ok,16);
        if(!ok){
            err = QStringLiteral("非法十六进制：%1").arg(t.mid(i, 2)); return false;
        }
        out.append(static_cast<char>(v));
    }
    return true;
}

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

void Widget::setConnectedUi(bool on)
{
    ui->openBt->setEnabled(!on);

    ui->closeDb->setEnabled(on);

    ui->seialCb->setEnabled(!on);
    ui->baundrateCb->setEnabled(!on);
    ui->dataCb->setEnabled(!on);
    ui->stopCb->setEnabled(!on);
    ui->checkCb->setEnabled(!on);

    ui->sendBt->setEnabled(on);
}

void Widget::updateCounters()
{
    ui->statLable->setText(
        QStringLiteral("RX: %1 字节 / %2 次    TX: %3 字节")
            .arg(m_rsBytes)     // %1 填入接收总字节数
            .arg(m_rxchunks)    // %2 填入接收总包数
            .arg(m_txBytes)     // %3 填入发送总字节数
        );
}

void Widget::updateSerial()
{
    ui->seialCb->clear();
    const auto infos = QSerialPortInfo::availablePorts();
    for(const QSerialPortInfo& info:infos){
        ui->seialCb->addItem(info.portName());
    }
}

void Widget::readData()
{
    const QByteArray chunk = serial->readAll();
    if(chunk.isEmpty()){
        return;
    }
    m_rsBytes+=chunk.size();
    m_rxchunks++;
    m_buffer.append(chunk);
    updateCounters();
    if(!m_flashTimer->isActive()){
        m_flashTimer->start(50);
    }
}

void Widget::on_openBt_clicked()
{
    serial->setPortName(ui->seialCb->currentText());

    // serial->setBaudRate(ui->baundrateCb->currentText().toInt());

    // int dataBits = ui->dataCb->currentText().toInt();
    // if (dataBits == 5) serial->setDataBits(QSerialPort::Data5);
    // else if (dataBits == 6) serial->setDataBits(QSerialPort::Data6);
    // else if (dataBits == 7) serial->setDataBits(QSerialPort::Data7);
    // else serial->setDataBits(QSerialPort::Data8); // 默认 8

    // QString stopBits = ui->stopCb->currentText();
    // if (stopBits == "1") serial->setStopBits(QSerialPort::OneStop);
    // else if (stopBits == "1.5") serial->setStopBits(QSerialPort::OneAndHalfStop);
    // else if (stopBits == "2") serial->setStopBits(QSerialPort::TwoStop);

    // QString checkBits = ui->checkCb->currentText();
    // if (checkBits == "none" ) serial->setParity(QSerialPort::NoParity);
    // else if (checkBits == "odd" ) serial->setParity(QSerialPort::OddParity);
    // else if (checkBits == "even" ) serial->setParity(QSerialPort::EvenParity);

    // 优雅地读取并设置 波特率、数据位、停止位、校验位
    serial->setBaudRate(currentEnum<QSerialPort::BaudRate>(ui->baundrateCb));
    serial->setDataBits(currentEnum<QSerialPort::DataBits>(ui->dataCb));
    serial->setStopBits(currentEnum<QSerialPort::StopBits>(ui->stopCb));
    serial->setParity  (currentEnum<QSerialPort::Parity>  (ui->checkCb));

    if (serial->open(QIODevice::ReadWrite)) {
        // QMessageBox::information(this,"成功","打开成功");
        ui->recvEdit->insertPlainText("设备已打开\n");
        setConnectedUi(true);
    }
    else{
        QMessageBox::warning(this, "错误", "串口打开失败，可能被其他程序占用！");
    }
}

void Widget::on_closeDb_clicked()
{
    if(serial->isOpen()){
        ui->recvEdit->insertPlainText("设备已关闭\n");
        serial->close();
        // setConnectedUi(false);
    }
    setConnectedUi(false);
}

void Widget::on_sendBt_clicked()
{
    if(!serial->isOpen()){
        QMessageBox::warning(this,"错误","串口未打开");
        return;
    }
    QString sendData=ui->sendEdit->text();
    QByteArray rawByte;
    QString errMsg;
    if(parseHex(sendData,rawByte,errMsg)){
        // serial->write(rawByte);
        qint64 bytesWritten = serial->write(rawByte);

        if (bytesWritten > 0) {
            m_txBytes += bytesWritten; // 只累加真正发送出去的字节数
            updateCounters();          // 刷新标签
        }
    }
    else{
        QMessageBox::warning(this, "格式错误", errMsg);
    }
}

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

void Widget::on_clearBt_clicked()
{
    ui->recvEdit->clear();
    ui->sendEdit->clear();
}


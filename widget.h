#ifndef WIDGET_H
#define WIDGET_H

#include <QWidget>
#include <QSerialPortInfo>
#include <QSerialPort>
#include <QMessageBox>
#include <QString>
#include <QTextCursor>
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

    void on_closeDb_clicked();

    void on_sendBt_clicked();

    void flashed();

    void on_clearBt_clicked();

private:
    Ui::Widget *ui;
    QSerialPort *serial;
    quint64 m_rsBytes = 0;
    quint64 m_rxchunks = 0;
    quint64 m_frames = 0;
    QByteArray m_buffer;
    QTimer *m_flashTimer;
    quint64 m_txBytes=0;


private:
    void updateSerial();
    void readData();
    static QString toHexString(const QByteArray &data);
    bool parseHex(const QString &text,QByteArray &out,QString &err);
    void initConbos();
    void setConnectedUi(bool on);
    void updateCounters();


};
#endif // WIDGET_H

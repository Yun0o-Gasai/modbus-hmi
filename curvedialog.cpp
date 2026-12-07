#include "curvedialog.h"

#include <QtCharts/QChart>
#include <QtCharts/QChartView>
#include <QtCharts/QDateTimeAxis>
#include <QtCharts/QLineSeries>
#include <QtCharts/QValueAxis>

#include <QDateTime>
#include <QPainter>
#include <QVBoxLayout>

namespace {
constexpr int kMaxPoints = 300;   // 只保留最近 300 个点。10Hz = 30 秒，1Hz = 5 分钟
}

CurveDialog::CurveDialog(QWidget *parent):QDialog(parent)
{
    setWindowTitle(QStringLiteral("温湿度实时曲线"));
    resize(900,480);

    setAttribute(Qt::WA_DeleteOnClose);

    auto chart = new QChart();
    chart->setTitle(QStringLiteral("最近 %1 个采样点").arg(kMaxPoints));
    chart->legend()->setVisible(true);

    m_tempSeries=new QLineSeries();
    m_tempSeries->setName(QStringLiteral("温度 ℃"));

    m_humiSeries = new QLineSeries();
    m_humiSeries->setName(QStringLiteral("湿度 %RH"));

    chart->addSeries(m_tempSeries);
    chart->addSeries(m_humiSeries);

    m_timeAxis=new QDateTimeAxis();
    m_timeAxis->setFormat(QStringLiteral("HH:mm:ss"));
    m_timeAxis->setTickCount(4);
    chart->addAxis(m_timeAxis,Qt::AlignBottom);

    m_valueAxis=new QValueAxis();
    m_valueAxis->setRange(0,100);
    m_valueAxis->setTitleText(QStringLiteral("℃ / %RH"));
    chart->addAxis(m_valueAxis,Qt::AlignLeft);

    m_tempSeries->attachAxis(m_timeAxis);
    m_tempSeries->attachAxis(m_valueAxis);
    m_humiSeries->attachAxis(m_timeAxis);
    m_humiSeries->attachAxis(m_valueAxis);

    m_view=new QChartView(chart,this);

    // 关抗锯齿：高频重绘时这一项很吃 CPU
    m_view->setRenderHint(QPainter::Antialiasing, false);

    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(4, 4, 4, 4);
    lay->addWidget(m_view);
}

void CurveDialog::appendPoint(double temperature, double humidity)
{
    const qreal x=static_cast<qreal>(QDateTime::currentMSecsSinceEpoch());

    m_temPts.append(QPointF(x, temperature));
    m_humiPts.append(QPointF(x, humidity));

    // ★ 只保留最近 N 个点：曲线永远只显示一个滑动窗口。
    // 不截断的话 10Hz 跑 1 小时就是 3.6 万点，重绘越来越慢、内存只增不减。
    while(m_temPts.size()>kMaxPoints){
        m_temPts.removeFirst();
    }
    while(m_humiPts.size()>kMaxPoints){
        m_humiPts.removeFirst();
    }

    // 整体替换比逐个 append 快，也不会残留旧点
    m_tempSeries->replace(m_temPts);
    m_humiSeries->replace(m_humiPts);

    // X 轴跟随。只有一个点时区间宽度为 0，QChart 会告警，所以从两个点开始
    if(m_temPts.size()>=2){
        const qint64 first=static_cast<qint64>(m_temPts.first().x());
        const qint64 last=static_cast<qint64>(m_temPts.last().x());
        m_timeAxis->setRange(QDateTime::fromMSecsSinceEpoch(first),
                             QDateTime::fromMSecsSinceEpoch(last));

    }
}

void CurveDialog::clearCurve()
{
    m_temPts.clear();
    m_humiPts.clear();
    m_tempSeries->clear();
    m_humiSeries->clear();
}




































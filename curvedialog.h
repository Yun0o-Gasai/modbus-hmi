#ifndef CURVEDIALOG_H
#define CURVEDIALOG_H

#include <QDialog>
#include <QPointF>
#include <QVector>

class QChartView;
class QLineSeries;
class QDateTimeAxis;
class QValueAxis;

class CurveDialog:public QDialog
{
    Q_OBJECT

public:
    explicit CurveDialog(QWidget *parent = nullptr);

public slots:
    void appendPoint(double temperature,double humidity);
    void clearCurve();

private:
    QChartView      *m_view       = nullptr;
    QLineSeries     *m_tempSeries = nullptr;
    QLineSeries     *m_humiSeries = nullptr;
    QDateTimeAxis   *m_timeAxis   = nullptr;
    QValueAxis      *m_valueAxis  = nullptr;

    QVector<QPointF> m_temPts;
    QVector<QPointF> m_humiPts;

};

#endif // CURVEDIALOG_H

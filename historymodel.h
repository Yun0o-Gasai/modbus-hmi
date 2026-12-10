#ifndef HISTORYMODEL_H
#define HISTORYMODEL_H

#include <QAbstractTableModel>
#include <QVector>

#include "datastore.h"

// 历史数据表格模型。
// 职责：保存"当前这一页"的数据，并按视图的提问回答每一格显示什么。
class HistoryModel:public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column{
        ColId = 0,
            ColTime,
            ColDevice,
            ColTemp,
            ColHumi,
            ColQuality,
            ColumnCount
    };

    explicit HistoryModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent=QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,int role = Qt::DisplayRole) const override;

    // 整批换数据
    void setRows(const QVector<SampleRecord> &rows);

private:
    QVector<SampleRecord> m_rows;
};

#endif // HISTORYMODEL_H

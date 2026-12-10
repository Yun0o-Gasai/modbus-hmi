#include "historymodel.h"

#include <QDateTime>
#include <QBrush>
#include <QColor>

HistoryModel::HistoryModel(QObject *parent):QAbstractTableModel(parent){}

int HistoryModel::rowCount(const QModelIndex &parent) const
{
    // 树形模型才需要判断 parent，表格模型固定返回 0
    if (parent.isValid())
        return 0;
    return m_rows.size();
}

int HistoryModel::columnCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return ColumnCount;
}

QVariant HistoryModel::data(const QModelIndex &index, int role) const
{
    if(!index.isValid()||index.row()>=m_rows.size())
        return QVariant();

    const SampleRecord &r=m_rows.at(index.row());

    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case ColId:
            return r.id;
        case ColTime:
            // 数据库里存的是毫秒时间戳，显示时才转成人类可读的字符串
            return QDateTime::fromMSecsSinceEpoch(r.tsMs)
                .toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"));
        case ColDevice:
            return r.device;
        case ColTemp:
            return QString::number(r.temp, 'f', 1);
        case ColHumi:
            return QString::number(r.humi, 'f', 1);
        case ColQuality:
            return r.quality == 0 ? QStringLiteral("正常")
                                  : QStringLiteral("异常(%1)").arg(r.quality);
        default:
            break;
        }
    }

    // 数字列右对齐，更好看（工业表格的惯例）
    if (role == Qt::TextAlignmentRole) {
        switch (index.column()) {
        case ColDevice:
        case ColTemp:
        case ColHumi:
            return int(Qt::AlignRight | Qt::AlignVCenter);
        default:
            break;
        }
    }

    // 质量位异常时显示成红色——Model 负责"怎么表现"，View 负责"画在哪"
    if (role == Qt::ForegroundRole && index.column() == ColQuality && r.quality != 0)
        return QBrush(QColor(200, 40, 40));

    return QVariant();
}

QVariant HistoryModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role != Qt::DisplayRole)
        return QVariant();

    if (orientation == Qt::Horizontal) {
        switch (section) {
        case ColId:      return QStringLiteral("ID");
        case ColTime:    return QStringLiteral("时间");
        case ColDevice:  return QStringLiteral("设备");
        case ColTemp:    return QStringLiteral("温度(℃)");
        case ColHumi:    return QStringLiteral("湿度(%RH)");
        case ColQuality: return QStringLiteral("质量");
        default:         break;
        }
    }
    return section + 1;   // 竖表头显示行号
}

void HistoryModel::setRows(const QVector<SampleRecord> &rows)
{
    // ★ 整批替换必须用 begin/endResetModel 包起来，否则视图不知道"数据全变了"，
    //   会拿着旧的 index 去问新数据，轻则显示错乱，重则越界崩溃。
    beginResetModel();
    m_rows=rows;
    endResetModel();
}


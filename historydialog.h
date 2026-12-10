#ifndef HISTORYDIALOG_H
#define HISTORYDIALOG_H

#include "historymodel.h"

#include <QDialog>

class DataStore;
class HistoryModel;
class QTableView;
class QLabel;
class QDateTimeEdit;
class QPushButton;

class HistoryDialog : public QDialog
{
    Q_OBJECT

public:
    explicit HistoryDialog(DataStore *store, QWidget *parent = nullptr);

private slots:
    void reload();
    void nextPage();
    void prevPage();

private:
    DataStore    *m_store = nullptr;
    HistoryModel *m_model = nullptr;
    QTableView   *m_view  = nullptr;
    QLabel       *m_info  = nullptr;

    QDateTimeEdit *m_fromEdit = nullptr;
    QDateTimeEdit *m_toEdit   = nullptr;
    QPushButton   *m_prevBt   = nullptr;
    QPushButton   *m_nextBt   = nullptr;
    QLabel        *m_pageInfo = nullptr;

    int    m_page       = 0;
    int    m_pageSize   = 100;
    int    m_totalCount = 0;
    qint64 m_fromMs     = 0;
    qint64 m_toMs       = 0;

    void loadPage();
    void updatePageInfo();
};

#endif // HISTORYDIALOG_H

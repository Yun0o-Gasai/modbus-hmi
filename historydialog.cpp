#include "historydialog.h"
#include "historymodel.h"

#include <QDateTime>
#include <QDateTimeEdit>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableView>
#include <QVBoxLayout>

#include <utility>      // std::swap

HistoryDialog::HistoryDialog(DataStore *store, QWidget *parent)
    : QDialog(parent)
    , m_store(store)
{
    setWindowTitle(QStringLiteral("历史数据"));
    resize(1000, 620);
    setAttribute(Qt::WA_DeleteOnClose);

    // ============ 1. 模型 ============
    m_model = new HistoryModel(this);

    // ============ 2. 表格视图 ============
    m_view = new QTableView(this);
    m_view->setModel(m_model);
    m_view->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_view->setAlternatingRowColors(true);
    m_view->verticalHeader()->setVisible(false);
    m_view->horizontalHeader()->setStretchLastSection(true);

    // ============ 3. 顶部：时间范围 + 查询 ============
    m_info = new QLabel(this);

    m_fromEdit = new QDateTimeEdit(QDateTime::currentDateTime().addSecs(-3600), this);
    m_toEdit   = new QDateTimeEdit(QDateTime::currentDateTime(), this);
    m_fromEdit->setDisplayFormat(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    m_toEdit->setDisplayFormat(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    m_fromEdit->setCalendarPopup(true);
    m_toEdit->setCalendarPopup(true);

    auto *refreshBt = new QPushButton(QStringLiteral("查询"), this);
    connect(refreshBt, &QPushButton::clicked, this, &HistoryDialog::reload);

    auto *topBar = new QHBoxLayout;
    topBar->addWidget(new QLabel(QStringLiteral("从"), this));
    topBar->addWidget(m_fromEdit);
    topBar->addWidget(new QLabel(QStringLiteral("到"), this));
    topBar->addWidget(m_toEdit);
    topBar->addWidget(refreshBt);
    topBar->addStretch();
    topBar->addWidget(m_info);

    // ============ 4. 底部：翻页 ============
    m_prevBt   = new QPushButton(QStringLiteral("上一页"), this);
    m_nextBt   = new QPushButton(QStringLiteral("下一页"), this);
    m_pageInfo = new QLabel(this);

    connect(m_prevBt, &QPushButton::clicked, this, &HistoryDialog::prevPage);
    connect(m_nextBt, &QPushButton::clicked, this, &HistoryDialog::nextPage);

    auto *bottomBar = new QHBoxLayout;
    bottomBar->addWidget(m_prevBt);
    bottomBar->addWidget(m_pageInfo);
    bottomBar->addWidget(m_nextBt);
    bottomBar->addStretch();

    // ============ 5. 组装 ============
    auto *lay = new QVBoxLayout(this);
    lay->addLayout(topBar);
    lay->addWidget(m_view);
    lay->addLayout(bottomBar);

    reload();
}

void HistoryDialog::reload()
{
    m_fromMs = m_fromEdit->dateTime().toMSecsSinceEpoch();
    m_toMs   = m_toEdit->dateTime().toMSecsSinceEpoch();

    if (m_fromMs > m_toMs) {
        std::swap(m_fromMs, m_toMs);
        m_info->setText(QStringLiteral("已自动交换起止时间"));
    }

    m_totalCount = m_store->countSamples(m_fromMs, m_toMs);
    m_page = 0;
    loadPage();
}

void HistoryDialog::loadPage()
{
    const QVector<SampleRecord> rows =
        m_store->querySamples(m_fromMs, m_toMs, m_pageSize, m_page * m_pageSize);

    m_model->setRows(rows);
    updatePageInfo();
}

void HistoryDialog::updatePageInfo()
{
    const int pages = (m_totalCount + m_pageSize - 1) / m_pageSize;
    const int shown = pages == 0 ? 0 : m_page + 1;

    m_pageInfo->setText(QStringLiteral("第 %1 / %2 页，共 %3 条")
                            .arg(shown).arg(pages).arg(m_totalCount));

    m_prevBt->setEnabled(m_page > 0);
    m_nextBt->setEnabled(m_page + 1 < pages);
}

void HistoryDialog::nextPage()
{
    ++m_page;
    loadPage();
}

void HistoryDialog::prevPage()
{
    if (m_page > 0)
        --m_page;
    loadPage();
}

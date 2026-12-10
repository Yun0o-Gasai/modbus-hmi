#include "datastore.h"

#include <QDebug>
#include <QSqlError>
#include <QSqlQuery>


bool DataStore::open(const QString &filePath)
{
    m_db=QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"));
    m_db.setDatabaseName(filePath);

    if(!m_db.open()){


        qDebug() << "[DB] 打开失败：" << m_db.lastError().text();
        return false;
    }


    QSqlQuery q(m_db);

    const QString ddl =
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS samples ("
            "  id      INTEGER PRIMARY KEY AUTOINCREMENT,"
            "  ts      INTEGER NOT NULL,"
            "  device  INTEGER NOT NULL,"
            "  temp    REAL,"
            "  humi    REAL,"
            "  quality INTEGER NOT NULL DEFAULT 0)");

    if (!q.exec(ddl)) {
        qDebug() << "[DB] 建表失败：" << q.lastError().text();
        return false;
    }

    q.exec(QStringLiteral("CREATE INDEX IF NOT EXITS idx_samples_ts ON samples(ts)"));

    qDebug() << "[DB] 已打开：" << filePath;
    return true;
}

bool DataStore::addSample(qint64 tsMs, int device, int temp, int humi, int quality)
{
    QSqlQuery q(m_db);

    q.prepare(QStringLiteral("INSERT INTO samples(ts, device, temp, humi, quality) VALUES(?,?,?,?,?)"));
    q.addBindValue(tsMs);
    q.addBindValue(device);
    q.addBindValue(temp);
    q.addBindValue(humi);
    q.addBindValue(quality);

    if (!q.exec()) {
        qDebug() << "[DB] 插入失败：" << q.lastError().text();
        return false;
    }
    return true;

}

int DataStore::count() const
{
    QSqlQuery q(m_db);
    if (!q.exec(QStringLiteral("SELECT COUNT(*) FROM samples")) || !q.next())
        return -1;
    return q.value(0).toInt();
}

bool DataStore::beginBatch()
{
    return m_db.transaction();
}

bool DataStore::endBatch()
{
    return m_db.commit();
}

void DataStore::rollbackBatch()
{
    m_db.rollback();
}

void DataStore::push(const SampleRecord &r)
{
    // 保底：如果刷盘速度长期跟不上产生速度，不能让内存无限涨。
    // 丢最旧的一条（旧数据价值低于新数据）
    if(m_buffer.size()>=kMaxBuffer){
        qDebug()<<"[DB] 缓冲区满，丢弃最旧一条";
        m_buffer.removeFirst();
    }
    m_buffer.append(r);
}

int DataStore::flush()
{
    if(m_buffer.isEmpty())
        return 0;

    const int n=m_buffer.size();

    if(!m_db.transaction()){
        qDebug()<<"[DB]开启事务失败:"<<m_db.lastError().text();
        return 0;
    }

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "INSERT INTO samples(ts, device, temp, humi, quality) VALUES(?,?,?,?,?)"));

    for(int i=0;i<m_buffer.size();++i){
        const SampleRecord &r=m_buffer.at(i);
        q.addBindValue(r.tsMs);
        q.addBindValue(r.device);
        q.addBindValue(r.temp);
        q.addBindValue(r.humi);
        q.addBindValue(r.quality);

        if(!q.exec()){
            qDebug() << "[DB] 插入失败，整批回滚：" << q.lastError().text();
            m_db.rollback();
            return 0;
        }

    }

    if (!m_db.commit()) {
        qDebug() << "[DB] 提交失败：" << m_db.lastError().text();
        m_db.rollback();
        return 0;
    }

    m_buffer.clear();
    return n;
}

int DataStore::countSamples(qint64 fromMs, qint64 toMs) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT COUNT(*) FROM samples WHERE ts BETWEEN ? AND ?"));
    q.addBindValue(fromMs);
    q.addBindValue(toMs);

    if(!q.exec()||!q.next()){
        qDebug() << "[DB] 计数失败：" << q.lastError().text();
        return 0;
    }

    return q.value(0).toInt();

}

QVector<SampleRecord> DataStore::querySamples(qint64 fromMs, qint64 toMs, int limit, int offset) const
{
    QVector<SampleRecord> out;

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT id, ts, device, temp, humi, quality FROM samples "
                             "WHERE ts BETWEEN ? AND ? "
                             "ORDER BY id DESC LIMIT ? OFFSET ?"));

    q.addBindValue(fromMs);     // 第 1 个 ?
    q.addBindValue(toMs);       // 第 2 个 ?
    q.addBindValue(limit);      // 第 3 个 ?  → LIMIT
    q.addBindValue(offset);     // 第 4 个 ?  → OFFSET

    if(!q.exec()){
        qDebug() << "[DB] 分页查询失败：" << q.lastError().text();
        return out;
    }

    out.reserve(limit);
    while (q.next()) {
        SampleRecord r;
        r.id      = q.value(0).toLongLong();
        r.tsMs    = q.value(1).toLongLong();
        r.device  = q.value(2).toInt();
        r.temp    = q.value(3).toDouble();
        r.humi    = q.value(4).toDouble();
        r.quality = q.value(5).toInt();
        out.append(r);
    }

    return out;
}

QVector<SampleRecord> DataStore::recent(int limit) const
{
    QVector<SampleRecord> out;

    QSqlQuery q(m_db);

    q.prepare(QStringLiteral("SELECT id, ts, device, temp, humi, quality "
                             "FROM samples ORDER BY id DESC LIMIT ?"));
    q.addBindValue(limit);

    if (!q.exec()) {
        qDebug() << "[DB] 查询失败：" << q.lastError().text();
        return out;
    }

    out.reserve(limit);
    while(q.next()){
        SampleRecord r;
        r.id      = q.value(0).toLongLong();
        r.tsMs    = q.value(1).toLongLong();
        r.device  = q.value(2).toInt();
        r.temp    = q.value(3).toDouble();
        r.humi    = q.value(4).toDouble();
        r.quality = q.value(5).toInt();
        out.append(r);
    }
    return out;
}

























#include <QVariant>
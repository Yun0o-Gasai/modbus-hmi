#ifndef DATASTORE_H
#define DATASTORE_H

#include<QSqlDatabase>
#include<QString>

struct SampleRecord
{
    qint64 id      = -1;
    qint64 tsMs =0;
    int device =0;
    double temp=0.0;
    double humi=0.0;
    int quality =0;
};

// 数据存储层：只负责"存"和"取"，不碰界面。
// 和 modbusmaster 一样，这一层也不知道 ui 的存在。
class DataStore
{
public:
    bool open(const QString &filePath);
    bool addSample(qint64 tsMs,int device,int temp,int humi,int quality=0 );
    int count() const;

    // 批量插入用：开始 / 结束 / 出错回滚
    bool beginBatch();
    bool endBatch();
    void rollbackBatch();

    void push(const SampleRecord &r);   // 进缓冲（很快）
    int  flush();                        // 批量写库（返回写入条数）
    int  bufferedCount() const { return m_buffer.size(); }

    int countSamples(qint64 fromMs,qint64 toMs) const;
    QVector<SampleRecord> querySamples(qint64 fromMs,qint64 toMs,int limit,int offset) const;

    QVector<SampleRecord> recent(int limit) const;

private:
    QSqlDatabase m_db;

    QVector<SampleRecord> m_buffer;
    static constexpr int kMaxBuffer=10000;
};

#endif // DATASTORE_H

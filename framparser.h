#ifndef FRAMPARSER_H
#define FRAMPARSER_H


#include <QByteArray>
#include <QVector>

// 从串口字节流里切出完整帧。
// 核心认知：串口给的是"流"，不是"帧"；帧的边界要靠协议规则算出来。
class FramParser{
public :
    // 追加新数据，返回这次能切出的所有完整帧（0 个、1 个或多个都可能）
    QVector<QByteArray> feed(const QByteArray &chunk);
    int pendingBytes() const { return m_buffer.size(); }      // 还卡在缓冲里的字节数
    QByteArray pendingData() const { return m_buffer; }       // 残留内容（日志用）
    void reset() { m_buffer.clear(); }                        // 超时/重连时清空

private:
    QByteArray m_buffer;
    int expectedLenth() const ;// >0 = 总长；-1 = 数据不够；-2 = 开头不像帧
};

#endif // FRAMPARSER_H

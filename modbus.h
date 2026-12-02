#ifndef MODBUS_H
#define MODBUS_H

#include <QByteArray>
#include <QString>
#include <QVector>
#include <QtGlobal>

// 一帧响应解析完的结果。用一个结构体返回，而不是一堆出参：
// 调用方只关心 ok，其余字段按需取。
struct ModbusResult
{
    bool             ok            = false;  // 只有"正常响应 + 全部校验通过"才是 true
    quint8           slave         = 0;      // 从站地址
    quint8           func          = 0;      // 功能码（异常响应时最高位为 1，如 0x83）
    quint8           exceptionCode = 0;      // 非 0 = 设备回了异常响应
    QVector<quint16> values;                 // 成功时解析出的寄存器值（已按大端合并）
    QString          error;                  // ok==false 时的中文原因，可直接写日志
};

// 组"读保持寄存器(03)"请求帧
QByteArray buildReadHoldingFrame(quint8 slaveAddr, quint16 startAddr, quint16 regCount);

// 解析 03 响应帧。frame 必须恰好是一整帧（调用方负责切帧）
ModbusResult parseHoldingResponse(const QByteArray &frame, quint8 expectSlave);

// 异常码 → 中文说明
QString exceptionText(quint8 code);

#endif // MODBUS_H
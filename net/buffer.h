//
// Created by 徐念念 on 2026/10/17.
//

#ifndef SOCKET_BUFFER_H
#define SOCKET_BUFFER_H

//
// 由徐念念创建于 2026 年 9 月 29 日。
//

#ifndef OBJECTRESTORE_BUFFER_H
#define OBJECTRESTORE_BUFFER_H

#include <cstdint>
#include<iostream>
#include<vector>
#include<cassert>
#include<cstring>
#include"logger.h"

using namespace std;

const int BUFFER_DEFAULT_SIZE = 1024;

// 用读写下标表示有效数据区间：[reader_idx, writer_idx)。
class Buffer
{
public:
    Buffer();

    char* Begin();

    char* ReadPositon();

    char* WritePosition();

    uint64_t TailIdleSize() const;

    uint64_t HeadIdleSize() const;

    uint64_t ReadAbleSize() const; //这里获取可读buffer大小

    void MoveWriteOffset(uint64_t len);

    void MoveReadOffset(uint64_t len);

    // 保证尾部可容纳 len 字节：空间不足时压缩可读数据或扩容底层数组。
    void EnsureWriteSpace(uint64_t len);


    void WriteAndPush(const void* data, uint64_t len);

    void WriteString(const string& data);

    void WriteStringAndPush(const string& data);

    void WriteBuffer(Buffer& data);

    void WriteBufferAndPush(Buffer& data);


    void ReadAndPop(void* buf, uint64_t len);

    string ReadAsString(uint64_t len);

    string ReadAsStringAndPop(uint64_t len);

    void Clear();

    char* FindCRLF();

    string GETLine();

    string GETLineAndPop();
    // 返回 false 表示尚无完整行；空行会返回 true 并清空 line。
    bool TryReadLine(string& line);

private:
    void Read(void* buf, uint64_t len);

    // 仅拷贝数据；调用方还需移动写下标，或直接使用 WriteAndPush()。
    void Write(const void* data, uint64_t len);

    vector<char> _buffer;
    uint64_t _reader_idx;
    uint64_t _writer_idx;
};

#endif // 头文件保护结束


#endif //SOCKET_BUFFER_H

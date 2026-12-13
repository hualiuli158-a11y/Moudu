#include "buffer.h"

#include <algorithm>
#include <cassert>
#include <cstring>

Buffer::Buffer() : _buffer(BUFFER_DEFAULT_SIZE), _reader_idx(0), _writer_idx(0)
{
}

char* Buffer::Begin()
{
    return _buffer.data(); //获取这个数组的第一个元素的首地址
    // 以下三种写法都可获取首元素地址：&_buffer[0]、_buffer.data()、&*_buffer.begin()。
}

char* Buffer::ReadPositon()
{
    return Begin() + _reader_idx; // 当前可读数据的起始地址
}

char* Buffer::WritePosition()
{
    return Begin() + _writer_idx; // 当前可写空间的起始地址
}

uint64_t Buffer::TailIdleSize() const
{
    return _buffer.size() - _writer_idx;
}

uint64_t Buffer::HeadIdleSize() const
{
    return _reader_idx;
}

uint64_t Buffer::ReadAbleSize() const //这里获取可读buffer大小
{
    return _writer_idx - _reader_idx;
}

void Buffer::MoveWriteOffset(uint64_t len)
{
    assert(len<=TailIdleSize());
    _writer_idx += len;
}

void Buffer::MoveReadOffset(uint64_t len)
{
    assert(len<=ReadAbleSize());
    _reader_idx += len;
}

void Buffer::EnsureWriteSpace(uint64_t len)
{
    if (TailIdleSize() >= len) //尾部空间足够
    {
        return;
    }
    if (len <= TailIdleSize() + HeadIdleSize())
    {
        uint64_t rsz = ReadAbleSize();
        std::copy(ReadPositon(), ReadPositon() + rsz, Begin());
        _reader_idx = 0;
        _writer_idx = rsz;

        //  例如：
        // [ 头部空闲 400 ][ 可读数据 500 ][ 尾部空闲 100 ]
        // 现在需要写入 300 字节：
        // 尾部只有 100，不够；
        // 头部加尾部有 500，足够；
        // 将 500 字节可读数据搬到数组最前面。
        // 搬移后：
        // [ 可读数据 500 ][ 可写空间 500 ]
    }
    else
    {
        //总体空间不够，需要扩容
        _buffer.resize(_writer_idx + len);
    }
}

void Buffer::WriteAndPush(const void* data, uint64_t len)
{
    Write(data, len);
    MoveWriteOffset(len);
}

void Buffer::WriteString(const std::string& data)
{
    return Write(data.c_str(), data.size());
}

void Buffer::WriteStringAndPush(const std::string& data)
{
    WriteString(data);
    MoveWriteOffset(data.size());
}

void Buffer::WriteBuffer(Buffer& data)
{
    return Write(data.ReadPositon(), data.ReadAbleSize());
}

void Buffer::WriteBufferAndPush(Buffer& data)
{
    WriteBuffer(data);
    MoveWriteOffset(data.ReadAbleSize());
}

void Buffer::ReadAndPop(void* buf, uint64_t len)
{
    Read(buf, len);
    MoveReadOffset(len);
}

std::string Buffer::ReadAsString(uint64_t len)
{
    assert(len<=ReadAbleSize());
    std::string str;
    str.resize(len);
    Read(&str[0], len);
    return str;
}

std::string Buffer::ReadAsStringAndPop(uint64_t len)
{
    assert(len<=ReadAbleSize());
    std::string str = ReadAsString(len);
    MoveReadOffset(len);
    return str;
}

void Buffer::Clear()
{
    _reader_idx = 0;
    _writer_idx = 0;
}

char* Buffer::FindCRLF()
{
    char* res = (char*)memchr(ReadPositon(), '\n', ReadAbleSize());
    return res;
}

std::string Buffer::GETLine()
{
    char* pos = FindCRLF();
    if (pos == nullptr) return "";
    uint64_t len = static_cast<uint64_t>(pos - ReadPositon());
    if (len > 0 && ReadPositon()[len - 1] == '\r') --len;
    return ReadAsString(len);
}

std::string Buffer::GETLineAndPop()
{
    std::string line;
    TryReadLine(line);
    return line;
}

bool Buffer::TryReadLine(std::string& line)
{
    char* pos = FindCRLF();
    if (pos == nullptr) return false;
    const uint64_t delimiter_end = static_cast<uint64_t>(pos - ReadPositon()) + 1;
    uint64_t len = delimiter_end - 1;
    if (len > 0 && ReadPositon()[len - 1] == '\r') --len;
    line = ReadAsString(len);
    MoveReadOffset(delimiter_end);
    return true;
}

void Buffer::Read(void* buf, uint64_t len)
{
    assert(len<=ReadAbleSize());
    std::copy(ReadPositon(), ReadPositon() + len, static_cast<char*>(buf));
}

void Buffer::Write(const void* data, uint64_t len)
{
    if (len == 0)return;
    EnsureWriteSpace(len);
    const char* d = static_cast<const char*>(data);
    std::copy(d, d + len, WritePosition());
}

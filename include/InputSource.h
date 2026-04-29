#pragma once
#include "SafeQueue.h"

// 抽象基类
class InputSource {
public:
    InputSource(SafeQueue* queue) : dataQueue_(queue) {}
    virtual ~InputSource() {}

    virtual void Start() = 0;
    virtual void Stop() = 0;

protected:
    SafeQueue* dataQueue_;
};
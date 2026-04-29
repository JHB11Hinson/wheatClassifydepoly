#pragma once
#include <queue>
#include <mutex>
#include <condition_variable>
#include <atomic> 
#include "Common.h"

class SafeQueue {
public:
    SafeQueue() : running_(true) {} // 初始化状态

    void Push(const FrameData& data) {
        std::unique_lock<std::mutex> lock(mtx_);
        if (!running_) return; // 如果已停止，不再接收数据
        queue_.push(data);
        cv_.notify_one();
    }

    // 返回 false 表示队列停止且为空
    bool Pop(FrameData& data) {
        std::unique_lock<std::mutex> lock(mtx_);
        // 等待条件：队列不为空 / 队列已停止
        cv_.wait(lock, [this] { return !queue_.empty() || !running_; });
        
        if (queue_.empty()) {
            return false; // 队列空且停止，返回false通知消费者退出
        }
        
        data = queue_.front();
        queue_.pop();
        return true;
    }

    // 停止队列
    void Stop() {
        {
            std::unique_lock<std::mutex> lock(mtx_);
            running_ = false;
        }
        cv_.notify_all(); // 唤醒所有卡在Pop的线程
    }

    bool Empty() {
        std::unique_lock<std::mutex> lock(mtx_);
        return queue_.empty();
    }

private:
    std::queue<FrameData> queue_;
    std::mutex mtx_;
    std::condition_variable cv_;
    std::atomic<bool> running_; // 控制标志
};
#include "SafeQueue.h"
#include "MqttSource.h"
#include "InferenceEngine.h"
#include <iostream>
#include <thread>
#include <csignal>

bool g_running = true;
SafeQueue* g_queuePtr = nullptr;

// 信号处理，优雅退出
void signalHandler(int signum) {
    std::cout << "\n[System] Interrupt signal (" << signum << ") received. Shutting down...\n";
    g_running = false;
    if (g_queuePtr) {
        g_queuePtr->Stop(); // 唤醒并停止可能处于阻塞状态的队列
    }
}

int main() {
    // 注册退出
    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);

    std::cout << "=========================================================" << std::endl;
    std::cout << "  Wheat Disease Edge AI Node    " << std::endl;
    std::cout << "=========================================================" << std::endl;

    // 初始化内存队列
    SafeQueue frameQueue;
    g_queuePtr = &frameQueue;

    // 初始化 NPU 推理引擎
    InferenceEngine inferenceEngine("model/model_aipp.om", "model/classes.txt");
    
    // 调用无参的 Init 方法，返回 0 (APP_ERR_OK) 表示成功
    if (inferenceEngine.Init() != 0) { 
        std::cerr << "[Main] FATAL: Failed to initialize Inference Engine." << std::endl;
        return -1;
    }

    // 初始化 MQTT 监听服务，只监听前端传来的图片流
    MqttSource mqttSource(&frameQueue, "harmony_edge_node_001", "127.0.0.1", 1883, "camera/stream/#");

    // 启动 MQTT 后台网络线程
    std::cout << "[Main] Starting MQTT service..." << std::endl;
    mqttSource.Start();

    std::cout << "[Main] Server is running and waiting for images. Press Ctrl+C to stop." << std::endl;

    // 主线程作为消费者，不断从队列中取出图片进行推理
    while (g_running) {
        FrameData frame;
        // Pop 会阻塞等待，直到前端发来图片或者程序被 Stop
        if (frameQueue.Pop(frame)) {
            std::cout << "[Main] Popped image from queue, processing..." << std::endl;
            
            // 同步进行 AI 推理
            InferenceResult result = inferenceEngine.ProcessFrame(frame);
            
            // 如果推理成功，将结果发回前端
            if (result.valid) {
                mqttSource.PublishResult(result);
            } else {
                std::cerr << "[Main] Inference failed or invalid." << std::endl;
            }
        }
    }

    // 优雅退出清理
    std::cout << "[Main] Stopping services..." << std::endl;
    mqttSource.Stop();

    std::cout << "[Main] Shutdown complete. Goodbye!" << std::endl;
    return 0;
}
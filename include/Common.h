#pragma once
#include <vector>
#include <string>
#include <opencv2/opencv.hpp>

// 定义数据帧
struct FrameData {
    std::vector<uchar> imgData; // 二进制数据
    std::string sourceId;       // 来源标识
    long timestamp;             // 时间戳
};

struct InferenceResult {
    bool valid = false;       // 推理是否有效/成功
    std::string label;        // 类别名称
    float score = 0.0f;       // 置信度
    std::string sourceId;     
};
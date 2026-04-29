#include "InferenceEngine.h"
#include <fstream>
#include <algorithm>
#include <iostream>
#include <cmath>

using namespace MxBase;

InferenceEngine::InferenceEngine(const std::string& modelPath, const std::string& labelPath)
    : modelPath_(modelPath), labelPath_(labelPath) {}

InferenceEngine::~InferenceEngine() {
    // 智能指针会自动释放 Model 资源
}

APP_ERROR InferenceEngine::Init() {
    // 全局初始化
    APP_ERROR ret = MxInit();
    if (ret != APP_ERR_OK) {
        LogError << "MxInit failed: " << ret;
        return ret;
    }

    // 加载标签
    ret = LoadLabels();
    if (ret != APP_ERR_OK) {
        LogError << "Failed to load labels.";
        return ret;
    }

    // 加载模型 (DeviceId = 0)
    model_ = std::make_unique<Model>(modelPath_, 0);
    
    if (!model_) {
        LogError << "Failed to create Model object.";
        return APP_ERR_COMM_FAILURE;
    }


    LogInfo << "Model loaded successfully: " << modelPath_;
    return APP_ERR_OK;
}

APP_ERROR InferenceEngine::LoadLabels() {
    std::ifstream infile(labelPath_);
    if (!infile) {
        LogError << "Failed to open labels: " << labelPath_;
        return APP_ERR_COMM_OPEN_FAIL;
    }
    std::string line;
    labelMap_.clear();
    while (std::getline(infile, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) labelMap_.push_back(line);
    }
    classNum_ = labelMap_.size();
    return APP_ERR_OK;
}

APP_ERROR InferenceEngine::PreProcess(const std::vector<uchar>& imgData, std::vector<Tensor>& inputs) {
    cv::Mat image = cv::imdecode(imgData, cv::IMREAD_COLOR);
    if (image.empty()) {
        LogError << "Image decode failed";
        return APP_ERR_COMM_FAILURE;
    }

    cv::Mat resizedImage;
    cv::resize(image, resizedImage, cv::Size(MODEL_INPUT_WIDTH, MODEL_INPUT_HEIGHT));
    cv::cvtColor(resizedImage, resizedImage, cv::COLOR_BGR2RGB);

    uint32_t dataSize = MODEL_INPUT_WIDTH * MODEL_INPUT_HEIGHT * 3;
    MemoryData memoryData((void*)resizedImage.data, dataSize, MemoryData::MEMORY_HOST, 0);
    
    std::vector<uint32_t> shape = {1, (uint32_t)MODEL_INPUT_HEIGHT, (uint32_t)MODEL_INPUT_WIDTH, 3};
    Tensor inputTensor(memoryData.ptrData, shape, MxBase::TensorDType::UINT8, memoryData.deviceId);

    APP_ERROR ret = inputTensor.ToDevice(0);
    if (ret != APP_ERR_OK) {
        LogError << "Tensor to Device failed";
        return ret;
    }

    inputs.push_back(inputTensor);
    return APP_ERR_OK;
}

InferenceResult InferenceEngine::PostProcess(std::vector<MxBase::Tensor>& outputs) {
    MxBase::Tensor &outputTensor = outputs[0];
    outputTensor.ToHost();
    
    float *data = (float *)outputTensor.GetData();
    uint32_t dataSize = outputTensor.GetByteSize() / sizeof(float);

    int maxIdx = -1;
    // 找最大值时，初始值设得极小，防止所有的 logit 都是负数
    float maxLogit = -1e20f; 

    // 找出原始得分 (Logit) 最大的类别及其索引
    for (int i = 0; i < classNum_ && i < (int)dataSize; ++i) {
        if (data[i] > maxLogit) {
            maxLogit = data[i];
            maxIdx = i;
        }
    }

    // 使用 Softmax 计算真正的概率置信度 (0.0 ~ 1.0)
    // 公式: P(i) = exp(x_i) / sum(exp(x_j))
    float sumExp = 0.0f;
    for (int i = 0; i < classNum_ && i < (int)dataSize; ++i) {
        // 减去 maxLogit 是为了防止数值溢出 (Numerical Stability)
        sumExp += std::exp(data[i] - maxLogit);
    }
    
    // 最大类的置信度就是 exp(maxLogit - maxLogit) / sumExp，即 1.0 / sumExp
    float confidence = 1.0f / sumExp;

    std::string name = (maxIdx >= 0 && maxIdx < labelMap_.size()) ? labelMap_[maxIdx] : "Unknown";
    LogInfo << ">>> Result: [" << name << "] Score: " << confidence;

    return {true, name, confidence};
}

InferenceResult InferenceEngine::ProcessFrame(const FrameData& frame) {
    std::vector<Tensor> inputs;
    
    // 如果预处理失败，返回无效结果，带上源 ID
    if (PreProcess(frame.imgData, inputs) != APP_ERR_OK) {
        return {false, "", 0.0f, frame.sourceId}; 
    }

    std::vector<Tensor> outputs = model_->Infer(inputs);
    
    if (!outputs.empty()) {
        InferenceResult res = PostProcess(outputs);
        res.sourceId = frame.sourceId; 
        return res;
    }
    
    return {false, "", 0.0f, frame.sourceId};
}
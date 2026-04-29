#pragma once
#include <string>
#include <vector>
#include <memory>

#include "MxBase/Log/Log.h" 
#include "MxBase/MxBase.h"
#include "MxBase/DeviceManager/DeviceManager.h"
#include "Common.h"

using namespace MxBase;
using namespace std;

class InferenceEngine {
public:
    InferenceEngine(const std::string& modelPath, const std::string& labelPath);
    ~InferenceEngine();

    APP_ERROR Init();
    InferenceResult ProcessFrame(const FrameData& frame);

private:
    APP_ERROR LoadLabels();
    APP_ERROR PreProcess(const std::vector<uchar>& imgData, std::vector<MxBase::Tensor>& inputs);
    InferenceResult PostProcess(std::vector<MxBase::Tensor>& outputs);

private:
    std::string modelPath_;
    std::string labelPath_;
    
    // 智能指针管理模型对象
    std::unique_ptr<MxBase::Model> model_;
    std::vector<std::string> labelMap_;
    
    // 模型参数
    const int MODEL_INPUT_WIDTH = 224;
    const int MODEL_INPUT_HEIGHT = 224;
    // 判断类别数
    int classNum_ = 0; 
};
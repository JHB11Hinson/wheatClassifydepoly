#include "MqttSource.h"
#include <iostream>
#include <sstream> 
#include <iomanip> 
#include <cstring> 
#include <chrono>

MqttSource::MqttSource(SafeQueue* queue, const char* id, const char* host, int port, const char* streamTopic) 
    : InputSource(queue), mosqpp::mosquittopp(id), streamTopic_(streamTopic), running_(false),
      offlineDb_("mqtt_offline.db"), 
      isSyncing_(false)              
{
    if (!offlineDb_.Init()) {
        std::cerr << "[MqttSource] Warning: Failed to init offline database!" << std::endl;
    }
    mosqpp::lib_init();         
    connect(host, port, 60);    
}

MqttSource::~MqttSource() {
    Stop();
    mosqpp::lib_cleanup();
}

void MqttSource::Start() {
    if (!running_) {
        running_ = true;
        loop_start(); 
        std::cout << "[MQTT] Loop started." << std::endl;
    }
}

void MqttSource::Stop() {
    if (running_) {
        running_ = false;
        disconnect();
        loop_stop();
        std::cout << "[MQTT] Loop stopped." << std::endl;
    }
}

void MqttSource::on_connect(int rc) {
    if (rc == 0) {
        std::cout << "[MQTT] Connected. Subscribing to: " << streamTopic_ << std::endl;
        subscribe(NULL, streamTopic_.c_str(), 1);

        if (!isSyncing_.exchange(true)) { 
            std::thread(&MqttSource::SyncOfflineMessages, this).detach();
        }
    } else {
        std::cerr << "[MQTT] Connect Failed, rc=" << rc << std::endl;
    }
}

void MqttSource::on_disconnect(int rc) {
    std::cout << "[MQTT] Disconnected. rc=" << rc << ". Will cache upcoming messages." << std::endl;
}

void MqttSource::on_message(const struct mosquitto_message* message) {
    if (message->payloadlen <= 0) return; 

    std::string topicStr(message->topic);
    std::string baseTopic = "camera/stream/"; 
    
    // 只处理前端推过来的图片流
    if (topicStr.find(baseTopic) == 0) {
        FrameData frame;
        uchar* payloadPtr = (uchar*)message->payload;
        size_t payloadLen = message->payloadlen;

        // 拷贝图片二进制流
        frame.imgData.assign(payloadPtr, payloadPtr + payloadLen);
        
        // 动态提取鸿蒙端传来的 taskId
        std::string taskId = topicStr.substr(baseTopic.length());
        
        frame.sourceId = taskId; 
        frame.timestamp = time(nullptr); 
        
        dataQueue_->Push(frame);
        std::cout << "[MQTT] Recv Image (" << payloadLen << " bytes), TaskID: [" << taskId << "] -> Sent to AI Queue" << std::endl;
    }
}

void MqttSource::PublishResult(const InferenceResult& result) {
    if (!running_ || !result.valid) return;

    std::stringstream ss;
    ss << "{\"class\": \"" << result.label << "\", "
       << "\"score\": " << std::fixed << std::setprecision(4) << result.score << "}";

    std::string payload = ss.str();
    
    // 动态生成返回的主题
    std::string outTopic = "camera/result/" + result.sourceId;
    
    // 以 QoS=1 发布
    int ret = publish(NULL, outTopic.c_str(), payload.size(), payload.data(), 1, false);
    
    if (ret != MOSQ_ERR_SUCCESS) {
        std::cerr << "[MQTT] Publish failed code: " << ret << " -> Saving to Offline DB." << std::endl;
        offlineDb_.SaveMessage(outTopic, payload, 1, false);
        offlineDb_.PruneOldMessages(50000); 
    } else {
        std::cout << "[MQTT] Sent to [" << outTopic << "]: " << payload << std::endl;
    }
}

void MqttSource::SyncOfflineMessages() {
    std::cout << "[MQTT Sync] Checking for offline messages..." << std::endl;
    while (running_) {
        auto pendingMsgs = offlineDb_.GetPendingMessages(50);
        if (pendingMsgs.empty()) break; 
        
        bool syncFailed = false;
        for (const auto& msg : pendingMsgs) {
            int ret = publish(NULL, msg.topic.c_str(), msg.payload.size(), msg.payload.data(), msg.qos, msg.retain);
            if (ret == MOSQ_ERR_SUCCESS) {
                offlineDb_.DeleteMessage(msg.id);
            } else {
                syncFailed = true;
                break;
            }
        }
        if (syncFailed) break; 
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    isSyncing_ = false; 
}
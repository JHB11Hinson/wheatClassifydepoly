#ifndef MQTT_SOURCE_H
#define MQTT_SOURCE_H

#include <mosquittopp.h>
#include "InputSource.h"
#include "OfflineDBManager.h"
#include "Common.h"
#include <thread>
#include <atomic>
#include <string>

class MqttSource : public InputSource, public mosqpp::mosquittopp {
public:
    MqttSource(SafeQueue* queue, const char* id, const char* host, int port, const char* streamTopic);
    ~MqttSource();

    void Start() override;
    void Stop() override;
    
    void PublishResult(const InferenceResult& result);

protected:
    void on_connect(int rc) override;
    void on_disconnect(int rc) override;
    void on_message(const struct mosquitto_message* message) override;

private:
    void SyncOfflineMessages();

    std::string streamTopic_;
    bool running_;
    
    OfflineDBManager offlineDb_;
    std::atomic<bool> isSyncing_;
};

#endif
#pragma once

#include <string>
#include <vector>
#include <mutex>

// 前置声明 sqlite3，避免头文件污染
struct sqlite3;

// 定义离线消息的结构体
struct OfflineMsg {
    int id;
    std::string topic;
    std::string payload;
    int qos;
    bool retain;
};

class OfflineDBManager {
public:
    // 构造函数，指定 SQLite 数据库文件路径 (如 "offline_cache.db")
    OfflineDBManager(const std::string& dbPath);
    
    // 析构函数，负责安全关闭数据库
    ~OfflineDBManager();

    // 初始化数据库与数据表
    bool Init();

    // 存入发布失败的消息
    bool SaveMessage(const std::string& topic, const std::string& payload, int qos = 0, bool retain = false);

    // 获取等待重发的消息，按先后顺序获取，batchSize 为一次取出的最大条数
    std::vector<OfflineMsg> GetPendingMessages(int batchSize = 50);

    // 发送成功后，从数据库中删除该消息
    bool DeleteMessage(int id);

    // 限制数据库最大记录数，防止边缘设备磁盘爆满
    bool PruneOldMessages(int maxRecords = 100000);

private:
    sqlite3* db_;
    std::string dbPath_;
    std::mutex dbMutex_; // 保证多线程安全
};
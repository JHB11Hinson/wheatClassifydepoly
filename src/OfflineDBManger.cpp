#include "OfflineDBManager.h"
#include <sqlite3.h>
#include <iostream>

OfflineDBManager::OfflineDBManager(const std::string& dbPath) 
    : dbPath_(dbPath), db_(nullptr) {
}

OfflineDBManager::~OfflineDBManager() {
    if (db_) {
        sqlite3_close_v2(db_);
        db_ = nullptr;
    }
}

bool OfflineDBManager::Init() {
    std::lock_guard<std::mutex> lock(dbMutex_);
    
    // 打开数据库（如果不存在则创建，支持读写和多线程）
    int rc = sqlite3_open_v2(dbPath_.c_str(), &db_, 
                             SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, 
                             nullptr);
    if (rc != SQLITE_OK) {
        std::cerr << "[OfflineDB] Cannot open database: " << sqlite3_errmsg(db_) << std::endl;
        return false;
    }

    // 开启 WAL 模式，提高高并发写入性能
    sqlite3_exec(db_, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr);

    // 创建离线消息表
    const char* sqlCreateTable = 
        "CREATE TABLE IF NOT EXISTS mqtt_offline_msgs ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT, "
        "topic TEXT NOT NULL, "
        "payload TEXT NOT NULL, "
        "qos INTEGER DEFAULT 0, "
        "retain INTEGER DEFAULT 0, "
        "created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP);";

    char* errMsg = nullptr;
    rc = sqlite3_exec(db_, sqlCreateTable, nullptr, nullptr, &errMsg);
    if (rc != SQLITE_OK) {
        std::cerr << "[OfflineDB] SQL error creating table: " << errMsg << std::endl;
        sqlite3_free(errMsg);
        return false;
    }

    return true;
}

bool OfflineDBManager::SaveMessage(const std::string& topic, const std::string& payload, int qos, bool retain) {
    std::lock_guard<std::mutex> lock(dbMutex_);
    if (!db_) return false;

    const char* sqlInsert = "INSERT INTO mqtt_offline_msgs (topic, payload, qos, retain) VALUES (?, ?, ?, ?);";
    sqlite3_stmt* stmt = nullptr;

    if (sqlite3_prepare_v2(db_, sqlInsert, -1, &stmt, nullptr) != SQLITE_OK) {
        std::cerr << "[OfflineDB] Failed to prepare insert: " << sqlite3_errmsg(db_) << std::endl;
        return false;
    }

    // 绑定参数
    sqlite3_bind_text(stmt, 1, topic.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, payload.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 3, qos);
    sqlite3_bind_int(stmt, 4, retain ? 1 : 0);

    // 执行
    bool success = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!success) {
        std::cerr << "[OfflineDB] Failed to insert message: " << sqlite3_errmsg(db_) << std::endl;
    }

    sqlite3_finalize(stmt);
    return success;
}

std::vector<OfflineMsg> OfflineDBManager::GetPendingMessages(int batchSize) {
    std::lock_guard<std::mutex> lock(dbMutex_);
    std::vector<OfflineMsg> msgs;
    if (!db_) return msgs;

    // 按 id 升序排列，保证先失败的消息先重发 (FIFO)
    const char* sqlSelect = "SELECT id, topic, payload, qos, retain FROM mqtt_offline_msgs ORDER BY id ASC LIMIT ?;";
    sqlite3_stmt* stmt = nullptr;

    if (sqlite3_prepare_v2(db_, sqlSelect, -1, &stmt, nullptr) != SQLITE_OK) {
        std::cerr << "[OfflineDB] Failed to prepare select: " << sqlite3_errmsg(db_) << std::endl;
        return msgs;
    }

    sqlite3_bind_int(stmt, 1, batchSize);

    // 循环提取数据
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        OfflineMsg msg;
        msg.id = sqlite3_column_int(stmt, 0);
        msg.topic = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
        
        const char* payloadData = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 2));
        int payloadLen = sqlite3_column_bytes(stmt, 2);
        msg.payload = std::string(payloadData, payloadLen);
        
        msg.qos = sqlite3_column_int(stmt, 3);
        msg.retain = sqlite3_column_int(stmt, 4) != 0;

        msgs.push_back(std::move(msg));
    }

    sqlite3_finalize(stmt);
    return msgs;
}

bool OfflineDBManager::DeleteMessage(int id) {
    std::lock_guard<std::mutex> lock(dbMutex_);
    if (!db_) return false;

    const char* sqlDelete = "DELETE FROM mqtt_offline_msgs WHERE id = ?;";
    sqlite3_stmt* stmt = nullptr;

    if (sqlite3_prepare_v2(db_, sqlDelete, -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }

    sqlite3_bind_int(stmt, 1, id);
    bool success = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return success;
}

bool OfflineDBManager::PruneOldMessages(int maxRecords) {
    std::lock_guard<std::mutex> lock(dbMutex_);
    if (!db_) return false;

    // 保留最新的 maxRecords 条数据，删除其余旧数据
    const char* sqlPrune = 
        "DELETE FROM mqtt_offline_msgs WHERE id NOT IN "
        "(SELECT id FROM mqtt_offline_msgs ORDER BY id DESC LIMIT ?);";
    
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sqlPrune, -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }

    sqlite3_bind_int(stmt, 1, maxRecords);
    bool success = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    
    return success;
}
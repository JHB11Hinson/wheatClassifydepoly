#!/bin/bash

PROJECT_DIR="/root/wheatCore"
LOG_DIR="/root/log"
MDNS_SVC="avahi-daemon"
MQTT_SVC="mosquitto"

mkdir -p "${LOG_DIR}/mediamtx"
mkdir -p "${LOG_DIR}/wheat_ffmpeg"
mkdir -p "${LOG_DIR}/wheat_core"

MEDIAMTX_LOG="${LOG_DIR}/mediamtx/mediamtx.log"
FFMPEG_LOG="${LOG_DIR}/wheat_ffmpeg/ffmpeg.log"
SAMPLE_LOG="${LOG_DIR}/wheat_core/wheat_core.log"

# 日志最大限制为 10MB
MAX_LOG_SIZE=10485760 

# PID 跟踪
PID_MEDIAMTX=0
PID_FFMPEG=0
PID_SAMPLE=0

source /usr/local/Ascend/ascend-toolkit/set_env.sh
source /usr/local/Ascend/mxVision/set_env.sh

# 检查系统服务
if ! systemctl is-active --quiet ${MQTT_SVC}; then
    sudo systemctl start ${MQTT_SVC}
fi

if ! systemctl is-active --quiet ${MDNS_SVC}; then
    sudo systemctl start ${MDNS_SVC}
fi

start_mediamtx() {
    echo "[$(date)] 启动 mediamtx..." >> $MEDIAMTX_LOG
    cd ${PROJECT_DIR}
    ./mediamtx >> $MEDIAMTX_LOG 2>&1 &
    PID_MEDIAMTX=$!
}

start_ffmpeg() {
    echo "[$(date)]   ffmpeg 启动推流..." >> $FFMPEG_LOG
    
    ffmpeg -re -stream_loop -1 -i "${PROJECT_DIR}/test_video.mp4" \
        -c:v copy -f rtsp \
        rtsp://127.0.0.1:8554/mystream >> $FFMPEG_LOG 2>&1 &
    
    # 如果是要使用真实画面推流
    # ffmpeg -f v4l2 -framerate 15 -video_size 640x480 -i /dev/video0 \
    #    -c:v libx264 -preset ultrafast -tune zerolatency -f rtsp \
    #    rtsp://192.168.137.100:8554/mystream >> $FFMPEG_LOG 2>&1 &
        
    PID_FFMPEG=$!
}

start_sample() {
    echo "[$(date)] 启动推理主程序..." >> $SAMPLE_LOG
    cd ${PROJECT_DIR}
    ./sample >> $SAMPLE_LOG 2>&1 &
    PID_SAMPLE=$!
}

# 日志防爆清理
rotate_logs_if_needed() {
    for log_file in "$MEDIAMTX_LOG" "$FFMPEG_LOG" "$SAMPLE_LOG"; do
        if [ -f "$log_file" ]; then
            # 获取文件大小
            size=$(stat -c%s "$log_file" 2>/dev/null)
            if [ -n "$size" ] && [ "$size" -gt "$MAX_LOG_SIZE" ]; then
                echo "[$(date)] 日志 $log_file 超过 10MB，执行清理..."
                # 将最后 5000 行写入临时文件
                tail -n 5000 "$log_file" > "${log_file}.tmp"
                cat "${log_file}.tmp" > "$log_file"
                rm -f "${log_file}.tmp"
            fi
        fi
    done
}

echo "[$(date)] === 边缘节点服务启动 ==="

start_mediamtx
sleep 2
start_ffmpeg
sleep 2
start_sample

echo "[$(date)] === 服务已全部拉起，进入守护 ==="

cleanup() {
    echo "[$(date)] 收到终止信号，清理资源..."
    kill $PID_SAMPLE $PID_FFMPEG $PID_MEDIAMTX 2>/dev/null
    exit 0
}

# 捕获退出信号
trap cleanup SIGINT SIGTERM

# 守护循环
while true; do
    # 检查 mediamtx
    if ! kill -0 $PID_MEDIAMTX 2>/dev/null; then
        echo "[$(date)] 警告: mediamtx 崩溃，正在重启..." >> $MEDIAMTX_LOG
        start_mediamtx
    fi
    
    # 检查 ffmpeg
    if ! kill -0 $PID_FFMPEG 2>/dev/null; then
        echo "[$(date)] 警告: ffmpeg 崩溃，正在重启..." >> $FFMPEG_LOG
        start_ffmpeg
    fi
    
    # 检查 sample
    if ! kill -0 $PID_SAMPLE 2>/dev/null; then
        echo "[$(date)] 警告: sample 崩溃，正在重启..." >> $SAMPLE_LOG
        start_sample
    fi
    
    # 检查并清理日志
    rotate_logs_if_needed
    
    # 休眠 10 秒后再次检查
    sleep 10
done
@echo off
title MQTT-Firebase Gateway Bridge
echo ===================================================
echo Khoi dong Gateway ket noi MQTT HiveMQ voi Firebase...
echo ===================================================

:: Di chuyển vào thư mục gateway
cd gateway

:: Chạy script bridge.js
node bridge.js

:: Dừng màn hình console để xem lỗi nếu ứng dụng đột ngột thoát
pause
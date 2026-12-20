#include "mainserver.h"
#include "global.h"
#include "ESPNow.h"
#include "Protocol.h"
#include "WiFiManager.h"

#include <ArduinoJson.h>
#include <WiFi.h>
#include <stdlib.h>
#include <math.h>
#include <ctype.h>
#include <string.h>
#include <stdint.h>

// =====================================================
// DASHBOARD HTML
// =====================================================

static const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="vi">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Smart Flood Monitoring</title>
<style>
* { box-sizing: border-box; font-family: Arial, sans-serif; }
body { margin: 0; background: #f1f5f9; color: #0f172a; }
header { background: #0f172a; color: white; padding: 15px 22px; }
.header-content { max-width: 1100px; margin: auto; }
header h2 { margin: 0; font-size: 19px; }
header p { margin: 5px 0 0; font-size: 12px; color: #cbd5e1; }
.container { max-width: 1100px; margin: auto; padding: 14px; }
.layout { display: grid; grid-template-columns: minmax(0, 1fr) 330px; gap: 14px; align-items: start; }
.monitor, .config { display: flex; flex-direction: column; gap: 12px; min-width: 0; }
.card { background: white; border-radius: 12px; padding: 16px; box-shadow: 0 2px 8px #0000000a; }
.card-title { font-size: 13px; font-weight: bold; color: #64748b; margin: 0 0 13px; }
.status { display: inline-block; padding: 7px 12px; border-radius: 20px; font-size: 12px; font-weight: bold; background: #e2e8f0; }
.NORMAL { background: #dcfce7; color: #166534; }
.DRY { background: #fef3c7; color: #92400e; }
.WARNING { background: #ffedd5; color: #c2410c; }
.DANGER, .SENSOR_ERROR, .OFFLINE { background: #fee2e2; color: #b91c1c; }
.PENDING { background: #fef3c7; color: #92400e; }
.PUMP_ON { background: #dcfce7; color: #166534; }
.PUMP_OFF { background: #e2e8f0; color: #334155; }
.connection-row { display: flex; align-items: center; justify-content: space-between; gap: 10px; flex-wrap: wrap; }
.last-update { color: #64748b; font-size: 11px; }
.metric-grid { display: grid; grid-template-columns: repeat(2, 1fr); gap: 12px; }
.metric-value { font-size: 30px; font-weight: bold; margin-top: 8px; }
.unit { font-size: 13px; font-weight: normal; color: #64748b; }
.alarm-levels { display: grid; grid-template-columns: repeat(4, 1fr); gap: 7px; margin-top: 15px; }
.alarm-item { background: #f8fafc; padding: 10px 4px; border-radius: 8px; text-align: center; }
.alarm-item b { display: block; font-size: 11px; margin-bottom: 5px; }
.alarm-item small { font-size: 10px; color: #64748b; }
.config-header { display: flex; align-items: center; gap: 10px; margin-bottom: 15px; }
.config-icon { width: 38px; height: 38px; display: flex; align-items: center; justify-content: center; border-radius: 9px; background: #dbeafe; color: #2563eb; font-size: 20px; flex-shrink: 0; }
.config-header h3 { margin: 0; font-size: 15px; }
.config-header p { margin: 4px 0 0; font-size: 11px; color: #64748b; }
label { display: block; font-size: 12px; font-weight: bold; color: #475569; }
input { width: 100%; padding: 12px; border: 1px solid #cbd5e1; border-radius: 8px; font-size: 15px; margin: 8px 0 12px; outline: none; }
input:focus { border-color: #2563eb; }
button { border: none; border-radius: 8px; background: #2563eb; color: white; padding: 12px; cursor: pointer; font-size: 13px; font-weight: bold; }
button:hover:not(:disabled) { background: #1d4ed8; }
button:disabled { opacity: .45; cursor: not-allowed; }
.full-button { width: 100%; }
.secondary-button { color: #2563eb; background: #eff6ff; }
.secondary-button:hover:not(:disabled) { background: #dbeafe; }
#tankMessage, #wifiMessage, #pumpMessage { font-size: 12px; line-height: 1.5; margin-top: 10px; }
.config-note { background: #f8fafc; border-radius: 8px; padding: 10px; color: #64748b; font-size: 11px; line-height: 1.5; margin-top: 12px; }
.pump-status-box { background: #f8fafc; border-radius: 9px; padding: 13px; margin-bottom: 14px; }
.pump-status-row { display: flex; justify-content: space-between; align-items: center; gap: 10px; font-size: 12px; font-weight: bold; }
.pump-detail { margin-top: 9px; color: #64748b; font-size: 12px; line-height: 1.5; }
.pump-mode-actions { display: grid; grid-template-columns: 1fr 1fr; gap: 10px; margin-bottom: 10px; }
.pump-mode-button { width: 100%; background: #e2e8f0; color: #334155; }
.pump-mode-button.active { background: #2563eb; color: white; }
.pump-actions { display: grid; grid-template-columns: 1fr 1fr; gap: 10px; }
.pump-actions button { width: 100%; padding: 13px 8px; font-size: 12px; }
.pump-on-button { background: #16a34a; }
.pump-on-button:hover:not(:disabled) { background: #15803d; }
.pump-off-button { background: #dc2626; }
.pump-off-button:hover:not(:disabled) { background: #b91c1c; }
.wifi-status { background: #f8fafc; border-radius: 9px; padding: 12px; margin-bottom: 13px; }
.wifi-status-row { display: flex; align-items: center; justify-content: space-between; gap: 8px; }
.wifi-name { font-size: 13px; font-weight: bold; word-break: break-word; }
.wifi-detail { font-size: 11px; color: #64748b; margin-top: 5px; line-height: 1.5; }
.network-list { display: flex; flex-direction: column; gap: 7px; margin-top: 12px; max-height: 220px; overflow-y: auto; }
.network-item { width: 100%; text-align: left; display: flex; align-items: center; justify-content: space-between; gap: 8px; padding: 11px; border: 1px solid #e2e8f0; border-radius: 8px; color: #0f172a; background: white; }
.network-item:hover:not(:disabled) { background: #eff6ff; border-color: #2563eb; }
.network-name { font-size: 12px; font-weight: bold; overflow-wrap: anywhere; }
.network-info { color: #64748b; font-size: 10px; margin-top: 4px; }
.network-right { text-align: right; flex-shrink: 0; }
.selected-network { padding: 10px; border-radius: 8px; background: #eff6ff; color: #1d4ed8; font-size: 12px; margin-bottom: 12px; }
.hidden { display: none; }
@media(max-width: 760px) {
    .layout { grid-template-columns: 1fr; grid-template-areas: "config" "monitor"; }
    .config { grid-area: config; }
    .monitor { grid-area: monitor; }
    .network-list { max-height: 250px; }
}
@media(max-width: 400px) {
    .alarm-levels { grid-template-columns: repeat(2, 1fr); }
    .pump-actions { grid-template-columns: 1fr; }
    .pump-mode-actions { grid-template-columns: 1fr 1fr; }
    header h2 { font-size: 16px; }
}
</style>
</head>
<body>
<header>
    <div class="header-content">
        <h2>SMART FLOOD MONITORING</h2>
        <p>ESP32 Wireless Water Monitoring System</p>
    </div>
</header>
<div class="container">
    <div class="layout">
        <section class="monitor">
            <div class="card">
                <h3 class="card-title">TRẠNG THÁI HỆ THỐNG</h3>
                <div class="connection-row">
                    <span id="connection" class="status SENSOR_ERROR">Đang kết nối...</span>
                    <span id="lastUpdate" class="last-update">Chưa nhận dữ liệu</span>
                </div>
            </div>
            <div class="metric-grid">
                <div class="card">
                    <h3 class="card-title">MỰC NƯỚC</h3>
                    <div class="metric-value"><span id="waterLevel">--</span> <span class="unit">cm</span></div>
                </div>
                <div class="card">
                    <h3 class="card-title">KHOẢNG CÁCH CẢM BIẾN</h3>
                    <div class="metric-value"><span id="distance">--</span> <span class="unit">cm</span></div>
                </div>
            </div>
            <div class="card">
                <h3 class="card-title">MỨC CẢNH BÁO</h3>
                <span id="alarm" class="status SENSOR_ERROR">SENSOR_ERROR</span>
                <div class="alarm-levels">
                    <div class="alarm-item"><b>Dry</b><small>≤ 5%</small></div>
                    <div class="alarm-item"><b>Normal</b><small>&gt; 5–60%</small></div>
                    <div class="alarm-item"><b>Warning</b><small>&gt; 60–&lt; 85%</small></div>
                    <div class="alarm-item"><b>Danger</b><small>≥ 85%</small></div>
                </div>
            </div>
        </section>

        <section class="config">
            <!-- TANK CONFIGURATION -->
            <div class="card">
                <div class="config-header">
                    <div class="config-icon">&#9881;</div>
                    <div><h3>Cấu hình bể nước</h3><p>Chiều cao bể</p></div>
                </div>
                <label for="tankHeight">CHIỀU CAO BỂ (CM)</label>
                <input id="tankHeight" type="number" min="5" max="500" step="0.1" placeholder="Nhập chiều cao bể">
                <button id="tankButton" class="full-button" onclick="saveTankConfig()">LƯU VÀ GỬI CẤU HÌNH</button>
                <div id="tankMessage"></div>
            </div>

            <!-- PUMP CONTROL -->
            <div class="card">
                <div class="config-header">
                    <div class="config-icon">&#9889;</div>
                    <div><h3>Điều khiển máy bơm</h3><p>Điều khiển bơm qua ESP-NOW</p></div>
                </div>
                <div class="pump-status-box">
                    <div class="pump-status-row">
                        <span>TRẠNG THÁI MÁY BƠM</span>
                        <span id="pumpStatus" class="status OFFLINE">UNKNOWN</span>
                    </div>
                    <div class="pump-detail" id="pumpMode">Chế độ: --</div>
                    <div class="pump-detail" id="pumpReason">Đang chờ trạng thái từ Sensor Node...</div>
                    <div class="pump-detail" id="pumpLevel">Mực nước: --</div>
                    <div class="pump-detail" id="pumpRuntime">Thời gian chạy: --</div>
                </div>
                <div class="pump-mode-actions">
                    <button id="pumpAutoButton" class="pump-mode-button" onclick="setPumpMode('AUTO')" disabled>AUTO</button>
                    <button id="pumpManualButton" class="pump-mode-button" onclick="setPumpMode('MANUAL')" disabled>MANUAL</button>
                </div>
                <div class="pump-actions">
                    <button id="pumpOnButton" class="pump-on-button" onclick="setPumpState(true)" disabled>BẬT MÁY BƠM</button>
                    <button id="pumpOffButton" class="pump-off-button" onclick="setPumpState(false)" disabled>TẮT MÁY BƠM</button>
                </div>
                <div id="pumpMessage">Đang chờ kết nối Sensor Node.</div>
                <div class="config-note">
                    AUTO: tự bật ở 85% và tự tắt ở 60%. MANUAL: điều khiển bằng hai nút bật/tắt.
                    Các bảo vệ cảm biến, chống chạy khô, Emergency Stop và giới hạn thời gian luôn có hiệu lực.
                </div>
            </div>

            <!-- WIFI CONFIGURATION -->
            <div class="card">
                <div class="config-header">
                    <div class="config-icon">&#128732;</div>
                    <div><h3>Cấu hình Wi-Fi</h3><p>Kết nối Internet cho Gateway</p></div>
                </div>
                <div class="wifi-status">
                    <div class="wifi-status-row">
                        <span class="wifi-name" id="currentWifi">Chưa kết nối Wi-Fi</span>
                        <span class="status SENSOR_ERROR" id="wifiBadge">OFFLINE</span>
                    </div>
                    <div class="wifi-detail" id="wifiDetails">Trạng thái kết nối router.</div>
                    <div class="wifi-detail" id="gatewayApDetails">SoftAP YoloUNO đang được khởi tạo...</div>
                </div>
                <button id="scanButton" class="full-button secondary-button" onclick="scanWifi()"><span id="scanText">QUÉT MẠNG WI-FI</span></button>
                <div id="scanMessage" class="wifi-detail"></div>
                <div id="networkList" class="network-list"></div>
                <div id="connectPanel" class="hidden">
                    <div id="selectedNetwork" class="selected-network"></div>
                    <label for="wifiPassword">MẬT KHẨU WI-FI</label>
                    <input id="wifiPassword" type="password" maxlength="64" placeholder="Nhập mật khẩu Wi-Fi">
                    <button id="connectButton" class="full-button" onclick="connectWifi()">KẾT NỐI WI-FI</button>
                </div>
                <div id="wifiMessage"></div>
                <div class="config-note">
                    <b>SoftAP / ESP-NOW Channel:</b> <span id="espnowChannel">--</span><br>
                    YoloUNO tự đồng bộ channel của SoftAP và ESP-NOW theo router sau khi STA kết nối.
                    Khi router đổi channel, kết nối ESP-NOW có thể gián đoạn ngắn trong quá trình đồng bộ lại.
                    Mạng SoftAP do YoloUNO phát được hiển thị riêng và không nằm trong danh sách scan router.
                </div>
            </div>
        </section>
    </div>
</div>

<script>
// =====================================================
// COMMON HELPERS
// =====================================================
const delay = ms => new Promise(resolve => setTimeout(resolve, ms));

async function getJson(url, options = {}) {
    const response = await fetch(url, { cache: "no-store", ...options });
    let result = {};
    try { result = await response.json(); } catch (_) { result = {}; }
    if (!response.ok) {
        throw new Error(result.message || ("HTTP " + response.status));
    }
    return result;
}

// =====================================================
// DASHBOARD UPDATE
// =====================================================
let dashboardUpdating = false;

async function updateDashboard() {
    if (dashboardUpdating) return;
    dashboardUpdating = true;

    try {
        const data = await getJson("/api/state");

        document.getElementById("waterLevel").textContent =
            data.valid ? Number(data.waterLevel).toFixed(1) : "--";
        document.getElementById("distance").textContent =
            data.valid ? Number(data.distance).toFixed(1) : "--";

        const tankInput = document.getElementById("tankHeight");
        if (document.activeElement !== tankInput && !tankInput.dataset.initialized) {
            tankInput.value = Number(data.tankHeight).toFixed(1);
            tankInput.dataset.initialized = "true";
        }

        const connection = document.getElementById("connection");
        connection.textContent = data.connected ? "ESP-NOW CONNECTED" : "SENSOR DISCONNECTED";
        connection.className = "status " + (data.connected ? "NORMAL" : "SENSOR_ERROR");

        const alarm = document.getElementById("alarm");
        alarm.textContent = data.alarm || "SENSOR_ERROR";
        alarm.className = "status " + (data.alarm || "SENSOR_ERROR");

        document.getElementById("lastUpdate").textContent =
            data.ageSeconds >= 0 ? "Cập nhật " + data.ageSeconds + " giây trước" : "Chưa nhận dữ liệu";

        updatePumpUI(data.pump || {}, data.connected);
    } catch (error) {
        console.error("[DASHBOARD]", error);
        document.getElementById("connection").textContent = "WEB SERVER ERROR";
        updatePumpUI({}, false);
    } finally {
        dashboardUpdating = false;
    }
}

// =====================================================
// PUMP UI
// =====================================================
let latestPumpState = {};
let latestSensorConnected = false;
let pumpOnRequestInProgress = false;
let pumpOffRequestInProgress = false;
let pumpOnSuperseded = false;
let pumpModeRequestInProgress = false;

function updatePumpUI(pump, sensorConnected) {
    latestPumpState = pump || {};
    latestSensorConnected = Boolean(sensorConnected);
    pump = latestPumpState;

    const status = document.getElementById("pumpStatus");
    const mode = document.getElementById("pumpMode");
    const reason = document.getElementById("pumpReason");
    const level = document.getElementById("pumpLevel");
    const runtime = document.getElementById("pumpRuntime");
    const onButton = document.getElementById("pumpOnButton");
    const offButton = document.getElementById("pumpOffButton");
    const autoButton = document.getElementById("pumpAutoButton");
    const manualButton = document.getElementById("pumpManualButton");

    const pumpOnline = Boolean(pump.known && pump.connected);
    const sensorLinkOnline = Boolean(sensorConnected);

    if (!pumpOnline) {
        status.textContent = "OFFLINE";
        status.className = "status OFFLINE";
        mode.textContent = "Chế độ: Chưa xác định";
        reason.textContent = sensorLinkOnline
            ? "Sensor Node còn truyền telemetry nhưng chưa có Pump Status mới."
            : "Sensor Node chưa kết nối.";
        level.textContent = "Mực nước: --";
        runtime.textContent = "Thời gian chạy: --";
        onButton.disabled = true;
        offButton.disabled = true;
        autoButton.disabled = true;
        manualButton.disabled = true;
        autoButton.classList.remove("active");
        manualButton.classList.remove("active");
        return;
    }

    if (pump.pending) {
        status.textContent = "PENDING";
        status.className = "status PENDING";
    } else if (pump.pumpOn) {
        status.textContent = "PUMP ON";
        status.className = "status PUMP_ON";
    } else {
        status.textContent = "PUMP OFF";
        status.className = "status PUMP_OFF";
    }

    mode.textContent = "Chế độ: " + (pump.mode || "UNKNOWN");
    reason.textContent = "Lý do: " + (pump.reason || "UNKNOWN");

    const waterPercent = Number(pump.waterLevelPercent);
    level.textContent = "Mực nước: " +
        (Number.isFinite(waterPercent) && waterPercent >= 0
            ? waterPercent.toFixed(1) + "%" : "Không hợp lệ");

    runtime.textContent = "Thời gian chạy: " +
        (Number.isFinite(Number(pump.runTimeMs))
            ? (Number(pump.runTimeMs) / 1000).toFixed(1) + " giây"
            : "--");

    const isManual = pump.mode === "MANUAL";
    const modeBusy = pump.pending || pumpModeRequestInProgress ||
        pumpOnRequestInProgress || pumpOffRequestInProgress;

    autoButton.disabled = !pumpOnline || modeBusy || pump.mode === "AUTO";
    manualButton.disabled = !pumpOnline || modeBusy || isManual;
    autoButton.classList.toggle("active", pump.mode === "AUTO");
    manualButton.classList.toggle("active", isManual);

    const canTurnOn = pumpOnline && isManual && !pump.pending &&
        pump.sensorValid && pump.sensorFresh &&
        !pump.emergencyStop && !pump.runtimeLockout &&
        Number.isFinite(waterPercent) && waterPercent > 5 &&
        !pumpOnRequestInProgress && !pumpOffRequestInProgress &&
        !pumpModeRequestInProgress;

    const canTurnOff = sensorLinkOnline && isManual &&
        (pump.pumpOn || pump.pending || !pumpOnline) &&
        !pumpOffRequestInProgress && !pumpModeRequestInProgress;

    onButton.disabled = !canTurnOn;
    offButton.disabled = !canTurnOff;

    if (pump.requestFailed) {
        document.getElementById("pumpMessage").textContent =
            "Không nhận được phản hồi xác nhận lệnh từ Sensor Node.";
    }
}

// =====================================================
// PUMP MODE CONTROL
// =====================================================
async function setPumpMode(targetMode) {
    targetMode = String(targetMode || "").toUpperCase();
    if (targetMode !== "AUTO" && targetMode !== "MANUAL") return;
    if (pumpModeRequestInProgress || pumpOnRequestInProgress || pumpOffRequestInProgress) return;

    const currentPump = latestPumpState || {};
    if (!currentPump.known || !currentPump.connected || currentPump.pending) return;
    if (currentPump.mode === targetMode) return;

    pumpModeRequestInProgress = true;
    const message = document.getElementById("pumpMessage");
    message.textContent = "Đang chuyển máy bơm sang chế độ " + targetMode + "...";
    message.style.color = "#64748b";
    updatePumpUI(latestPumpState, latestSensorConnected);

    try {
        const body = new URLSearchParams();
        body.append("mode", targetMode);
        const result = await getJson("/api/pump/mode", {
            method: "POST",
            headers: { "Content-Type": "application/x-www-form-urlencoded" },
            body: body.toString()
        });

        if (result.already) {
            message.textContent = "Máy bơm đã ở chế độ " + targetMode + ".";
            message.style.color = "#15803d";
            return;
        }

        const commandId = Number(result.commandId);
        let confirmed = false;

        for (let i = 0; i < 25; i++) {
            await delay(400);
            const data = await getJson("/api/state");
            const pump = data.pump || {};
            updatePumpUI(pump, data.connected);

            if (Number(pump.commandId) === commandId && pump.requestFailed) {
                message.textContent = "Không nhận được xác nhận chuyển chế độ từ Sensor Node.";
                message.style.color = "#dc2626";
                confirmed = true;
                break;
            }

            if (Number(pump.commandId) === commandId && pump.pending === false) {
                confirmed = true;
                if (pump.accepted && pump.mode === targetMode) {
                    message.textContent = "Sensor Node đã xác nhận chế độ " + targetMode + ".";
                    message.style.color = "#15803d";
                } else {
                    message.textContent = "Sensor Node từ chối lệnh chuyển chế độ: " +
                        (pump.reason || "Không rõ nguyên nhân.");
                    message.style.color = "#dc2626";
                }
                break;
            }
        }

        if (!confirmed) {
            message.textContent = "Chưa nhận được xác nhận chuyển chế độ. Kiểm tra ESP-NOW và Serial Monitor.";
            message.style.color = "#b45309";
        }
    } catch (error) {
        message.textContent = "Lỗi: " + error.message;
        message.style.color = "#dc2626";
    } finally {
        pumpModeRequestInProgress = false;
        updatePumpUI(latestPumpState, latestSensorConnected);
        await updateDashboard();
    }
}

// =====================================================
// MANUAL PUMP CONTROL
// =====================================================
async function setPumpState(turnOn) {
    if (!latestPumpState || latestPumpState.mode !== "MANUAL") {
        const message = document.getElementById("pumpMessage");
        message.textContent = "Hãy chuyển sang MANUAL trước khi bật/tắt thủ công.";
        message.style.color = "#b45309";
        return;
    }
    // Do not queue duplicate requests of the same direction. An OFF request
    // is intentionally allowed to run while an ON request is still pending.
    if (turnOn) {
        if (pumpOnRequestInProgress || pumpOffRequestInProgress) return;
        pumpOnRequestInProgress = true;
        pumpOnSuperseded = false;
    } else {
        if (pumpOffRequestInProgress) return;
        pumpOffRequestInProgress = true;
    }

    const message = document.getElementById("pumpMessage");
    message.textContent = turnOn
        ? "Đang gửi lệnh bật máy bơm..."
        : "Đang gửi lệnh tắt máy bơm ưu tiên...";
    message.style.color = "#64748b";
    updatePumpUI(latestPumpState, latestSensorConnected);

    try {
        const body = new URLSearchParams();
        body.append("state", turnOn ? "1" : "0");

        const result = await getJson("/api/pump", {
            method: "POST",
            headers: { "Content-Type": "application/x-www-form-urlencoded" },
            body: body.toString()
        });

        // Mark the older ON request superseded only after the Gateway
        // has accepted the priority OFF request.
        if (!turnOn && pumpOnRequestInProgress) {
            pumpOnSuperseded = true;
        }

        const commandId = Number(result.commandId);
        message.textContent = turnOn
            ? "Đã gửi lệnh bật. Đang chờ Sensor Node xác nhận..."
            : "Đã gửi lệnh tắt. Đang chờ Sensor Node xác nhận...";

        let confirmed = false;
        for (let i = 0; i < 20; i++) {
            await delay(400);

            if (turnOn && pumpOnSuperseded) {
                message.textContent =
                    "Yêu cầu bật đã được thay thế bởi yêu cầu tắt ưu tiên. Đang chờ kết quả lệnh tắt.";
                message.style.color = "#b45309";
                confirmed = true;
                break;
            }

            const data = await getJson("/api/state");
            const pump = data.pump || {};
            updatePumpUI(pump, data.connected);

            if (Number(pump.commandId) === commandId && pump.requestFailed) {
                confirmed = true;
                message.textContent = "Không nhận được phản hồi xác nhận lệnh từ Sensor Node.";
                message.style.color = "#dc2626";
                break;
            }

            if (Number(pump.commandId) === commandId && pump.pending === false) {
                confirmed = true;
                if (pump.accepted) {
                    message.textContent = turnOn
                        ? "Sensor Node đã xác nhận bật máy bơm."
                        : "Sensor Node đã xác nhận tắt máy bơm.";
                    message.style.color = "#15803d";
                } else {
                    message.textContent = "Sensor Node từ chối lệnh: " +
                        (pump.reason || "Không rõ nguyên nhân.");
                    message.style.color = "#dc2626";
                }
                break;
            }
        }

        if (!confirmed) {
            message.textContent =
                "Chưa nhận được xác nhận. Kiểm tra kết nối ESP-NOW và Serial Monitor.";
            message.style.color = "#b45309";
        }
    } catch (error) {
        message.textContent = "Lỗi: " + error.message;
        message.style.color = "#dc2626";
    } finally {
        if (turnOn) {
            pumpOnRequestInProgress = false;
            pumpOnSuperseded = false;
        } else {
            pumpOffRequestInProgress = false;
        }
        updatePumpUI(latestPumpState, latestSensorConnected);
        await updateDashboard();
    }
}

// =====================================================
// SAVE TANK CONFIGURATION
// =====================================================
async function saveTankConfig() {
    const input = document.getElementById("tankHeight");
    const message = document.getElementById("tankMessage");
    const button = document.getElementById("tankButton");
    const height = Number(input.value);

    if (!Number.isFinite(height) || height < 5 || height > 500) {
        message.textContent = "Chiều cao phải nằm trong khoảng 5–500 cm.";
        message.style.color = "#dc2626";
        return;
    }

    button.disabled = true;
    message.textContent = "Đang lưu cấu hình...";
    message.style.color = "#64748b";

    try {
        const body = new URLSearchParams();
        body.append("height", height);
        const result = await getJson("/api/config", {
            method: "POST",
            headers: { "Content-Type": "application/x-www-form-urlencoded" },
            body: body.toString()
        });

        input.value = height.toFixed(1);
        input.dataset.initialized = "true";
        message.textContent = result.message || "Đã gửi cấu hình.";
        message.style.color = "#15803d";
        await updateDashboard();
    } catch (error) {
        message.textContent = "Lỗi: " + error.message;
        message.style.color = "#dc2626";
    } finally {
        button.disabled = false;
    }
}

// =====================================================
// WIFI STATUS
// =====================================================
async function updateWifiStatus() {
    try {
        const data = await getJson("/api/wifi/status");
        const badge = document.getElementById("wifiBadge");
        const currentWifi = document.getElementById("currentWifi");
        const details = document.getElementById("wifiDetails");
        const apDetails = document.getElementById("gatewayApDetails");

        document.getElementById("espnowChannel").textContent = data.channel > 0 ? data.channel : "--";
        apDetails.textContent = "SoftAP YoloUNO: " + (data.apSSID || "FloodMonitor_Gateway") +
            " | IP: " + (data.apIP || "192.168.4.1") +
            " | Channel: " + (data.apChannel || data.channel || "--") +
            " | Clients: " + (data.apClients ?? "--");

        if (data.connected) {
            currentWifi.textContent = data.ssid || "Connected";
            badge.textContent = "CONNECTED";
            badge.className = "status NORMAL";
            details.textContent = "IP: " + data.ip + " | RSSI: " + data.rssi + " dBm | Channel: " + data.channel;
        } else {
            currentWifi.textContent = "Chưa kết nối Wi-Fi router";
            badge.textContent = "OFFLINE";
            badge.className = "status SENSOR_ERROR";
            details.textContent = data.message || "Chưa kết nối router.";
        }
    } catch (error) {
        console.error("[WIFI STATUS]", error);
    }
}

// =====================================================
// WIFI SCAN
// =====================================================
async function scanWifi() {
    const button = document.getElementById("scanButton");
    const scanText = document.getElementById("scanText");
    const scanMessage = document.getElementById("scanMessage");
    const networkList = document.getElementById("networkList");
    const connectPanel = document.getElementById("connectPanel");

    button.disabled = true;
    scanText.textContent = "ĐANG QUÉT...";
    scanMessage.textContent = "Đang tìm Wi-Fi xung quanh...";
    networkList.replaceChildren();
    connectPanel.classList.add("hidden");

    try {
        await getJson("/api/wifi/scan", { method: "POST" });
        let completed = false;

        for (let i = 0; i < 80; i++) {
            await delay(500);
            const result = await getJson("/api/wifi/scan-results");
            if (!result.scanning) {
                if (result.state === "FAILED") throw new Error(result.message || "Wi-Fi scan failed");
                renderNetworks(result.networks || []);
                completed = true;
                break;
            }
        }
        if (!completed) throw new Error("Wi-Fi scan timeout");
    } catch (error) {
        scanMessage.textContent = "Lỗi: " + error.message;
    } finally {
        button.disabled = false;
        scanText.textContent = "QUÉT MẠNG WI-FI";
    }
}

// =====================================================
// RENDER NETWORK LIST
// =====================================================
function renderNetworks(networks) {
    const list = document.getElementById("networkList");
    const scanMessage = document.getElementById("scanMessage");
    list.replaceChildren();

    if (!Array.isArray(networks) || networks.length === 0) {
        scanMessage.textContent = "Không tìm thấy router Wi-Fi xung quanh. SoftAP YoloUNO vẫn được giữ để truy cập WebServer.";
        return;
    }

    scanMessage.textContent = "Tìm thấy " + networks.length + " mạng Wi-Fi.";

    networks.forEach(network => {
        const button = document.createElement("button");
        button.type = "button";
        button.className = "network-item";

        const info = document.createElement("div");
        const name = document.createElement("div");
        name.className = "network-name";
        name.textContent = network.ssid || "Hidden network";

        const detail = document.createElement("div");
        detail.className = "network-info";
        detail.textContent = "Channel " + network.channel + " | " + network.rssi + " dBm";
        info.appendChild(name);
        info.appendChild(detail);

        const right = document.createElement("div");
        right.className = "network-right";
        const security = document.createElement("div");
        security.textContent = network.secured ? "🔒" : "OPEN";
        const compatibility = document.createElement("div");
        compatibility.className = "network-info";
        compatibility.textContent = "2.4 GHz";
        right.appendChild(security);
        right.appendChild(compatibility);

        button.appendChild(info);
        button.appendChild(right);
        button.addEventListener("click", () => selectNetwork(network));
        list.appendChild(button);
    });
}

// =====================================================
// SELECT WIFI NETWORK
// =====================================================
let selectedSSID = "";
let selectedChannel = 0;

function selectNetwork(network) {
    selectedSSID = network.ssid || "";
    selectedChannel = Number(network.channel) || 0;

    document.getElementById("selectedNetwork").textContent = selectedSSID + " | Channel " + selectedChannel;
    document.getElementById("connectPanel").classList.remove("hidden");
    document.getElementById("wifiPassword").value = "";
    document.getElementById("wifiMessage").textContent = "";
    document.getElementById("wifiPassword").focus();
}

// =====================================================
// CONNECT WIFI
// =====================================================
async function connectWifi() {
    if (!selectedSSID || selectedChannel < 1 || selectedChannel > 13) return;

    const password = document.getElementById("wifiPassword").value;
    const message = document.getElementById("wifiMessage");
    const button = document.getElementById("connectButton");

    button.disabled = true;
    button.textContent = "ĐANG KẾT NỐI...";
    message.textContent = "Gateway đang kết nối vào router...";
    message.style.color = "#64748b";

    try {
        const body = new URLSearchParams();
        body.append("ssid", selectedSSID);
        body.append("password", password);
        body.append("channel", selectedChannel);

        await getJson("/api/wifi/connect", {
            method: "POST",
            headers: { "Content-Type": "application/x-www-form-urlencoded" },
            body: body.toString()
        });

        document.getElementById("wifiPassword").value = "";
        let connected = false;

        for (let i = 0; i < 25; i++) {
            await delay(1000);
            await updateWifiStatus();
            const status = await getJson("/api/wifi/status");

            if (status.connected && status.ssid === selectedSSID) {
                connected = true;
                break;
            }
            if (status.state === "FAILED" || status.state === "CHANNEL_MISMATCH") {
                throw new Error(status.message || status.state);
            }
        }

        if (connected) {
            message.textContent = "Kết nối Wi-Fi thành công!";
            message.style.color = "#15803d";
        } else {
            message.textContent = "Hết thời gian chờ kết nối Wi-Fi.";
            message.style.color = "#b45309";
        }
    } catch (error) {
        message.textContent = "Lỗi: " + error.message;
        message.style.color = "#dc2626";
    } finally {
        button.disabled = false;
        button.textContent = "KẾT NỐI WI-FI";
    }
}

// =====================================================
// START
// =====================================================
updateDashboard();
updateWifiStatus();
setInterval(updateDashboard, 1000);
setInterval(updateWifiStatus, 3000);
</script>
</body>
</html>
)rawliteral";

// =====================================================
// SEND JSON ERROR
// =====================================================

static void sendJsonError(int statusCode, const char *message)
{
    StaticJsonDocument<256> doc;
    doc["ok"] = false;
    doc["message"] = message;

    String json;
    serializeJson(doc, json);

    server.send(
        statusCode,
        "application/json; charset=utf-8",
        json
    );
}

// =====================================================
// WIFI STATE NAME
// =====================================================

static const char *getWifiStateText(WifiManagerState state)
{
    switch (state) {
        case WIFI_MGR_SCANNING:         return "SCANNING";
        case WIFI_MGR_CONNECTING:       return "CONNECTING";
        case WIFI_MGR_CONNECTED:        return "CONNECTED";
        case WIFI_MGR_FAILED:           return "FAILED";
        case WIFI_MGR_CHANNEL_MISMATCH: return "CHANNEL_MISMATCH";
        default:                        return "IDLE";
    }
}

// =====================================================
// HANDLE ROOT
// =====================================================

static void handleRoot()
{
    server.sendHeader("Cache-Control", "no-store");
    server.send_P(
        200,
        "text/html; charset=utf-8",
        INDEX_HTML
    );
}

// =====================================================
// API: GET SENSOR AND PUMP STATE
// =====================================================

static void handleState()
{
    const SystemState state = getSystemStateSnapshot();
    const PumpGatewayStatus pump = getPumpGatewayStatus();
    const uint32_t now = millis();

    const bool sensorFresh =
        state.lastUpdateMs != 0 &&
        static_cast<uint32_t>(now - state.lastUpdateMs) <= SENSOR_TIMEOUT_MS;

    const bool sensorValid = state.sensorValid &&
        state.espNowConnected && sensorFresh;

    StaticJsonDocument<1024> doc;

    // Sensor telemetry state.
    doc["valid"] = sensorValid;
    doc["connected"] = state.espNowConnected;
    doc["distance"] = state.distanceCm;
    doc["waterLevel"] = state.waterLevelCm;
    doc["tankHeight"] = state.tankHeightCm;
    doc["alarm"] = sensorValid
        ? getAlarmText(state.alarmLevel)
        : "SENSOR_ERROR";
    doc["sequence"] = state.sequence;
    doc["ageSeconds"] = state.lastUpdateMs == 0
        ? -1
        : static_cast<int32_t>((now - state.lastUpdateMs) / 1000UL);

    // Pump status is tracked independently from the sensor telemetry link.
    JsonObject pumpJson = doc.createNestedObject("pump");
    pumpJson["known"] = pump.known;
    pumpJson["connected"] = pump.connected;
    pumpJson["pumpOn"] = pump.pumpOn;
    pumpJson["pending"] = pump.pending;
    pumpJson["requestFailed"] = pump.requestFailed;
    pumpJson["accepted"] = pump.lastCommandAccepted;
    pumpJson["sensorValid"] = pump.sensorValid && sensorValid;
    pumpJson["sensorFresh"] = pump.sensorFresh && sensorFresh && state.espNowConnected;
    pumpJson["emergencyStop"] = pump.emergencyStop;
    pumpJson["runtimeLockout"] = pump.runtimeLockout;
    pumpJson["mode"] = pumpModeText(pump.mode);
    pumpJson["reason"] = pumpReasonText(pump.reason);
    pumpJson["waterLevelPercent"] = isfinite(pump.waterLevelPercent)
        ? pump.waterLevelPercent
        : -1.0f;
    pumpJson["runTimeMs"] = pump.runTimeMs;
    pumpJson["commandId"] = pump.commandId;
    pumpJson["lastUpdateMs"] = pump.lastUpdateMs;

    String json;
    serializeJson(doc, json);

    server.sendHeader("Cache-Control", "no-store");
    server.send(
        200,
        "application/json; charset=utf-8",
        json
    );
}

// =====================================================
// API: POST TANK CONFIG
// =====================================================

static void handleConfig()
{
    if (!server.hasArg("height")) {
        sendJsonError(400, "Missing height");
        return;
    }

    const String input = server.arg("height");
    const char *start = input.c_str();
    char *end = nullptr;
    const float height = strtof(start, &end);

    while (end != nullptr && *end != '\0' &&
           isspace(static_cast<unsigned char>(*end))) {
        ++end;
    }

    if (end == start || end == nullptr || *end != '\0' ||
        !isfinite(height) ||
        height < MIN_TANK_HEIGHT ||
        height > MAX_TANK_HEIGHT) {
        sendJsonError(400, "Invalid tank height");
        return;
    }

    if (configQueue == nullptr) {
        sendJsonError(503, "Config queue unavailable");
        return;
    }

    SystemState previousState = {};
    portENTER_CRITICAL(&stateMux);
    previousState = systemState;
    portEXIT_CRITICAL(&stateMux);

    const float previousHeight = preferences.getFloat(
        "tank_h",
        DEFAULT_TANK_HEIGHT
    );

    const size_t written = preferences.putFloat("tank_h", height);
    if (written != sizeof(float)) {
        sendJsonError(500, "Failed to save NVS");
        return;
    }

    const bool measurementFresh =
        previousState.sensorValid &&
        previousState.lastUpdateMs != 0 &&
        static_cast<uint32_t>(millis() - previousState.lastUpdateMs) <= SENSOR_TIMEOUT_MS;

    portENTER_CRITICAL(&stateMux);
    systemState.tankHeightCm = height;

    if (measurementFresh &&
        isfinite(previousState.distanceCm) &&
        previousState.distanceCm >= 0.0f &&
        previousState.distanceCm <= height) {
        systemState.distanceCm = previousState.distanceCm;
        systemState.waterLevelCm = height - previousState.distanceCm;
        systemState.sensorValid = true;
        systemState.alarmLevel = calculateAlarmLevel(systemState.waterLevelCm, height);
    } else {
        systemState.sensorValid = false;
        systemState.alarmLevel = ALARM_SENSOR_ERROR;
    }
    portEXIT_CRITICAL(&stateMux);

    // Only enqueue here. ESPNowTask performs esp_now_send().
    if (!requestTankConfig(height)) {
        preferences.putFloat("tank_h", previousHeight);
        portENTER_CRITICAL(&stateMux);
        systemState = previousState;
        portEXIT_CRITICAL(&stateMux);
        sendJsonError(503, "Cannot enqueue configuration");
        return;
    }

    Serial.printf("[WEB] Tank height updated: %.1f cm\n", height);

    StaticJsonDocument<192> doc;
    doc["ok"] = true;
    doc["status"] = "PENDING";
    doc["height"] = height;
    doc["message"] = "Đã lưu cấu hình và đưa vào hàng đợi gửi ESP-NOW.";

    String json;
    serializeJson(doc, json);
    server.sendHeader("Cache-Control", "no-store");
    server.send(202, "application/json; charset=utf-8", json);
}

// =====================================================
// API: POST MANUAL PUMP CONTROL
// =====================================================

static void handlePumpControl()
{
    if (!server.hasArg("state")) {
        sendJsonError(400, "Missing pump state");
        return;
    }

    const String stateArg = server.arg("state");
    if (stateArg != "0" && stateArg != "1") {
        sendJsonError(400, "Pump state must be 0 or 1");
        return;
    }

    const bool turnOn = (stateArg == "1");
    const SystemState sensor = getSystemStateSnapshot();
    const PumpGatewayStatus pump = getPumpGatewayStatus();

    // A fresh sensor telemetry link or PumpStatus heartbeat is enough to
    // attempt a safety STOP. Turning ON requires both data and pump status.
    const bool pumpStatusOnline = pump.known && pump.connected;
    if (!sensor.espNowConnected && !pumpStatusOnline) {
        sendJsonError(503, "Sensor Node is not connected");
        return;
    }

    if (!pumpStatusOnline) {
        sendJsonError(503, "Sensor Node pump status is unavailable");
        return;
    }

    if (pump.mode != PUMP_MODE_MANUAL) {
        sendJsonError(409, "Pump is not in MANUAL mode");
        return;
    }

    if (turnOn) {
        if (!sensor.espNowConnected || !pumpStatusOnline) {
            sendJsonError(503, "Sensor telemetry or pump status is unavailable");
            return;
        }

        // Do not queue another ON while any pump command is unresolved.
        // OFF is deliberately exempt so that STOP can supersede a pending ON.
        if (pump.pending) {
            sendJsonError(409, "A pump command is already pending");
            return;
        }

        const uint32_t now = millis();
        const bool sensorFresh =
            sensor.sensorValid &&
            sensor.lastUpdateMs != 0 &&
            static_cast<uint32_t>(now - sensor.lastUpdateMs) <= SENSOR_TIMEOUT_MS;

        if (!sensorFresh || !pump.sensorValid || !pump.sensorFresh) {
            sendJsonError(409, "Cannot turn on pump: sensor invalid or stale");
            return;
        }
        if (pump.emergencyStop) {
            sendJsonError(409, "Emergency stop is active");
            return;
        }
        if (pump.runtimeLockout) {
            sendJsonError(409, "Pump runtime lockout is active");
            return;
        }
        if (!isfinite(pump.waterLevelPercent) || pump.waterLevelPercent <= 5.0f) {
            sendJsonError(409, "Water level is too low for pump operation");
            return;
        }
    }

    // requestPumpState(false, ...) must enqueue a priority STOP even when
    // an ON command is pending. The ESPNow task remains responsible for send.
    uint32_t commandId = 0;
    if (!requestPumpState(turnOn, commandId)) {
        sendJsonError(503, turnOn
            ? "Cannot enqueue pump ON command"
            : "Cannot enqueue priority pump OFF command");
        return;
    }

    Serial.printf(
        "[WEB] Pump command queued: %s%s | ID=%lu\n",
        turnOn ? "ON" : "OFF",
        turnOn ? "" : " (priority STOP)",
        static_cast<unsigned long>(commandId)
    );

    StaticJsonDocument<224> doc;
    doc["ok"] = true;
    doc["status"] = "PENDING";
    doc["commandId"] = commandId;
    doc["requestedState"] = turnOn ? "ON" : "OFF";
    doc["priorityStop"] = !turnOn;
    doc["message"] = turnOn
        ? "Command queued. Waiting for Sensor Node confirmation."
        : "Priority STOP queued. Waiting for Sensor Node confirmation.";

    String json;
    serializeJson(doc, json);
    server.sendHeader("Cache-Control", "no-store");
    server.send(202, "application/json; charset=utf-8", json);
}

// =====================================================
// API: POST PUMP MODE
// =====================================================

static void handlePumpMode()
{
    if (!server.hasArg("mode")) {
        sendJsonError(400, "Missing pump mode");
        return;
    }

    String modeArg = server.arg("mode");
    modeArg.trim();
    modeArg.toUpperCase();

    if (modeArg != "AUTO" && modeArg != "MANUAL") {
        sendJsonError(400, "Pump mode must be AUTO or MANUAL");
        return;
    }

    const PumpGatewayStatus pump = getPumpGatewayStatus();
    if (!pump.known || !pump.connected) {
        sendJsonError(503, "Sensor Node pump status is unavailable");
        return;
    }

    if (pump.pending) {
        sendJsonError(409, "Another pump command is pending");
        return;
    }

    const bool autoMode = modeArg == "AUTO";
    const uint8_t requestedMode = autoMode ? PUMP_MODE_AUTO : PUMP_MODE_MANUAL;

    if (pump.mode == requestedMode) {
        StaticJsonDocument<160> doc;
        doc["ok"] = true;
        doc["already"] = true;
        doc["mode"] = modeArg;
        doc["message"] = "Pump is already in the requested mode.";
        String json;
        serializeJson(doc, json);
        server.send(200, "application/json; charset=utf-8", json);
        return;
    }

    uint32_t commandId = 0;
    if (!requestPumpMode(autoMode, commandId)) {
        sendJsonError(503, "Cannot enqueue pump mode command");
        return;
    }

    Serial.printf(
        "[WEB] Pump mode command queued: %s | ID=%lu\n",
        modeArg.c_str(),
        static_cast<unsigned long>(commandId)
    );

    StaticJsonDocument<192> doc;
    doc["ok"] = true;
    doc["status"] = "PENDING";
    doc["commandId"] = commandId;
    doc["requestedMode"] = modeArg;
    doc["message"] = "Mode command queued. Waiting for Sensor Node confirmation.";

    String json;
    serializeJson(doc, json);
    server.send(202, "application/json; charset=utf-8", json);
}

// =====================================================
// API: POST WIFI SCAN
// =====================================================

static void handleWifiScan()
{
    if (!wifi_request_scan()) {
        sendJsonError(503, "Cannot enqueue Wi-Fi scan request");
        return;
    }

    StaticJsonDocument<128> doc;
    doc["ok"] = true;
    doc["message"] = "Wi-Fi scan started";

    String json;
    serializeJson(doc, json);
    server.send(202, "application/json; charset=utf-8", json);
}

// =====================================================
// API: GET WIFI SCAN RESULTS
// =====================================================

static void handleWifiScanResults()
{
    const WifiManagerStatus status = wifi_get_status();
    WifiNetworkInfo networks[WIFI_SCAN_MAX_NETWORKS] = {};

    const uint16_t count = wifi_copy_scan_results(
        networks,
        WIFI_SCAN_MAX_NETWORKS
    );

    StaticJsonDocument<3072> doc;
    doc["scanning"] = status.scanning;
    doc["count"] = count;
    doc["state"] = getWifiStateText(status.state);
    doc["message"] = status.message;
    doc["requiredChannel"] = status.channel;

    JsonArray array = doc.createNestedArray("networks");
    for (uint16_t i = 0; i < count; ++i) {
        JsonObject item = array.createNestedObject();
        item["ssid"] = networks[i].ssid;
        item["rssi"] = networks[i].rssi;
        item["channel"] = networks[i].channel;
        item["secured"] = networks[i].secured;
        item["compatible"] = true;
    }

    String json;
    serializeJson(doc, json);
    server.send(200, "application/json; charset=utf-8", json);
}

// =====================================================
// API: GET WIFI STATUS
// =====================================================

static void handleWifiStatus()
{
    const WifiManagerStatus status = wifi_get_status();
    StaticJsonDocument<512> doc;

    doc["apSSID"] = WIFI_AP_SSID;
    doc["apIP"] = WiFi.softAPIP().toString();
    doc["apChannel"] = status.channel;
    doc["apClients"] = WiFi.softAPgetStationNum();

    doc["state"] = getWifiStateText(status.state);
    doc["connected"] = status.connected;
    doc["scanning"] = status.scanning;
    doc["ssid"] = status.ssid;
    doc["ip"] = status.ip;
    doc["rssi"] = status.rssi;
    doc["channel"] = status.channel;
    doc["requiredChannel"] = status.channel;
    doc["message"] = status.message;

    String json;
    serializeJson(doc, json);
    server.send(200, "application/json; charset=utf-8", json);
}

// =====================================================
// API: POST WIFI CONNECT
// =====================================================

static void handleWifiConnect()
{
    if (!server.hasArg("ssid") ||
        !server.hasArg("password") ||
        !server.hasArg("channel")) {
        sendJsonError(400, "Missing SSID, password or channel");
        return;
    }

    const String ssid = server.arg("ssid");
    const String password = server.arg("password");
    const int channel = server.arg("channel").toInt();

    if (ssid.length() == 0 ||
        ssid.length() > WIFI_SSID_MAX_LENGTH ||
        password.length() > WIFI_PASSWORD_MAX_LENGTH ||
        channel < 1 || channel > 13) {
        sendJsonError(400, "Invalid Wi-Fi configuration");
        return;
    }

    if (!wifi_request_connect(
            ssid.c_str(),
            password.c_str(),
            static_cast<uint8_t>(channel))) {
        sendJsonError(503, "Cannot enqueue Wi-Fi connection request");
        return;
    }

    Serial.printf("[WEB] Wi-Fi connection requested: %s\n", ssid.c_str());

    StaticJsonDocument<192> doc;
    doc["ok"] = true;
    doc["status"] = "CONNECTING";
    doc["message"] = "Đã nhận yêu cầu kết nối Wi-Fi.";

    String json;
    serializeJson(doc, json);
    server.send(202, "application/json; charset=utf-8", json);
}

// =====================================================
// WEBSERVER INITIALIZATION
// =====================================================

void webserver_init()
{
    server.on("/", HTTP_GET, handleRoot);
    server.on("/api/state", HTTP_GET, handleState);
    server.on("/api/config", HTTP_POST, handleConfig);
    server.on("/api/pump", HTTP_POST, handlePumpControl);
    server.on("/api/pump/mode", HTTP_POST, handlePumpMode);

    server.on("/api/wifi/status", HTTP_GET, handleWifiStatus);
    server.on("/api/wifi/scan", HTTP_POST, handleWifiScan);
    server.on("/api/wifi/scan-results", HTTP_GET, handleWifiScanResults);
    server.on("/api/wifi/connect", HTTP_POST, handleWifiConnect);

    server.onNotFound([]() {
        sendJsonError(404, "Endpoint not found");
    });

    server.begin();
    Serial.println("[WEB] HTTP server started");
}

// =====================================================
// WEBSERVER TASK
// =====================================================

void webserver_task(void *pvParameters)
{
    (void)pvParameters;

    webserver_init();
    Serial.println("[WEB] WebServerTask started");

    while (true) {
        server.handleClient();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

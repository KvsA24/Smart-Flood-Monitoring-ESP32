from __future__ import annotations

import json
import logging
import threading
import time
from typing import Any, Callable

import paho.mqtt.client as mqtt

from config import settings


logger = logging.getLogger("smartflood.coreiot")


TELEMETRY_TOPIC = "v1/devices/me/telemetry"
ATTRIBUTES_TOPIC = "v1/devices/me/attributes"

RPC_REQUEST_TOPIC = "v1/devices/me/rpc/request/+"
RPC_REQUEST_PREFIX = "v1/devices/me/rpc/request/"
RPC_RESPONSE_PREFIX = "v1/devices/me/rpc/response/"


class CoreIotMqttClient:
    """CoreIOT MQTT client. Uses the device access token as MQTT username."""

    def __init__(
        self,
        on_rpc: Callable[[str, bytes], None],
    ) -> None:

        self._on_rpc = on_rpc
        self._client: mqtt.Client | None = None

        self._lock = threading.RLock()

        self._connected = False
        self._last_error: str | None = None
        self._last_telemetry_sent_at: str | None = None

    @property
    def connected(self) -> bool:

        with self._lock:
            return self._connected

    @property
    def last_error(self) -> str | None:

        with self._lock:
            return self._last_error

    @property
    def enabled(self) -> bool:

        return (
            settings.coreiot_enabled
            and bool(settings.coreiot_device_token)
        )

    # ==========================================
    # START MQTT
    # ==========================================

    def start(self) -> None:

        if not settings.coreiot_enabled:

            logger.warning(
                "CoreIOT integration disabled by COREIOT_ENABLED=false"
            )

            return

        if not settings.coreiot_device_token:

            logger.warning(
                "COREIOT_DEVICE_TOKEN is empty. "
                "Add the PC Gateway device access token to .env."
            )

            return

        client = mqtt.Client(
            callback_api_version=mqtt.CallbackAPIVersion.VERSION2,
            client_id=settings.coreiot_client_id,
            protocol=mqtt.MQTTv311,
            transport="tcp",
        )

        # Device access token = MQTT username
        client.username_pw_set(
            username=settings.coreiot_device_token
        )

        if settings.coreiot_tls:
            client.tls_set()

        client.reconnect_delay_set(
            min_delay=1,
            max_delay=30,
        )

        client.on_connect = self._on_connect
        client.on_disconnect = self._on_disconnect
        client.on_message = self._on_message

        self._client = client

        try:

            client.connect_async(
                settings.coreiot_host,
                settings.coreiot_port,
                keepalive=settings.coreiot_keepalive_s,
            )

            client.loop_start()

            logger.info(
                "MQTT connection started: %s:%s (TLS=%s)",
                settings.coreiot_host,
                settings.coreiot_port,
                settings.coreiot_tls,
            )

        except Exception as exc:

            with self._lock:
                self._last_error = str(exc)

            logger.exception(
                "Could not start MQTT client"
            )

    # ==========================================
    # MQTT CALLBACKS
    # ==========================================

    def _on_connect(
        self,
        client,
        userdata,
        flags,
        reason_code,
        properties,
    ) -> None:

        if reason_code != 0:

            with self._lock:

                self._connected = False

                self._last_error = (
                    f"MQTT connection rejected: {reason_code}"
                )

            logger.error(
                "MQTT connection rejected: %s",
                reason_code,
            )

            return

        with self._lock:

            self._connected = True
            self._last_error = None

        result, mid = client.subscribe(
            RPC_REQUEST_TOPIC,
            qos=1,
        )

        if result != mqtt.MQTT_ERR_SUCCESS:

            with self._lock:

                self._last_error = (
                    f"RPC subscribe failed: rc={result}"
                )

            logger.error(
                "RPC subscribe failed: rc=%s",
                result,
            )

        else:

            logger.info(
                "Connected to CoreIOT; subscribed to %s (mid=%s)",
                RPC_REQUEST_TOPIC,
                mid,
            )

    def _on_disconnect(
        self,
        client,
        userdata,
        disconnect_flags,
        reason_code,
        properties,
    ) -> None:

        with self._lock:

            self._connected = False

            if reason_code != 0:

                self._last_error = (
                    f"MQTT disconnected: {reason_code}"
                )

        if reason_code != 0:

            logger.warning(
                "MQTT disconnected: %s; Paho will reconnect",
                reason_code,
            )

        else:

            logger.info(
                "MQTT disconnected cleanly"
            )

    def _on_message(
        self,
        client,
        userdata,
        message,
    ) -> None:

        if not message.topic.startswith(
            RPC_REQUEST_PREFIX
        ):

            return

        request_id = message.topic[
            len(RPC_REQUEST_PREFIX):
        ].strip()

        if not request_id:

            logger.warning(
                "Received RPC without a request ID"
            )

            return

        try:

            self._on_rpc(
                request_id,
                bytes(message.payload),
            )

        except Exception:

            logger.exception(
                "Could not dispatch RPC request %s",
                request_id,
            )

    # ==========================================
    # PUBLISH TELEMETRY
    # ==========================================

    def publish_telemetry(
        self,
        values: dict[str, Any],
    ) -> bool:

        client = self._client

        if client is None or not self.connected:
            return False

        envelope = {
            "ts": int(time.time() * 1000),
            "values": values,
        }

        try:

            payload = json.dumps(
                envelope,
                separators=(",", ":"),
                allow_nan=False,
            )

            info = client.publish(
                TELEMETRY_TOPIC,
                payload,
                qos=1,
                retain=False,
            )

            if info.rc != mqtt.MQTT_ERR_SUCCESS:

                with self._lock:

                    self._last_error = (
                        f"Telemetry publish failed: rc={info.rc}"
                    )

                return False

            return True

        except (TypeError, ValueError) as exc:

            with self._lock:

                self._last_error = (
                    f"Telemetry JSON encode failed: {exc}"
                )

            logger.exception(
                "Telemetry publish failed"
            )

            return False

    # ==========================================
    # PUBLISH ATTRIBUTES
    # ==========================================

    def publish_attributes(
        self,
        values: dict[str, Any],
    ) -> bool:

        client = self._client

        if client is None or not self.connected:
            return False

        try:

            payload = json.dumps(
                values,
                separators=(",", ":"),
                allow_nan=False,
            )

            info = client.publish(
                ATTRIBUTES_TOPIC,
                payload,
                qos=1,
                retain=False,
            )

            return info.rc == mqtt.MQTT_ERR_SUCCESS

        except (TypeError, ValueError):

            logger.exception(
                "Attribute publish failed"
            )

            return False

    # ==========================================
    # RPC RESPONSE
    # ==========================================

    def publish_rpc_response(
        self,
        request_id: str,
        result: Any,
    ) -> bool:

        client = self._client

        if client is None or not self.connected:

            logger.warning(
                "Cannot reply to RPC %s: MQTT is disconnected",
                request_id,
            )

            return False

        topic = (
            f"{RPC_RESPONSE_PREFIX}{request_id}"
        )

        try:

            payload = json.dumps(
                result,
                separators=(",", ":"),
                allow_nan=False,
            )

            info = client.publish(
                topic,
                payload,
                qos=1,
                retain=False,
            )

            if info.rc != mqtt.MQTT_ERR_SUCCESS:

                logger.error(
                    "RPC response publish failed: rc=%s",
                    info.rc,
                )

                return False

            return True

        except (TypeError, ValueError):

            logger.exception(
                "Could not serialize RPC response"
            )

            return False

    # ==========================================
    # STOP MQTT
    # ==========================================

    def stop(self) -> None:

        client = self._client

        self._client = None

        with self._lock:
            self._connected = False

        if client is not None:

            try:
                client.disconnect()

            finally:
                client.loop_stop()
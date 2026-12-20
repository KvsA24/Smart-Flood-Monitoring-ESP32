from __future__ import annotations

import asyncio
import copy
import json
import logging
import math
import time

from datetime import datetime, timezone
from typing import Any

from config import settings
from coreiot_client import CoreIotMqttClient
from storage import TelemetryStore
from yolo_client import YoloUnoClient, YoloUnoError


logger = logging.getLogger("smartflood.gateway")


class GatewayService:
    """Coordinates YoloUNO polling, local persistence, MQTT telemetry and RPC."""

    def __init__(self) -> None:

        self.yolo = YoloUnoClient(
            settings.yolouno_base_url,
            settings.http_timeout_s,
        )

        self.store = TelemetryStore(
            settings.database_path
        )

        self.coreiot = CoreIotMqttClient(
            self._dispatch_rpc_from_mqtt
        )

        self._loop: asyncio.AbstractEventLoop | None = None

        self._poll_task: asyncio.Task[None] | None = None

        self._stop_event = asyncio.Event()

        self._state_lock = asyncio.Lock()

        self._command_lock = asyncio.Lock()

        self._last_publish_monotonic = 0.0

        self._state: dict[str, Any] = {

            "gateway": {
                "name": settings.gateway_name,
                "started_at": None,
                "yolouno_reachable": False,
                "coreiot_enabled": bool(settings.coreiot_enabled),
                "coreiot_connected": False,
                "last_success_at": None,
                "last_error": None,
            },

            "sensor": {
                "valid": False,
                "connected": False,
                "distance_cm": None,
                "water_level_cm": None,
                "tank_height_cm": None,
                "water_level_percent": None,
                "alarm": "UNKNOWN",
                "sequence": None,
                "source_age_seconds": None,
                "received_at": None,
            },

            "last_command": None,
        }

    # ==========================================
    # START
    # ==========================================

    async def start(self) -> None:

        self._loop = asyncio.get_running_loop()

        self.store.open()

        self._state["gateway"]["started_at"] = (
            datetime.now(timezone.utc).isoformat()
        )

        self._stop_event.clear()

        self.coreiot.start()

        if settings.mock_mode:
            logger.info("Mock mode enabled. Using simulated sensor data.")

            self._poll_task = asyncio.create_task(
                self._mock_poll_loop(),
                name="mock-poll-loop",
            )
        else:
            self._poll_task = asyncio.create_task(
                self._poll_loop(),
                name="yolouno-poll-loop",
            )

        logger.info(
            "PC Gateway started; YoloUNO=%s",
            settings.yolouno_base_url,
        )

    # ==========================================
    # STOP
    # ==========================================

    async def stop(self) -> None:

        self._stop_event.set()

        if self._poll_task is not None:

            self._poll_task.cancel()

            try:
                await self._poll_task

            except asyncio.CancelledError:
                pass

        self.coreiot.stop()

        await self.yolo.close()

        self.store.close()

        logger.info(
            "PC Gateway stopped"
        )

    # ==========================================
    # GET CURRENT STATE
    # ==========================================

    async def snapshot(self) -> dict[str, Any]:

        async with self._state_lock:

            result = copy.deepcopy(
                self._state
            )

        result["gateway"]["coreiot_connected"] = (
            self.coreiot.connected
        )

        result["gateway"]["coreiot_last_error"] = (
            self.coreiot.last_error
        )

        return result

    # ==========================================
    # DISPATCH RPC FROM MQTT THREAD
    # ==========================================

    def _dispatch_rpc_from_mqtt(
        self,
        request_id: str,
        raw_payload: bytes,
    ) -> None:

        loop = self._loop

        if loop is None or loop.is_closed():

            logger.error(
                "Discarding RPC %s: event loop is not available",
                request_id,
            )

            return

        # Paho MQTT callback runs in its own network thread.
        # Transfer processing to FastAPI's asyncio event loop.

        future = asyncio.run_coroutine_threadsafe(
            self._handle_rpc_payload(
                request_id,
                raw_payload,
            ),
            loop,
        )

        def completed(done_future) -> None:

            try:

                result = done_future.result()

            except Exception as exc:

                logger.exception(
                    "RPC %s failed",
                    request_id,
                )

                result = {
                    "success": False,
                    "error": str(exc),
                }

            self.coreiot.publish_rpc_response(
                request_id,
                result,
            )

        future.add_done_callback(completed)

    # ==========================================
    # HANDLE COREIOT RPC
    # ==========================================

    async def _handle_rpc_payload(
        self,
        request_id: str,
        raw_payload: bytes,
    ) -> dict[str, Any]:

        try:

            request = json.loads(
                raw_payload.decode("utf-8")
            )

        except (
            UnicodeDecodeError,
            json.JSONDecodeError,
        ) as exc:

            return {
                "success": False,
                "request_id": request_id,
                "error": f"Invalid JSON: {exc}",
            }

        if not isinstance(request, dict):

            return {
                "success": False,
                "request_id": request_id,
                "error": "RPC payload must be a JSON object",
            }

        method = request.get("method")

        params = request.get("params")

        if not isinstance(method, str):

            return {
                "success": False,
                "request_id": request_id,
                "error": "RPC method is missing",
            }

        # --------------------------------------
        # READ CURRENT STATE
        # --------------------------------------

        if method in {
            "getState",
            "getStateFloodMonitor",
        }:

            return {
                "success": True,
                "request_id": request_id,
                "data": await self.snapshot(),
            }

        if method in {
            "getTankHeight",
            "getStateTankHeight",
        }:

            state = await self.snapshot()

            return {
                "success": True,
                "request_id": request_id,
                "tank_height_cm": (
                    state["sensor"].get("tank_height_cm")
                ),
            }

        if method in {
            "getWaterLevel",
            "getStateWaterLevel",
        }:

            state = await self.snapshot()

            return {
                "success": True,
                "request_id": request_id,
                "water_level_cm": (
                    state["sensor"].get("water_level_cm")
                ),
                "valid": (
                    state["sensor"].get("valid", False)
                ),
            }

        # --------------------------------------
        # SET TANK HEIGHT
        # --------------------------------------

        if method in {
            "setTankHeight",
            "setTankHeightCm",
            "set_tank_height",
        }:

            height = self._extract_height(
                params
            )

            if height is None:

                return {
                    "success": False,
                    "request_id": request_id,
                    "error": (
                        "params must be a number "
                        "or contain height_cm"
                    ),
                }

            if not math.isfinite(height) or not (
                settings.min_tank_height_cm
                <= height
                <= settings.max_tank_height_cm
            ):

                return {
                    "success": False,
                    "request_id": request_id,
                    "error": (
                        f"height_cm must be between "
                        f"{settings.min_tank_height_cm} "
                        f"and {settings.max_tank_height_cm}"
                    ),
                }

            try:

                result = await self.set_tank_height(
                    height
                )

                return {
                    "request_id": request_id,
                    "method": method,
                    **result,
                }

            except YoloUnoError as exc:

                return {
                    "success": False,
                    "request_id": request_id,
                    "error": str(exc),
                }

        # --------------------------------------
        # PUMP RPC NOT IMPLEMENTED YET
        # --------------------------------------

        if method in {
            "setStatePUMP",
            "getStatePUMP",
        }:

            return {
                "success": False,
                "request_id": request_id,
                "error": (
                    "Pump RPC is not implemented in "
                    "this firmware/API version"
                ),
            }

        return {
            "success": False,
            "request_id": request_id,
            "error": f"Unsupported RPC method: {method}",
        }

    # ==========================================
    # EXTRACT HEIGHT FROM RPC PARAMS
    # ==========================================

    @staticmethod
    def _extract_height(
        params: Any,
    ) -> float | None:

        value = params

        if isinstance(params, dict):

            for key in (
                "height_cm",
                "height",
                "tankHeight",
                "tank_height_cm",
            ):

                if key in params:

                    value = params[key]
                    break

            else:

                return None

        if isinstance(value, bool):
            return None

        try:

            return float(value)

        except (TypeError, ValueError):

            return None

    # ==========================================
    # SET TANK HEIGHT VIA YOLOUNO
    # ==========================================

    async def set_tank_height(
        self,
        height_cm: float,
    ) -> dict[str, Any]:

        async with self._command_lock:

            # Step 1: Send HTTP request to YoloUNO.
            accepted = await self.yolo.set_tank_height(
                height_cm
            )

            sequence = self._to_int(
                accepted.get("sequence")
            )

            if sequence is None:

                raise YoloUnoError(
                    "YoloUNO response is missing a valid sequence"
                )

            started_at = datetime.now(
                timezone.utc
            ).isoformat()

            deadline = (
                time.monotonic()
                + settings.command_ack_timeout_s
            )

            last_status: dict[str, Any] | None = None

            final_status = "WAITING_ACK"

            ack_status: int | None = None

            # Step 2: Poll YoloUNO until matching Sensor Node ACK.
            while time.monotonic() < deadline:

                try:

                    last_status = (
                        await self.yolo.get_command_status()
                    )

                except YoloUnoError as exc:

                    logger.warning(
                        "Could not read YoloUNO command status: %s",
                        exc,
                    )

                    await asyncio.sleep(
                        settings.command_ack_poll_interval_s
                    )

                    continue

                current_sequence = self._to_int(
                    last_status.get("sequence")
                )

                status = str(
                    last_status.get("status", "UNKNOWN")
                ).upper()

                if (
                    current_sequence == sequence
                    and status in {
                        "APPLIED",
                        "REJECTED",
                        "TIMEOUT",
                        "SUPERSEDED",
                    }
                ):

                    final_status = status

                    ack_status = self._to_int(
                        last_status.get("ackStatus")
                    )

                    break

                if (
                    current_sequence is not None
                    and current_sequence != sequence
                ):

                    final_status = "SUPERSEDED"

                    break

                await asyncio.sleep(
                    settings.command_ack_poll_interval_s
                )

            # Step 3: Do not confuse HTTP acceptance with device application.
            applied = final_status == "APPLIED"

            result = {
                "success": applied,
                "accepted_by_yolouno": True,
                "applied": applied,
                "application_status": final_status,
                "sequence": sequence,
                "height_cm": height_cm,
                "ack_status": ack_status,
                "yolouno_status": last_status,
                "created_at": started_at,
            }

            # Step 4: Store command audit record.
            command_record = {
                "created_at": started_at,
                "sequence": sequence,
                "command": "setTankHeight",
                "requested_value": height_cm,
                "status": final_status,
                **result,
            }

            self.store.insert_command(
                command_record
            )

            async with self._state_lock:

                self._state["last_command"] = (
                    copy.deepcopy(command_record)
                )

            # Step 5: Publish command status as device attributes.
            self.coreiot.publish_attributes({

                "last_command": "setTankHeight",

                "last_command_sequence": sequence,

                "last_command_status": final_status,

                "last_command_height_cm": height_cm,

                "last_command_applied": applied,
            })

            return result

    # ==========================================
    # POLLING LOOP
    # ==========================================

    async def _poll_loop(self) -> None:

        while not self._stop_event.is_set():

            loop_started = time.monotonic()

            received_at = datetime.now(
                timezone.utc
            ).isoformat()

            try:

                # 1. Request current YoloUNO state.
                raw = await self.yolo.get_state()

                # 2. Normalize telemetry.
                sensor = self._normalize_sensor_state(
                    raw,
                    received_at,
                )

                # 3. Save to SQLite.
                self.store.insert_telemetry(
                    sensor
                )

                # 4. Update local gateway state.
                async with self._state_lock:

                    self._state["sensor"] = sensor

                    self._state["gateway"]["yolouno_reachable"] = True

                    self._state["gateway"]["last_success_at"] = received_at

                    self._state["gateway"]["last_error"] = None

                # 5. Publish telemetry periodically.
                if (
                    time.monotonic()
                    - self._last_publish_monotonic
                    >= settings.telemetry_publish_interval_s
                ):

                    self.coreiot.publish_telemetry(
                        self._telemetry_payload(
                            sensor,
                            yolouno_reachable=True,
                        )
                    )

                    self._last_publish_monotonic = (
                        time.monotonic()
                    )

            except asyncio.CancelledError:

                raise

            except (
                YoloUnoError,
                ValueError,
                TypeError,
            ) as exc:

                logger.warning(
                    "YoloUNO polling failed: %s",
                    exc,
                )

                async with self._state_lock:

                    self._state["gateway"]["yolouno_reachable"] = False

                    self._state["gateway"]["last_error"] = str(exc)

                # Publish offline state periodically.
                if (
                    time.monotonic()
                    - self._last_publish_monotonic
                    >= settings.telemetry_publish_interval_s
                ):

                    self.coreiot.publish_telemetry(
                        self._telemetry_payload(
                            None,
                            yolouno_reachable=False,
                        )
                    )

                    self._last_publish_monotonic = (
                        time.monotonic()
                    )

            except Exception:

                logger.exception(
                    "Unexpected error in polling loop"
                )

                async with self._state_lock:

                    self._state["gateway"]["yolouno_reachable"] = False

                    self._state["gateway"]["last_error"] = (
                        "Unexpected PC Gateway error"
                    )

            elapsed = (
                time.monotonic() - loop_started
            )

            await asyncio.sleep(
                max(
                    0.05,
                    settings.poll_interval_s - elapsed,
                )
            )

    # ==========================================
    # NORMALIZE SENSOR STATE
    # ==========================================

    @staticmethod
    def _normalize_sensor_state(
        raw: dict[str, Any],
        received_at: str,
    ) -> dict[str, Any]:

        valid = bool(
            raw.get("valid", False)
        )

        connected = bool(
            raw.get("connected", False)
        )

        distance = GatewayService._to_float(
            raw.get("distance")
        )

        water_level = GatewayService._to_float(
            raw.get("waterLevel")
        )

        tank_height = GatewayService._to_float(
            raw.get("tankHeight")
        )

        age_seconds = GatewayService._to_float(
            raw.get("ageSeconds")
        )

        if not valid:

            distance = None
            water_level = None

        percentage: float | None = None

        if (
            valid
            and water_level is not None
            and tank_height is not None
            and tank_height > 0
        ):

            percentage = max(
                0.0,
                min(
                    100.0,
                    water_level / tank_height * 100.0,
                ),
            )

        return {
            "valid": valid,
            "connected": connected,
            "distance_cm": distance,
            "water_level_cm": water_level,
            "tank_height_cm": tank_height,
            "water_level_percent": (
                round(percentage, 2)
                if percentage is not None
                else None
            ),
            "alarm": str(
                raw.get("alarm", "UNKNOWN")
            ),
            "sequence": GatewayService._to_int(
                raw.get("sequence")
            ),
            "source_age_seconds": age_seconds,
            "received_at": received_at,
        }

    # ==========================================
    # BUILD COREIOT TELEMETRY PAYLOAD
    # ==========================================

    @staticmethod
    def _telemetry_payload(
        sensor: dict[str, Any] | None,
        *,
        yolouno_reachable: bool,
    ) -> dict[str, Any]:

        if sensor is None:

            return {
                "yolouno_connected": False,
                "sensor_connected": False,
                "sensor_valid": False,
                "alarm": "GATEWAY_OFFLINE",
            }

        values: dict[str, Any] = {

            "yolouno_connected": yolouno_reachable,

            "sensor_connected": bool(
                sensor["connected"]
            ),

            "sensor_valid": bool(
                sensor["valid"]
            ),

            "alarm": str(
                sensor["alarm"]
            ),
        }

        optional_fields = {

            "distance_cm": "distance_cm",

            "water_level_cm": "water_level_cm",

            "tank_height_cm": "tank_height_cm",

            "water_level_percent": "water_level_percent",

            "sequence": "sensor_sequence",

            "source_age_seconds": "sensor_data_age_seconds",
        }

        for source, target in optional_fields.items():

            value = sensor.get(source)

            if (
                value is not None
                and math.isfinite(float(value))
            ):

                values[target] = value

        return values

    async def _mock_poll_loop(self) -> None:
        """Generate simulated sensor data without YoloUNO or ESP32."""

        while not self._stop_event.is_set():

            received_at = datetime.now(timezone.utc).isoformat()

            # Simulated YoloUNO response
            raw = {
                "valid": True,
                "connected": True,
                "distance": 10.5,
                "waterLevel": 19.5,
                "tankHeight": 30.0,
                "alarm": "WARNING",
                "sequence": 1001,
                "ageSeconds": 0.2,
            }

            sensor = self._normalize_sensor_state(
                raw,
                received_at,
            )

            # Save simulated telemetry to SQLite
            self.store.insert_telemetry(sensor)

            # Update local gateway state
            async with self._state_lock:

                self._state["sensor"] = sensor

                self._state["gateway"]["yolouno_reachable"] = True
                self._state["gateway"]["last_success_at"] = received_at
                self._state["gateway"]["last_error"] = None

            await asyncio.sleep(settings.poll_interval_s)    

    # ==========================================
    # CONVERSION HELPERS
    # ==========================================

    @staticmethod
    def _to_float(
        value: Any,
    ) -> float | None:

        if value is None or isinstance(value, bool):
            return None

        try:

            number = float(value)

        except (TypeError, ValueError):

            return None

        return (
            number
            if math.isfinite(number)
            else None
        )

    @staticmethod
    def _to_int(
        value: Any,
    ) -> int | None:

        if value is None or isinstance(value, bool):
            return None

        try:

            return int(value)

        except (TypeError, ValueError):

            return None

    # ==========================================
    # HISTORY
    # ==========================================

    def get_history(
        self,
        limit: int,
    ) -> list[dict[str, Any]]:

        return self.store.get_history(limit)

    def get_commands(
        self,
        limit: int,
    ) -> list[dict[str, Any]]:

        return self.store.get_commands(limit)
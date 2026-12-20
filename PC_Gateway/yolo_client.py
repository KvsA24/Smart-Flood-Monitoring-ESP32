from __future__ import annotations

from typing import Any

import httpx


class YoloUnoError(RuntimeError):
    """Raised when YoloUNO returns an invalid response or cannot be reached."""


class YoloUnoClient:
    """HTTP client for the YoloUNO Local Gateway API."""

    def __init__(
        self,
        base_url: str,
        timeout_s: float = 3.0,
    ) -> None:

        self.base_url = base_url.rstrip("/")

        self._client = httpx.AsyncClient(
            base_url=self.base_url,
            timeout=httpx.Timeout(timeout_s),
            headers={
                "Cache-Control": "no-cache"
            },
            trust_env=False,
        )

    async def _request_json(
        self,
        method: str,
        path: str,
        *,
        data: dict[str, str] | None = None,
    ) -> dict[str, Any]:

        try:

            response = await self._client.request(
                method,
                path,
                data=data,
            )

            response.raise_for_status()

            payload = response.json()

        except httpx.HTTPStatusError as exc:

            body = exc.response.text[:500]

            raise YoloUnoError(
                f"YoloUNO {method} {path}: "
                f"HTTP {exc.response.status_code}: {body}"
            ) from exc

        except (httpx.HTTPError, ValueError) as exc:

            raise YoloUnoError(
                f"YoloUNO {method} {path} failed: "
                f"{type(exc).__name__}: {exc!r}"
            ) from exc

        if not isinstance(payload, dict):

            raise YoloUnoError(
                f"YoloUNO {method} {path} "
                "did not return a JSON object"
            )

        return payload

    # ==========================================
    # GET TELEMETRY
    # ==========================================

    async def get_state(self) -> dict[str, Any]:

        payload = await self._request_json(
            "GET",
            "/api/state",
        )

        required = {
            "valid",
            "connected",
            "distance",
            "waterLevel",
            "tankHeight",
            "alarm",
            "sequence",
            "ageSeconds",
        }

        missing = required.difference(payload)

        if missing:

            raise YoloUnoError(
                "YoloUNO /api/state is missing fields: "
                + ", ".join(sorted(missing))
            )

        return payload

    # ==========================================
    # SET TANK HEIGHT
    # ==========================================

    async def set_tank_height(
        self,
        height_cm: float,
    ) -> dict[str, Any]:

        # YoloUNO accepts application/x-www-form-urlencoded:
        # height=450.00

        payload = await self._request_json(
            "POST",
            "/api/config",
            data={
                "height": f"{height_cm:.2f}"
            },
        )

        if payload.get("ok") is not True:

            raise YoloUnoError(
                f"YoloUNO did not accept the configuration: {payload}"
            )

        if payload.get("sequence") is None:

            raise YoloUnoError(
                "YoloUNO accepted the command but did not return "
                "'sequence'. Install the Local Gateway firmware/API update first."
            )

        return payload

    # ==========================================
    # GET COMMAND ACK STATUS
    # ==========================================

    async def get_command_status(self) -> dict[str, Any]:

        payload = await self._request_json(
            "GET",
            "/api/command/status",
        )

        required = {
            "sequence",
            "status",
            "active",
            "height",
            "attempts",
        }

        missing = required.difference(payload)

        if missing:

            raise YoloUnoError(
                "YoloUNO /api/command/status is missing fields: "
                + ", ".join(sorted(missing))
            )

        return payload

    async def close(self) -> None:
        await self._client.aclose()
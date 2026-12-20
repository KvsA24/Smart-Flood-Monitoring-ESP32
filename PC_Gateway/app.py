from __future__ import annotations

import logging
from contextlib import asynccontextmanager
from typing import Any

from fastapi import FastAPI, Header, HTTPException, Query
from pydantic import BaseModel, Field

from config import settings
from gateway import GatewayService
from yolo_client import YoloUnoError

logging.basicConfig(
    level=getattr(logging, settings.log_level, logging.INFO),
    format="%(asctime)s | %(levelname)s | %(name)s | %(message)s",
)

logger = logging.getLogger("smartflood.api")

service = GatewayService()


class TankHeightRequest(BaseModel):
    height_cm: float = Field(gt=0, le=500)
#DELETE AFTER TESTING WITH REAL HARDWARE
class MockTankHeightRequest(BaseModel):
    height_cm: float = Field(gt=0, le=500)
class MockAttributeUpdateRequest(BaseModel):
    tank_height_cm: float = Field(gt=0, le=500)


@asynccontextmanager
async def lifespan(_: FastAPI):
    await service.start()

    try:
        yield

    finally:
        await service.stop()


app = FastAPI(
    title="Smart Flood Monitoring – PC IoT Gateway",
    version="1.0.0",
    description=(
        "PC Gateway between YoloUNO Local Gateway and CoreIOT. "
        "Polls local data, stores history, publishes MQTT telemetry, "
        "and forwards CoreIOT RPC commands to YoloUNO."
    ),
    lifespan=lifespan,
)


def _require_local_api_key(provided: str | None) -> None:
    if settings.local_api_key and provided != settings.local_api_key:
        raise HTTPException(
            status_code=401,
            detail="Invalid or missing X-API-Key",
        )


@app.get("/")
async def root() -> dict[str, str]:
    return {
        "service": settings.gateway_name,
        "health": "/health",
        "state": "/api/state",
        "history": "/api/history",
        "commands": "/api/commands",
        "docs": "/docs",
    }


@app.get("/health")
async def health() -> dict[str, Any]:
    snapshot = await service.snapshot()
    gateway = snapshot["gateway"]

    return {
        "status": (
            "ok"
            if gateway["yolouno_reachable"]
            else "degraded"
        ),
        "gateway": gateway["name"],
        "yolouno_reachable": gateway["yolouno_reachable"],
        "coreiot_enabled": gateway["coreiot_enabled"],
        "coreiot_connected": gateway["coreiot_connected"],
        "coreiot_last_error": gateway.get("coreiot_last_error"),
        "last_error": gateway["last_error"],
    }


@app.get("/api/state")
async def get_state() -> dict[str, Any]:
    return await service.snapshot()


@app.get("/api/history")
async def get_history(
    limit: int = Query(default=100, ge=1, le=2000),
) -> dict[str, Any]:

    items = service.get_history(limit)

    return {
        "count": len(items),
        "items": items,
    }


@app.get("/api/commands")
async def get_commands(
    limit: int = Query(default=100, ge=1, le=500),
) -> dict[str, Any]:

    items = service.get_commands(limit)

    return {
        "count": len(items),
        "items": items,
    }


@app.post("/api/commands/tank-height")
async def set_tank_height(
    request: TankHeightRequest,
    x_api_key: str | None = Header(
        default=None,
        alias="X-API-Key",
    ),
) -> dict[str, Any]:

    _require_local_api_key(x_api_key)

    if not (
        settings.min_tank_height_cm
        <= request.height_cm
        <= settings.max_tank_height_cm
    ):

        raise HTTPException(
            status_code=422,
            detail=(
                f"height_cm must be between "
                f"{settings.min_tank_height_cm} "
                f"and {settings.max_tank_height_cm}"
            ),
        )

    try:

        return await service.set_tank_height(
            request.height_cm
        )

    except YoloUnoError as exc:

        raise HTTPException(
            status_code=502,
            detail=str(exc),
        ) from exc




# Mock sensor state for Gateway integration testing
MOCK_SENSOR_STATE: dict[str, Any] = {
    "valid": True,
    "connected": True,
    "distance_cm": 10.5,
    "water_level_cm": 19.5,
    "tank_height_cm": 30.0,
    "water_level_percent": 65.0,
    "alarm": "WARNING",
    "sequence": 1001,
    "source_age_seconds": 0.2
}


@app.get("/api/mock/state")
async def get_mock_state() -> dict[str, Any]:
    return dict(MOCK_SENSOR_STATE)


@app.post("/api/mock/rpc/tank-height")
async def mock_set_tank_height(
    request: MockTankHeightRequest,
    x_api_key: str | None = Header(
        default=None,
        alias="X-API-Key"
    )
) -> dict[str, Any]:

    _require_local_api_key(x_api_key)

    height = request.height_cm
    distance = MOCK_SENSOR_STATE["distance_cm"]

    water_level = max(0.0, height - distance)

    percentage = min(
        100.0,
        water_level / height * 100.0
    )

    if percentage <= 5:
        alarm = "DRY"
    elif percentage <= 60:
        alarm = "NORMAL"
    elif percentage < 85:
        alarm = "WARNING"
    else:
        alarm = "DANGER"

    MOCK_SENSOR_STATE.update({
        "tank_height_cm": height,
        "water_level_cm": round(water_level, 2),
        "water_level_percent": round(percentage, 2),
        "alarm": alarm,
        "sequence": MOCK_SENSOR_STATE["sequence"] + 1,
        "source_age_seconds": 0.0
    })

    return {
        "success": True,
        "applied": True,
        "mock": True,
        "message": "Mock tank height updated successfully",
        "state": dict(MOCK_SENSOR_STATE)
    }

@app.post("/api/mock/attributes")
async def update_mock_attributes(
    request: MockAttributeUpdateRequest,
    x_api_key: str | None = Header(
        default=None,
        alias="X-API-Key"
    )
) -> dict[str, Any]:

    _require_local_api_key(x_api_key)

    height = request.tank_height_cm
    distance = MOCK_SENSOR_STATE["distance_cm"]

    water_level = max(0.0, height - distance)
    percentage = min(100.0, water_level / height * 100.0)

    if percentage <= 5:
        alarm = "DRY"
    elif percentage <= 60:
        alarm = "NORMAL"
    elif percentage < 85:
        alarm = "WARNING"
    else:
        alarm = "DANGER"

    MOCK_SENSOR_STATE.update({
        "tank_height_cm": height,
        "water_level_cm": round(water_level, 2),
        "water_level_percent": round(percentage, 2),
        "alarm": alarm,
        "sequence": MOCK_SENSOR_STATE["sequence"] + 1,
        "source_age_seconds": 0.0
    })

    logger.info(
        "Mock shared attribute applied: tank_height_cm=%s",
        height
    )

    return {
        "success": True,
        "source": "shared_attribute",
        "updated_attribute": "tank_height_cm",
        "state": dict(MOCK_SENSOR_STATE)
    }



if __name__ == "__main__":
    import uvicorn

    uvicorn.run(
        "app:app",
        host=settings.gateway_host,
        port=settings.gateway_port,
        reload=False,
    )
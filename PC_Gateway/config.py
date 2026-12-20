
from __future__ import annotations

import os
from dataclasses import dataclass
from urllib.parse import urlsplit

from dotenv import load_dotenv

load_dotenv()


def _bool_env(
    name: str,
    default: bool = False,
) -> bool:
    value = os.getenv(name)

    if value is None:
        return default

    return value.strip().lower() in {
        "1",
        "true",
        "yes",
        "on",
    }


def _positive_float(
    name: str,
    default: float,
) -> float:
    value = float(
        os.getenv(name, str(default))
    )

    if value <= 0:
        raise ValueError(
            f"{name} must be greater than zero"
        )

    return value


def _url_env(
    name: str,
    default: str,
) -> str:
    """
    Read and validate an HTTP/HTTPS base URL.

    Default YoloUNO address uses mDNS hostname,
    so the Gateway does not depend on a DHCP IP.
    """
    value = os.getenv(name, default).strip()

    if not value:
        value = default

    value = value.rstrip("/")

    parsed = urlsplit(value)

    if (
        parsed.scheme not in {"http", "https"}
        or not parsed.netloc
        or not parsed.hostname
    ):
        raise ValueError(
            f"{name} must be a valid HTTP/HTTPS URL"
        )

    return value


@dataclass(frozen=True)
class Settings:

    # ==========================================
    # YOL0UNO HTTP API
    # ==========================================

    # Use mDNS instead of a fixed DHCP IP.
    # Can be overridden through .env.
    yolouno_base_url: str = _url_env(
        "YOLOUNO_BASE_URL",
        "http://yolouno.local",
    )

    http_timeout_s: float = _positive_float(
        "HTTP_TIMEOUT_SECONDS",
        5.0,
    )

    # ==========================================
    # POLLING
    # ==========================================

    poll_interval_s: float = _positive_float(
        "POLL_INTERVAL_SECONDS",
        1.0,
    )

    telemetry_publish_interval_s: float = _positive_float(
        "TELEMETRY_PUBLISH_INTERVAL_SECONDS",
        5.0,
    )

    command_ack_timeout_s: float = _positive_float(
        "COMMAND_ACK_TIMEOUT_SECONDS",
        8.0,
    )

    command_ack_poll_interval_s: float = _positive_float(
        "COMMAND_ACK_POLL_INTERVAL_SECONDS",
        0.25,
    )

    min_tank_height_cm: float = float(
        os.getenv("MIN_TANK_HEIGHT_CM", "10.0")
    )

    max_tank_height_cm: float = float(
        os.getenv("MAX_TANK_HEIGHT_CM", "500.0")
    )

    # ==========================================
    # TESTING
    # ==========================================

    mock_mode: bool = _bool_env(
        "MOCK_MODE",
        False,
    )

    # ==========================================
    # LOCAL PC API
    # ==========================================

    gateway_name: str = os.getenv(
        "GATEWAY_NAME",
        "SmartFlood-PC-Gateway",
    )

    gateway_host: str = os.getenv(
        "GATEWAY_HOST",
        "127.0.0.1",
    )

    gateway_port: int = int(
        os.getenv("GATEWAY_PORT", "8000")
    )

    local_api_key: str = os.getenv(
        "LOCAL_API_KEY",
        "",
    ).strip()

    # ==========================================
    # SQLITE
    # ==========================================

    database_path: str = os.getenv(
        "DATABASE_PATH",
        "data/smart_flood_gateway.db",
    )

    # ==========================================
    # COREIOT MQTT
    # ==========================================

    coreiot_enabled: bool = _bool_env(
        "COREIOT_ENABLED",
        True,
    )

    coreiot_host: str = os.getenv(
        "COREIOT_HOST",
        "app.coreiot.io",
    ).strip()

    coreiot_port: int = int(
        os.getenv("COREIOT_PORT", "1883")
    )

    coreiot_tls: bool = _bool_env(
        "COREIOT_TLS",
        False,
    )

    coreiot_device_token: str = os.getenv(
        "COREIOT_DEVICE_TOKEN",
        "",
    ).strip()

    coreiot_client_id: str = os.getenv(
        "COREIOT_CLIENT_ID",
        "smart-flood-pc-gateway",
    )

    coreiot_keepalive_s: int = int(
        os.getenv("COREIOT_KEEPALIVE_SECONDS", "60")
    )

    # ==========================================
    # LOGGING
    # ==========================================

    log_level: str = os.getenv(
        "LOG_LEVEL",
        "INFO",
    ).upper()


settings = Settings()


# ==========================================
# CONFIGURATION VALIDATION
# ==========================================

if settings.min_tank_height_cm <= 0:
    raise ValueError(
        "MIN_TANK_HEIGHT_CM must be greater than zero"
    )

if (
    settings.max_tank_height_cm
    <= settings.min_tank_height_cm
):
    raise ValueError(
        "MAX_TANK_HEIGHT_CM must be greater than MIN_TANK_HEIGHT_CM"
    )

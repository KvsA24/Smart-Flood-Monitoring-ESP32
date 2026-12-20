
import asyncio
import httpx

from config import settings


async def main():
    url = f"{settings.yolouno_base_url}/api/state"

    print("Configured URL:", settings.yolouno_base_url)
    print("Mock mode:", settings.mock_mode)

    try:
        async with httpx.AsyncClient(
            timeout=5.0,
            trust_env=False,
        ) as client:

            response = await client.get(url)

            print("HTTP status:", response.status_code)
            print("Response:", response.text)

            response.raise_for_status()

    except Exception as exc:
        print("Exception:", type(exc).__name__)
        print("Details:", repr(exc))


if __name__ == "__main__":
    asyncio.run(main())

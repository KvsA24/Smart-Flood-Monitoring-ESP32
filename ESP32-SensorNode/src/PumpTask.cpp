#include "PumpTask.h"

#include <freertos/task.h>

// ==========================================
// PUMP TASK
// ==========================================

void pump_task(void *pvParameters)
{
    auto *params =
        static_cast<PumpTaskParams *>(pvParameters);

    if (
        params == nullptr ||
        params->pumpWaterQueue == nullptr ||
        params->pumpCommandQueue == nullptr
    )
    {
        Serial.println("[PUMP TASK] Invalid task parameters.");
        vTaskDelete(nullptr);
        return;
    }

    PumpManager pumpManager(
        params->relayPin,
        params->relayActiveLow
    );

    pumpManager.begin();

    Serial.println("[PUMP TASK] Started.");

    uint32_t lastStatusPublishMs = millis();

    for (;;)
    {
        const uint32_t now = millis();

        // ----------------------------------
        // 1. RECEIVE LATEST WATER DATA
        // ----------------------------------

        PumpWaterInput waterInput{};

        while (
            xQueueReceive(
                params->pumpWaterQueue,
                &waterInput,
                0
            ) == pdTRUE
        )
        {
            pumpManager.updateWater(
                waterInput,
                millis()
            );
        }

        // ----------------------------------
        // 2. PROCESS ALL PENDING COMMANDS
        // ----------------------------------

        PumpCommand command{};

        while (
            xQueueReceive(
                params->pumpCommandQueue,
                &command,
                0
            ) == pdTRUE
        )
        {
            pumpManager.handleCommand(
                command,
                millis()
            );

            Serial.printf(
                "[PUMP TASK] Command ID=%lu | Accepted=%s\n",
                static_cast<unsigned long>(command.commandId),
                pumpManager.getStatus(millis()).lastCommandAccepted
                    ? "YES"
                    : "NO"
            );
        }

        // ----------------------------------
        // 3. EXECUTE CONTROL LOGIC
        // ----------------------------------

        pumpManager.tick(millis());

        // ----------------------------------
        // 4. PUBLISH PUMP STATUS
        // ----------------------------------

        if (params->pumpStatusQueue != nullptr)
        {
            if (
                static_cast<uint32_t>(
                    millis() - lastStatusPublishMs
                ) >= 500UL
            )
            {
                PumpStatus status =
                    pumpManager.getStatus(millis());

                // pumpStatusQueue must have length = 1.
                xQueueOverwrite(
                    params->pumpStatusQueue,
                    &status
                );

                lastStatusPublishMs = millis();
            }
        }

        // ----------------------------------
        // 5. TASK PERIOD
        // ----------------------------------

        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
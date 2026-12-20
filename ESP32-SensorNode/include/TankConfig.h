#ifndef TANK_CONFIG_H
#define TANK_CONFIG_H

#define DEFAULT_TANK_HEIGHT 30.0f

struct TankConfig
{
    float tank_height;

    uint32_t sequence;

    bool ack_required;
};


#endif

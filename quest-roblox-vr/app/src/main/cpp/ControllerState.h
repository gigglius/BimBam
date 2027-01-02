#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct BimBamVrPose {
    float position[3];
    float orientation_xyzw[4];
    uint32_t position_valid;
    uint32_t orientation_valid;
    uint32_t tracked;
} BimBamVrPose;

typedef struct BimBamVrControllerState {
    BimBamVrPose grip;
    BimBamVrPose aim;
    float thumbstick[2];
    float trigger;
    uint64_t buttons;
    uint32_t thumbstick_valid;
    uint32_t trigger_valid;
    uint32_t buttons_valid;
    uint32_t connected;
} BimBamVrControllerState;

typedef struct BimBamVrHeadState {
    BimBamVrPose pose;
    uint64_t predicted_display_time;
    uint32_t valid;
} BimBamVrHeadState;

// Returns 1 when a snapshot is available, 0 before input initialization.
// hand_index: 0 = left, 1 = right. Output is copied atomically as one snapshot.
int32_t bimbam_vr_get_controller_state(uint32_t hand_index,
                                       BimBamVrControllerState* out_state);
int32_t bimbam_vr_get_head_state(BimBamVrHeadState* out_state);

#ifdef __cplusplus
}
#endif

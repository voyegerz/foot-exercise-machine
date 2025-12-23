#ifndef COMMON_H
#define COMMON_H

#include <Arduino.h>

// Command Types
enum CommandType {
    CMD_NONE,
    CMD_JOG_CW,     // Continuous Jog (Button Hold)
    CMD_JOG_CCW,    // Continuous Jog
    CMD_STOP_JOG,   // Stop Jogging
    CMD_MOVE_REL,   // Move Relative (Incremental: +5, -1, etc.)
    CMD_SET_HOME,   // Set Current Position as Home
    CMD_AUTO_HOME,  // Move to Home (0)
    CMD_SET_CLP,    // Set Current Position as CLP
    CMD_START_CYCLE,// Start the exercise
    CMD_PAUSE,      // Pause
    CMD_RESUME,     // Resume
    CMD_STOP        // Stop/Abort
};

// Exercise Types
enum ExerciseType {
    EXERCISE_PLANTER_FLEXION, // 0: Push Out (CW?)
    EXERCISE_DORSI_FLEXION    // 1: Pull In (CCW?)
};

// Machine State
enum MachineState {
    STATE_IDLE,
    STATE_HOMING,
    STATE_MOVING_TO_CLP, // Returning to start
    STATE_RUNNING,       // Exercise in progress
    STATE_PAUSED,
    STATE_COMPLETED
};

// Data Structure for Controller -> Machine
struct ControllerMessage {
    CommandType command;
    ExerciseType exerciseType;
    int masAngle;       // Movement Angle Selection (Degrees)
    int irtsTime;       // Interval Relax Time (Seconds)
    int nocsCycles;     // Number of Cycles
    float moveVal;      // For CMD_MOVE_REL (degrees, positive or negative)
};

// Data Structure for Machine -> Controller
struct MachineMessage {
    MachineState state;
    long currentPosition;
    float currentAngle; // Calculated based on Steps/Deg
    int currentCycle;
    int totalCycles;
    bool isHomed;
};

#endif
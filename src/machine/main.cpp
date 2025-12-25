// src/machine/main.cpp
#include <Arduino.h>
#include <AccelStepper.h>
#include <esp_now.h>
#include <WiFi.h>
#include "../../include/common.h"

// --- Hardware Config ---
#define PIN_STEP 12
#define PIN_DIR  14
#define PIN_BTN_PAUSE 27

// --- Constants ---
// Adjust this based on your mechanics (Steps per Degree of foot movement)
// Example: 200 steps/rev * 8 microsteps = 1600 steps/rev. 
// Gear ratio? Linear actuator pitch?
// Let's assume 1mm linear = X degrees.
// i caliberated this and it is 9090.6 steps per degree , i set my dm542 to 3200 pulses/rev
const float STEPS_PER_DEGREE = 9090.6; 
const int MOTOR_MAX_SPEED = 2000;
const int MOTOR_ACCEL = 1000;
const int JOG_SPEED_FAST = 800; // Coarse continuous
const int JOG_SPEED_SLOW = 200; // Fine continuous

// --- Globals ---
AccelStepper stepper(AccelStepper::DRIVER, PIN_STEP, PIN_DIR);

// Controller MAC Address (Target for Status Updates)
uint8_t controllerAddress[] = {0x68, 0x25, 0xDD, 0xC8, 0x31, 0xEC};

MachineState currentState = STATE_IDLE;
ControllerMessage lastCommand;
MachineMessage statusMsg;

// Exercise Variables
long clpPosition = 0; // Steps
long targetPosition = 0; // Steps
int currentCycleCount = 0;
unsigned long waitStartTime = 0;
bool isWaiting = false;
int cyclePhase = 0; 
// Phases:
// 0: Move to Target
// 1: Wait at Target
// 2: Move to CLP
// 3: Wait at CLP
// 4: Cycle End (Increment & Loop)

// Button Debounce

// ESP-NOW Callbacks
void OnDataRecv(const uint8_t * mac, const uint8_t *incomingData, int len) {
  if (len != sizeof(ControllerMessage)) return;
  memcpy(&lastCommand, incomingData, sizeof(ControllerMessage));
  
  // Handle Immediate Commands
  switch (lastCommand.command) {
    case CMD_STOP:
      currentState = STATE_IDLE;
      stepper.stop();
      break;
    case CMD_PAUSE:
      if (currentState == STATE_RUNNING) currentState = STATE_PAUSED;
      break;
    case CMD_RESUME:
      if (currentState == STATE_PAUSED) currentState = STATE_RUNNING;
      break;
    case CMD_JOG_CW: // Continuous
      if (currentState == STATE_IDLE || currentState == STATE_HOMING) {
        stepper.setSpeed(JOG_SPEED_FAST);
      }
      break;
    case CMD_JOG_CCW: // Continuous
      if (currentState == STATE_IDLE || currentState == STATE_HOMING) {
        stepper.setSpeed(-JOG_SPEED_FAST);
      }
      break;
    case CMD_STOP_JOG:
      stepper.stop();
      // Ensure we clear the speed so runSpeed() doesn't keep going
      stepper.setSpeed(0);
      break;
    case CMD_MOVE_REL: // Incremental Move (Coarse/Fine buttons)
      if (currentState == STATE_IDLE || currentState == STATE_HOMING) {
         long steps = lastCommand.moveVal * STEPS_PER_DEGREE;
         stepper.move(steps);
      }
      break;
    case CMD_SET_HOME:
      stepper.setCurrentPosition(0);
      statusMsg.isHomed = true;
      currentState = STATE_IDLE;
      break;
    case CMD_AUTO_HOME:
      if (statusMsg.isHomed) {
          stepper.moveTo(0);
          // Stay in IDLE, the loop will handle run()
      }
      break;
    case CMD_SET_CLP:
      clpPosition = stepper.currentPosition();
      break;
    case CMD_START_CYCLE:
      if (statusMsg.isHomed) {
        currentCycleCount = 0;
        cyclePhase = 0; // Start with Move to Target
        currentState = STATE_RUNNING;
        
        // Calculate Target based on Type
        long moveSteps = lastCommand.masAngle * STEPS_PER_DEGREE;
        if (lastCommand.exerciseType == EXERCISE_PLANTER_FLEXION) {
            // Planter: e.g., Move CW (Positive) from CLP
            targetPosition = clpPosition + moveSteps;
        } else {
            // Dorsi: e.g., Move CCW (Negative) from CLP
            targetPosition = clpPosition - moveSteps;
        }
      }
      break;
    default:
      break;
  }
}

void sendStatus() {
  statusMsg.state = currentState;
  statusMsg.currentPosition = stepper.currentPosition();
  statusMsg.currentAngle = stepper.currentPosition() / STEPS_PER_DEGREE;
  statusMsg.currentCycle = currentCycleCount;
  statusMsg.totalCycles = lastCommand.nocsCycles; 
  esp_now_send(controllerAddress, (uint8_t *) &statusMsg, sizeof(MachineMessage));
}

void setup() {
  Serial.begin(115200);
  
  pinMode(PIN_BTN_PAUSE, INPUT_PULLUP);

  // Motor Setup
  stepper.setMaxSpeed(MOTOR_MAX_SPEED);
  stepper.setAcceleration(MOTOR_ACCEL);
  stepper.setMinPulseWidth(20);

  // WiFi / ESP-NOW
  WiFi.mode(WIFI_STA);
  delay(1000); 
  Serial.print("Machine MAC Address: ");
  Serial.println(WiFi.macAddress());

  if (esp_now_init() != ESP_OK) {
    Serial.println("Error initializing ESP-NOW");
    return;
  }
  
  // Register Peer
  esp_now_peer_info_t peerInfo;
  memset(&peerInfo, 0, sizeof(peerInfo)); 
  memcpy(peerInfo.peer_addr, controllerAddress, 6);
  peerInfo.channel = 0;  
  peerInfo.encrypt = false;
  
  if (esp_now_add_peer(&peerInfo) != ESP_OK){
    Serial.println("Failed to add peer");
    return;
  }
  
  esp_now_register_recv_cb(OnDataRecv);
}

void handleRunning() {
    if (isWaiting) {
        if (millis() - waitStartTime >= lastCommand.irtsTime * 1000) {
            isWaiting = false;
            cyclePhase++;
            if (cyclePhase > 4) cyclePhase = 0; // Should not happen given logic below
        }
        return;
    }

    if (stepper.distanceToGo() != 0) {
        stepper.run();
        return;
    }

    // Movement finished, decide next step
    switch (cyclePhase) {
        case 0: // Move to Target
            stepper.moveTo(targetPosition);
            if (stepper.distanceToGo() == 0) {
                 // Already there? (e.g. first run if logic matches)
                 // If run() returns false, we are there.
                 // Force a cycle update
            }
            cyclePhase = 1;
            break;
        case 1: // Wait at Target
            waitStartTime = millis();
            isWaiting = true;
            break;
        case 2: // Move to CLP
            stepper.moveTo(clpPosition);
            cyclePhase = 3;
            break;
        case 3: // Wait at CLP
            waitStartTime = millis();
            isWaiting = true;
            break;
        case 4: // End of one cycle
            currentCycleCount++;
            if (currentCycleCount >= lastCommand.nocsCycles) {
                currentState = STATE_COMPLETED;
            } else {
                cyclePhase = 0; // Restart Loop
            }
            break;
    }
    stepper.run();
}

void loop() {
  // Check Pause Button (Integrator/Counter Debounce)
  // Robust against noise (fixes "Not Responding") and bounce (fixes "Flickering")
  static int btnIntegrator = 0;
  static bool pausedByButton = false;
  
  if (digitalRead(PIN_BTN_PAUSE) == LOW) {
      // Button Pressed (accumulate confidence)
      if (btnIntegrator < 20) btnIntegrator++;
  } else {
      // Button Released (decay confidence)
      if (btnIntegrator > 0) btnIntegrator--;
  }

  // Threshold Checks
  if (btnIntegrator >= 15) { 
      // Confirmed Pressed (Mostly LOW)
      if (currentState == STATE_RUNNING) {
          currentState = STATE_PAUSED;
          pausedByButton = true;
      }
  } 
  else if (btnIntegrator == 0) {
      // Confirmed Released (Solidly HIGH)
      if (pausedByButton) {
          if (currentState == STATE_PAUSED) {
              currentState = STATE_RUNNING;
          }
          pausedByButton = false;
      }
  }

  // Handle Logic
  if (currentState == STATE_RUNNING) {
      handleRunning();
  } else if (currentState == STATE_IDLE || currentState == STATE_HOMING) {
      // Allow Jogging
      if (lastCommand.command == CMD_JOG_CW || lastCommand.command == CMD_JOG_CCW) {
          stepper.runSpeed();
      } else {
          stepper.run(); // For relative moves
      }
  }

  // Periodic Status Update
  static unsigned long lastUpdate = 0;
  if (millis() - lastUpdate > 100) { // 10Hz Update
      sendStatus();
      lastUpdate = millis();
  }
}
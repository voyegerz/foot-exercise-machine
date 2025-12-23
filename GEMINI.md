# Foot Exercise Machine (FEM) Project

## Project Overview
This project contains the firmware for a Foot Exercise Machine (FEM) and its Wireless Controller. The system is designed to provide automated leg exercises (Planter/Dorsi Flexion) using a linear actuator controlled by an ESP32. A second ESP32 serves as a wireless remote with a Touchscreen UI.

## Architecture
The project is split into two distinct firmwares:

1.  **Machine Unit (E1):**
    *   **Hardware:** ESP32, DM542 Stepper Driver, Linear Actuator (Nema 23), Pause/Resume Button.
    *   **Logic:** Handles motor movement (AccelStepper), Homing, Exercise Cycles, and Safety features.
    *   **Communication:** Receives commands via ESP-NOW.

2.  **Controller Unit (E2):**
    *   **Hardware:** ESP32, 2.8" TFT Display (ILI9341), Touchscreen.
    *   **Logic:** Provides a Graphical User Interface (LVGL) to configure and control the machine.
    *   **Communication:** Sends commands via ESP-NOW.

## Directory Structure
*   `src/machine/`: Source code for the Machine Unit.
*   `src/controller/`: Source code for the Controller Unit.
*   `include/`: Shared header files (Protocol definitions).
*   `platformio.ini`: Project configuration with separate environments (`env:machine`, `env:controller`).

## Building and Running

### Prerequisites
*   PlatformIO Core or IDE (VSCode).

### Build Commands
To build the firmware for the **Machine Unit**:
```bash
pio run -e machine
```

To build the firmware for the **Wireless Controller**:
```bash
pio run -e controller
```

### Uploading
Connect the respective ESP32 and run:
```bash
pio run -e machine -t upload
# OR
pio run -e controller -t upload
```

## Configuration
*   **Pin Definitions:** Check `src/machine/main.cpp` and `platformio.ini` (build flags) to verify GPIO assignments match your hardware.
*   **Motor Tuning:** Adjust `STEPS_PER_DEGREE` in `src/machine/main.cpp` to match the mechanical ratio of your actuator.
*   **Touch Calibration:** If the touch input is inaccurate, update the `calData` array in `src/controller/main.cpp`.

## Development
*   **UI Library:** LVGL 8.3.
*   **Display Driver:** TFT_eSPI.
*   **Communication:** ESP-NOW (Broadcast).


# *Battery Management System [BMS]*

ESP32-based 4-cell Battery Management System (BMS) featuring real-time voltage monitoring, SoC estimation, adaptive cell imbalance detection, fault-state management, relay protection, LCD monitoring, and Blynk IoT cloud telemetry with offline data buffering. Developed using PlatformIO and Wokwi.

#### Description:

Developed an ESP32-based Modular Battery Management System (BMS) prototype to monitor battery cell performance, detect abnormal conditions, and implement intelligent fault management.

#### Key features:
- Implemented real-time voltage monitoring for a 4-cell battery pack.
- Developed State of Charge (SoC) estimation and weakest/strongest cell identification.
- Designed adaptive voltage imbalance detection based on battery SoC.
- Implemented a fault-state machine with NORMAL, DEGRADE, FAILSAFE, and SHUTDOWN states.
- Developed relay-based protection with fault recovery verification.
- Integrated a 20×4 I2C LCD and LED/buzzer indicators for local monitoring.
- Integrated Blynk IoT for live battery telemetry and remote monitoring.
- Implemented offline telemetry buffering to store data during network disconnection and transmit it after reconnection.
Technologies: ESP32, Embedded C++, Arduino Framework, PlatformIO, Blynk IoT, Wokwi, I2C LCD.

### BLYNK IOT Dashboard 
PDF : [My Templates - Blynk.Console.pdf](https://github.com/user-attachments/files/35695030/My.Templates.-.Blynk.Console.pdf)



Note: This is a simulation prototype, not a certified EV battery protection system.

